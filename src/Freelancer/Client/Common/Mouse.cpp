// The directInput mouse: device creation, polling and the buffered event queue, the software
// cursor and the named cursors of mouse.ini, and the cursor drawing.
//
// The state and the flags byte are described in Mouse.h.
//
// Retail: freelancer.exe, Client\cmn\mouse.cpp.

// x87 note: retail evaluates every axis and quad formula on the x87 stack and rounds only where
// it stores to a float. The port evaluates them in double and rounds at the same stores.

#include "Mouse.h"

#include "Core/GameOptions.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "NeuroNet/NNModal.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "Common/INIReader.h"
#include "Common/FixedString.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <list>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DirectInput8Create, and IID_IDirectInput8A / GUID_SysMouse / c_dfDIMouse2 (linked statically,
// as in the original).
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

static_assert(sizeof(DIDEVICEOBJECTDATA) == 0x14, "FUN_0041fa10 walks 0x14-byte records");
static_assert(sizeof(DIMOUSESTATE2) == 0x14, "FUN_0041fd90 reads 0x14 bytes into +0x2c");

// Types and helpers local to this file.
namespace
{
    char const g_MouseCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\mouse.cpp";

    // The bits of MouseDevice::Flags.
    unsigned char const MOUSE_ACTIVE = 0x01;
    unsigned char const MOUSE_ABSOLUTE = 0x02;
    unsigned char const MOUSE_ACQUIRED = 0x04;
    unsigned char const MOUSE_EXCLUSIVE = 0x08;
    unsigned char const MOUSE_CLAMP_TO_SURFACE = 0x10;
    unsigned char const MOUSE_NEEDS_POLL = 0x20;
    unsigned char const MOUSE_BUFFERED = 0x40;

    // The buffered-data size CreateDevice asks for.
    unsigned const MOUSE_BUFFER_ENTRIES = 0x80;
    unsigned const MOUSE_BUTTON_COUNT = 8;
    // MouseFrameUpdate queues the wheel as "button" 8.
    unsigned const MOUSE_WHEEL_BUTTON = 8;
    // The double-click slop, in pixels, per axis.
    int const DOUBLE_CLICK_SLOP = 4;
    // LoadCursors keeps at most 0x14 cursors.
    unsigned const MAX_CURSORS = 0x14;

    // The axis scale (double) and the wheel scale (float, 1/120).
    double const AXIS_SCALE = 0.00125;
    float const WHEEL_SCALE = 0.008333333767950535f;
    // The cursor quad's surface-width scale (float) in ComputeQuad.
    float const CURSOR_QUAD_SCALE = 0.0012499999720603228f;

    // The render states DrawCursor saves and forces around the cursor quad.
    int const RS_Z_ENABLE = 7;
    int const RS_ALPHA_TEST_ENABLE = 0xf;
    int const RS_SRC_BLEND = 0x13;
    int const RS_DEST_BLEND = 0x14;
    int const RS_CULL_MODE = 0x16;
    int const RS_ALPHA_BLEND_ENABLE = 0x1b;

    // The mouse object. The original constructs it on first use; its constructor has no effect
    // beyond the stores below, so here it is a namespace-scope object: zero-initialised, then
    // those stores.
    struct MouseDevice
    {
        // Events are queued at the back; MouseDispatchEvents pops the front.
        std::list<MouseEvent> Events;
        IDirectInput8A* DirectInput;
        IDirectInputDevice8A* Device;
        unsigned char Flags;
        int AbsoluteBase[3];           // set by Acquire, absolute mode only
        unsigned BufferSize;
        DIDEVICEOBJECTDATA* Buffer;
        DIMOUSESTATE2 State;
        unsigned DoubleClickTime;
        unsigned LastPressTime[MOUSE_BUTTON_COUNT];
        float Remainder[3];            // sub-pixel carry per axis
        bool Moved;                   // written only

        // Remainder[2], AbsoluteBase, State and DoubleClickTime keep their zero initialisation.
        // Retail: 0x0041e740
        MouseDevice()
            : DirectInput(nullptr)
            , Device(nullptr)
            , Flags(0)
            , BufferSize(0)
            , Buffer(nullptr)
            , Moved(false)
        {
            Remainder[1] = 0.0f;
            Remainder[0] = 0.0f;
            unsigned index = 0;
            for (; index < MOUSE_BUTTON_COUNT; ++index)
                LastPressTime[index] = 0;
        }
    };

    MouseDevice g_Mouse;

    bool g_DeviceCreated = false;
    bool g_CursorsReady = false;
    bool g_InputActive = false;
    int g_DispatchDepth = 0;           // MouseDispatchEvents nesting; written only

    int g_CursorX = 0;
    int g_CursorY = 0;
    int g_CursorZ = 0;
    int g_MouseWheel = 0;
    unsigned g_MouseButtons = 0;

    // The axis multiplier; written only by ApplyMouseSpeedOption.
    float g_MouseSpeed = 1.0f;
    // The cursor position at the last press.
    int g_LastClickX = -777;
    int g_LastClickY = -777;
    // The software-cursor draw latch (GetClientMouseCursorDrawFlag /
    // SetClientMouseCursorDrawFlag).
    unsigned char g_MouseCursorDrawFlag = 1;

    // Blend mode of a cursor ("blend" in mouse.ini), named by the source and destination blend
    // factors the cursor draw selects.
    enum CursorBlend
    {
        CURSOR_BLEND_NONE = 0,                    // alpha blending off
        CURSOR_BLEND_ONE_ONE = 1,
        CURSOR_BLEND_ONE_INVSRCCOLOR = 2,
        CURSOR_BLEND_SRCALPHA_ONE = 3,
        CURSOR_BLEND_SRCALPHA_INVSRCALPHA = 4,
        CURSOR_BLEND_SRCALPHA_INVSRCCOLOR = 5,
    };

    // A named cursor of mouse.ini, allocated by LoadCursors and set up by Construct.
    struct MouseCursor
    {
    private:
        FixedString<32> m_Name;       // "nickname"
        TexShape* m_Shape;       // resolved by Animate from m_ShapeName
        FixedString<24> m_ShapeName;  // "shape"
        float m_HotspotX;         // "hotspot" [0]
        float m_HotspotY;         // "hotspot" [1]
        unsigned char m_Color[4]; // "color" R, G, B, A (each 0..0xff; A 0 reads as 0xff)
        CursorBlend m_Blend;      // "blend" -- the DrawCursor blend-mode switch
        float m_Scale;            // "scale"
        float m_Angle;            // "angle", or m_Spin * time
        float m_Spin;             // "spin"
        unsigned m_FrameCount;    // "anim" [1]
        unsigned m_Frame;
        float m_Fps;              // "anim" [2]
        FixedString<32> m_AnimName;   // "anim" [0] -- a printf format taking the frame

    public:
        // The constructor LoadCursors runs on the new record.
        void Construct();
        // Frame, shape name and shape from the elapsed time.
        void Animate(ShapeDB* shapeDB, float time);
        // The four corners of the cursor quad at X, Y.
        bool ComputeQuad(float* out, int x, int y) const;
        static void DrawCursor();
        static void LoadCursors(char const* path, IFileSystem* baseDir);

        FixedString<32> const& GetName() const { return m_Name; }
        unsigned GetFrameCount() const { return m_FrameCount; }
        void SetFrame(unsigned frame) { m_Frame = frame; }
    };

    // The original leaves m_Fps unset; here it starts at zero. It is read only after "anim" has
    // stored it (Animate tests m_AnimName first).
    // Retail: 0x0041e550
    void MouseCursor::Construct()
    {
        m_Name.Length = 0;
        m_Name.Data[0] = '\0';
        m_ShapeName.Length = 0;
        m_ShapeName.Data[0] = '\0';
        m_AnimName.Length = 0;
        m_AnimName.Data[0] = '\0';
        m_Shape = nullptr;
        m_HotspotX = 0.0f;
        m_HotspotY = 0.0f;
        m_Color[3] = 0xff;
        m_Color[2] = 0xff;
        m_Color[1] = 0xff;
        m_Color[0] = 0xff;
        m_Blend = CURSOR_BLEND_ONE_ONE;
        m_Scale = 1.0f;
        m_Spin = 0.0f;
        m_Angle = 0.0f;
        m_FrameCount = 0;
        m_Frame = 0;
        m_Fps = 0.0f;
    }

    MouseCursor* g_Cursors[MAX_CURSORS] = {};
    unsigned g_CursorCount = 0;
    MouseCursor* g_CurrentCursor = nullptr;
    FixedString<32> g_DefaultCursorName = {0, {0}};

    // Retail: 0x0041e5a0
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }

    // Vsprintf into a 0x18-byte stack buffer, then FixedString<24> assignment
    // (length clamped to 0x17). The original's vsprintf is unbounded and a longer result overruns
    // its frame; here the format is bounded to the same buffer, which gives the same string for
    // every result the original survives.
    // Retail: 0x00420620
    void FormatShapeName(FixedString<24>* out, char const* format, ...)
    {
        char buffer[0x18];
        va_list args;
        va_start(args, format);
        _vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        buffer[sizeof(buffer) - 1] = '\0';
        *out = buffer;
    }

    // A button event: -1 - button in Key (0 for an index past the table, which then leaves the
    // three flag bytes unwritten), the flags, move 0, the index. The original builds it in an
    // unset stack slot; the fields no reader touches are zero here.
    void BuildButtonEvent(MouseEvent* event, unsigned buttonIndex, bool down, bool doubleFlag)
    {
        memset(event, 0, sizeof(*event));
        event->Move = 0;
        event->ButtonIndex = buttonIndex;
        if (buttonIndex >= 9)
        {
            event->Record.Key = 0;
            return;
        }
        // The nine-entry table on the stack: -1, -2, ... -9.
        event->Record.Key = (unsigned)(-1 - (int)buttonIndex);
        event->Record.KeyDown = down ? 1 : 0;
        event->Record.Repeat = 0;
        event->Record.DoubleClick = doubleFlag ? 1 : 0;
    }

    // Build and queue a button / wheel event.
    // Retail: 0x0041f8a0
    void QueueButtonEvent(unsigned buttonIndex, bool down, bool doubleFlag)
    {
        MouseEvent event;
        BuildButtonEvent(&event, buttonIndex, down, doubleFlag);
        g_Mouse.Events.push_back(event);
    }

    // Queue a move event -- only Move is written.
    // Retail: 0x0041f850
    void QueueMoveEvent()
    {
        MouseEvent event;
        memset(&event, 0, sizeof(event));
        event.Move = 1;
        g_Mouse.Events.push_back(event);
    }

    // Unacquire the device (when there is one), drop the acquired / exclusive bits and empty the
    // queue: the prologue SetBufferSize, SetExclusive and SetActive(false) share.
    void UnacquireAndFlush()
    {
        if (g_Mouse.Device != nullptr)
            g_Mouse.Device->Unacquire();
        g_Mouse.Flags = (unsigned char)(g_Mouse.Flags & ~(MOUSE_ACQUIRED | MOUSE_EXCLUSIVE));
        g_Mouse.Events.clear();
    }

    // Resize the directInput buffer. Nothing happens when the
    // size is already right. SetProperty is called on the device without a null test.
    // Retail: 0x0041e790
    bool SetBufferSize(unsigned entries)
    {
        if (g_Mouse.BufferSize == entries)
            return false;

        UnacquireAndFlush();

        DIPROPDWORD property;
        property.diph.dwSize = 0x14;
        property.diph.dwHeaderSize = 0x10;
        property.diph.dwObj = 0;
        property.diph.dwHow = DIPH_DEVICE;
        property.dwData = entries;
        if (g_Mouse.Device->SetProperty(DIPROP_BUFFERSIZE, &property.diph) < 0)
            return false;

        g_Mouse.BufferSize = entries;
        operator delete(g_Mouse.Buffer);
        g_Mouse.Buffer = nullptr;
        if (g_Mouse.BufferSize != 0)
        {
            g_Mouse.Buffer = static_cast<DIDEVICEOBJECTDATA*>(
                operator new(g_Mouse.BufferSize * sizeof(DIDEVICEOBJECTDATA)));
        }
        return true;
    }

    // No HRESULT is tested: a failed DirectInput8Create leaves DirectInput null and the next
    // call faults, as in the original.
    // Retail: 0x00420060
    void CreateDevice(bool buffered)
    {
        g_Mouse.DoubleClickTime = GetDoubleClickTime();
        // The game cannot be played without the mouse device.
        HRESULT result = DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION,
                                            IID_IDirectInput8A,
                                            reinterpret_cast<void**>(&g_Mouse.DirectInput),
                                            nullptr);
        if (FAILED(result) || g_Mouse.DirectInput == nullptr)
        {
            DACOM_FatalError(g_MouseCpp, __LINE__,
                             "DirectInput 8 cannot be created (error 0x%08x); the game cannot go "
                             "on without the mouse",
                             (unsigned)result);
        }
        result = g_Mouse.DirectInput->CreateDevice(GUID_SysMouse, &g_Mouse.Device, nullptr);
        if (FAILED(result) || g_Mouse.Device == nullptr)
        {
            DACOM_FatalError(g_MouseCpp, __LINE__,
                             "DirectInput 8 has no system mouse device (error 0x%08x); the game "
                             "cannot go on without the mouse",
                             (unsigned)result);
        }
        g_Mouse.Device->SetDataFormat(&c_dfDIMouse2);

        unsigned char const flags = (unsigned char)(g_Mouse.Flags | MOUSE_NEEDS_POLL);
        g_Mouse.Flags = (unsigned char)((flags & ~MOUSE_BUFFERED) |
                                                   (buffered ? MOUSE_BUFFERED : 0));
        if ((g_Mouse.Flags & MOUSE_BUFFERED) != 0)
            SetBufferSize(MOUSE_BUFFER_ENTRIES);
    }

    // The create-once block every entry point opens with.
    void EnsureDevice()
    {
        if (g_DeviceCreated)
            return;
        g_DeviceCreated = true;
        CreateDevice(true);
    }

    // Retail: 0x004201a0
    void SetActive(bool active)
    {
        if (active)
        {
            g_Mouse.Flags = (unsigned char)(g_Mouse.Flags | MOUSE_ACTIVE);
            g_Mouse.Remainder[1] = 0.0f;
            g_Mouse.Remainder[0] = 0.0f;

            // A windowed session picks the cursor up where the OS pointer is.
            POINT point;
            if (g_Display.Width != 0 && g_Display.Height != 0 && g_Display.Fullscreen == 0 &&
                GetCursorPos(&point) != 0 && ScreenToClient(g_ClientGlobals.Window, &point) != 0)
            {
                g_CursorX = point.x;
                g_CursorY = point.y;
                g_CursorZ = 0;
            }

            int const width = (int)g_RenderSurfaceWidth;
            int const height = (int)g_RenderSurfaceHeight;
            if (g_CursorX < 0)
                g_CursorX = 0;
            else if (g_CursorX >= width)
                g_CursorX = width - 1;
            if (g_CursorY < 0)
                g_CursorY = 0;
            else if (g_CursorY >= height)
                g_CursorY = height - 1;

            while (ShowCursor(FALSE) >= 0)
            {
            }
            return;
        }

        g_Mouse.Flags = (unsigned char)(g_Mouse.Flags & ~MOUSE_ACTIVE);
        UnacquireAndFlush();
        if (g_Mouse.Device != nullptr)
        {
            g_Mouse.Device->SetCooperativeLevel(g_ClientGlobals.Window,
                                                DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
            g_Mouse.Flags = (unsigned char)(g_Mouse.Flags & ~MOUSE_EXCLUSIVE);
        }

        CURSORINFO info;
        info.cbSize = 0x14;
        GetCursorInfo(&info);
        if ((info.flags & CURSOR_SHOWING) != 0)
            return;

        POINT point;
        point.x = g_CursorX;
        point.y = g_CursorY;
        if (ClientToScreen(g_ClientGlobals.Window, &point) != 0)
            SetCursorPos(point.x, point.y);
        while (ShowCursor(TRUE) <= 0)
        {
        }
    }

    // Take the device exclusive and foreground once. SetCooperativeLevel is called
    // without a null test on the device.
    // Retail: 0x0041f720
    bool SetExclusive()
    {
        if ((g_Mouse.Flags & MOUSE_EXCLUSIVE) != 0)
            return (g_Mouse.Flags & MOUSE_EXCLUSIVE) != 0;

        UnacquireAndFlush();
        HRESULT const result = g_Mouse.Device->SetCooperativeLevel(
            g_ClientGlobals.Window, DISCL_EXCLUSIVE | DISCL_FOREGROUND);
        g_Mouse.Flags = (unsigned char)((g_Mouse.Flags & ~MOUSE_EXCLUSIVE) |
                                                   (result >= 0 ? MOUSE_EXCLUSIVE : 0));
        return (g_Mouse.Flags & MOUSE_EXCLUSIVE) != 0;
    }

    // Acquire while the game window is in front, retrying up to 100 times while
    // directInput answers DIERR_INPUTLOST; in absolute mode latch the axis base.
    // Retail: 0x0041f7b0
    bool Acquire()
    {
        if ((g_Mouse.Flags & MOUSE_ACQUIRED) != 0 || GetForegroundWindow() != g_ClientGlobals.Window)
            return (g_Mouse.Flags & MOUSE_ACQUIRED) != 0;

        HRESULT result = 0;
        int attempt = 0;
        do
        {
            result = g_Mouse.Device->Acquire();
            if (result != DIERR_INPUTLOST)
                break;
            ++attempt;
        } while (attempt < 100);

        g_Mouse.Flags = (unsigned char)((g_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                   (result >= 0 ? MOUSE_ACQUIRED : 0));
        if ((g_Mouse.Flags & MOUSE_ACQUIRED) != 0 && (g_Mouse.Flags & MOUSE_ABSOLUTE) != 0 &&
            g_Mouse.Device->GetDeviceState(0x14, &g_Mouse.State) >= 0)
        {
            g_Mouse.AbsoluteBase[0] = g_Mouse.State.lX - g_CursorX;
            g_Mouse.AbsoluteBase[1] = g_Mouse.State.lY - g_CursorY;
            g_Mouse.AbsoluteBase[2] = g_Mouse.State.lZ - g_CursorZ;
        }
        return (g_Mouse.Flags & MOUSE_ACQUIRED) != 0;
    }

    // Surface width * AXIS_SCALE * g_MouseSpeed, kept unrounded in double (x87).
    double AxisScale()
    {
        return (double)static_cast<int>(g_RenderSurfaceWidth) * AXIS_SCALE *
               (double)g_MouseSpeed;
    }

    // One X / Y / Z step. Absolute mode: the position is (value - base) * scale, truncated.
    // Relative mode: value * scale plus the carried fraction; the whole part (truncated)
    // moves the cursor and the rest is stored back as a float.
    void ApplyAxis(int value, bool absolute, int base, double scale, float* remainder, int* pos)
    {
        if (absolute)
        {
            *pos = (int)((double)(value - base) * scale);
            return;
        }
        double const moved = scale * (double)value + (double)(*remainder);
        int const whole = (int)moved;
        *remainder = (float)(moved - (double)whole);
        *pos += whole;
    }

    // The press bookkeeping of ReadBuffered and ReadImmediate: a press within the double-click
    // time of the previous one on this button, and within four pixels of the previous press on
    // either axis, is a double click; the button's time is then pulled back by one double-click time so a third press does
    // not pair with the second.
    bool DetectDoubleClick(unsigned buttonIndex, unsigned timestamp)
    {
        unsigned const previous = g_Mouse.LastPressTime[buttonIndex];
        unsigned const elapsed = (timestamp > previous) ? timestamp - previous : 0;
        int const dx = g_CursorX - g_LastClickX;
        int const dy = g_CursorY - g_LastClickY;
        g_LastClickX = g_CursorX;
        g_LastClickY = g_CursorY;
        if (elapsed < g_Mouse.DoubleClickTime && abs(dx) <= DOUBLE_CLICK_SLOP &&
            abs(dy) <= DOUBLE_CLICK_SLOP)
        {
            g_Mouse.LastPressTime[buttonIndex] = timestamp - g_Mouse.DoubleClickTime;
            return true;
        }
        g_Mouse.LastPressTime[buttonIndex] = timestamp;
        return false;
    }

    // A button changed state: keep g_MouseButtons, detect the double click on a press, queue it.
    void OnButtonChange(unsigned buttonIndex, bool down, unsigned timestamp)
    {
        unsigned const bit = 1u << buttonIndex;
        if (down)
            g_MouseButtons |= bit;
        else
            g_MouseButtons &= ~bit;

        bool doubleFlag = false;
        if (down)
            doubleFlag = DetectDoubleClick(buttonIndex, timestamp);
        QueueButtonEvent(buttonIndex, down, doubleFlag);
    }

    // Drain the directInput buffer. Axis records are skipped in buffered mode (ReadImmediate
    // reads the axes from the immediate state instead); buttons always count, with the record's
    // own timestamp.
    // Retail: 0x0041fa10
    bool ReadBuffered()
    {
        DWORD count = g_Mouse.BufferSize;
        HRESULT const result = g_Mouse.Device->GetDeviceData(sizeof(DIDEVICEOBJECTDATA),
                                                             g_Mouse.Buffer, &count, 0);
        bool const ok = result >= 0;
        if (!ok || count == 0)
            return ok;

        DWORD index = 0;
        for (; index < count; ++index)
        {
            DIDEVICEOBJECTDATA const* const entry = &g_Mouse.Buffer[index];
            bool const absolute = (g_Mouse.Flags & MOUSE_ABSOLUTE) != 0;
            switch (entry->dwOfs)
            {
            case DIMOFS_X:
                if ((g_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.AbsoluteBase[0],
                              AxisScale(), &g_Mouse.Remainder[0], &g_CursorX);
                }
                break;
            case DIMOFS_Y:
                if ((g_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.AbsoluteBase[1],
                              AxisScale(), &g_Mouse.Remainder[1], &g_CursorY);
                }
                break;
            case DIMOFS_Z:
                if ((g_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.AbsoluteBase[2],
                              (double)WHEEL_SCALE, &g_Mouse.Remainder[2],
                              &g_CursorZ);
                }
                break;
            case DIMOFS_BUTTON0:
            case DIMOFS_BUTTON1:
            case DIMOFS_BUTTON2:
            case DIMOFS_BUTTON3:
            case DIMOFS_BUTTON4:
            case DIMOFS_BUTTON5:
            case DIMOFS_BUTTON6:
            case DIMOFS_BUTTON7:
                OnButtonChange(entry->dwOfs - DIMOFS_BUTTON0, ((entry->dwData >> 7) & 1) != 0,
                               entry->dwTimeStamp);
                break;
            default:
                break;
            }
        }
        return ok;
    }

    // The immediate state -- all three axes, then every button whose bit in g_MouseButtons
    // disagrees with the device, stamped with the frame time.
    // Retail: 0x0041fd90
    bool ReadImmediate()
    {
        HRESULT const result = g_Mouse.Device->GetDeviceState(0x14, &g_Mouse.State);
        bool const ok = result >= 0;
        if (!ok)
            return false;

        ApplyAxis(g_Mouse.State.lX, (g_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.AbsoluteBase[0], AxisScale(), &g_Mouse.Remainder[0], &g_CursorX);
        ApplyAxis(g_Mouse.State.lY, (g_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.AbsoluteBase[1], AxisScale(), &g_Mouse.Remainder[1], &g_CursorY);
        ApplyAxis(g_Mouse.State.lZ, (g_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.AbsoluteBase[2], (double)WHEEL_SCALE,
                  &g_Mouse.Remainder[2], &g_CursorZ);

        unsigned const timestamp = static_cast<unsigned>(GetClientFrameTimestampMs());
        unsigned index = 0;
        for (; index < MOUSE_BUTTON_COUNT; ++index)
        {
            bool const down = (g_Mouse.State.rgbButtons[index] >> 7) != 0;
            bool const held = (g_MouseButtons & (1u << index)) != 0;
            if (down == held)
                continue;
            OnButtonChange(index, down, timestamp);
        }
        return ok;
    }

    // Keep a moved cursor on the surface. Without MOUSE_CLAMP_TO_SURFACE
    // (a windowed session) leaving the surface asks the caller to release the mouse instead.
    // Retail: 0x0041f970
    bool ClampOrRelease(int dx, int dy)
    {
        bool const mayRelease = (g_Mouse.Flags & MOUSE_CLAMP_TO_SURFACE) == 0;
        bool release = false;
        if (dx != 0)
        {
            if (g_CursorX < 0)
            {
                if (mayRelease)
                    release = true;
                else
                    g_CursorX = 0;
            }
            else if (g_CursorX >= static_cast<int>(g_RenderSurfaceWidth))
            {
                if (mayRelease)
                    release = true;
                else
                    g_CursorX = static_cast<int>(g_RenderSurfaceWidth) - 1;
            }
        }
        if (dy == 0)
            return release;

        if (g_CursorY < 0)
        {
            if (mayRelease)
                release = true;
            else
                g_CursorY = 0;
        }
        else if (g_CursorY >= static_cast<int>(g_RenderSurfaceHeight))
        {
            if (mayRelease)
                release = true;
            else
                g_CursorY = static_cast<int>(g_RenderSurfaceHeight) - 1;
        }
        return release;
    }

    // An animated cursor picks its frame from the elapsed time and re-formats its shape name;
    // the shape is looked up whenever it is not resolved; a spinning cursor's angle follows the
    // time.
    // Retail: 0x0041dae0
    void MouseCursor::Animate(ShapeDB* shapeDB, float time)
    {
        if (m_AnimName.Length != 0 &&
            (m_FrameCount > 1 || m_ShapeName.Length == 0))
        {
            // x87 equality test: skipped only when m_Fps equals 0 (a NaN does not skip).
            if (!(m_Fps == 0.0f))
            {
                unsigned const tick =
                    (unsigned)(int)((double)time *
                                                           (double)m_Fps);
                m_Frame = tick % m_FrameCount;
            }
            FormatShapeName(&m_ShapeName, m_AnimName.Data, m_Frame);
            m_Shape = nullptr;
        }

        if (m_Shape == nullptr)
        {
            // The ShapeDB find, warning with ShapeDB.h's full path.
            TexShape* const found = shapeDB->Find(m_ShapeName.Data, g_ShapeDBHeaderFull);
            m_Shape = found;
            if (found == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor shape (%s)\n", g_MouseCpp,
                      0x430, m_ShapeName.Data);
            }
        }

        // The same equality test on m_Spin.
        if (!(m_Spin == 0.0f))
            m_Angle = time * m_Spin;
    }

    // The four corners of the cursor quad into out[8], rotated by m_Angle about the hotspot and
    // scaled by m_Scale and the surface width.
    // Retail: 0x0041d9c0
    bool MouseCursor::ComputeQuad(float* out, int x, int y) const
    {
        // Port-only Hor+: the cursor keeps its size relative to the height-scaled interface
        // (retail scales by the surface width itself).
        float const surfaceScale = (float)(
            WidescreenEquivalentSurfaceWidth() * (double)CURSOR_QUAD_SCALE);
        if (m_Shape == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing shape (%s)\n", g_MouseCpp, 0x401,
                  m_Name.Data);
            return m_Shape != nullptr;
        }

        double const width = (double)m_Shape->PixelW;
        double const height = (double)m_Shape->PixelH;
        // The sine stays in double (x87); the cosine is rounded to float first.
        double const sine = sin((double)m_Angle) *
                            (double)m_Scale *
                            (double)surfaceScale;
        float const cosine = (float)(cos((double)m_Angle) *
                                                (double)m_Scale *
                                                (double)surfaceScale);

        float const ax = (float)((double)x -
                                            (double)cosine * m_HotspotX +
                                            sine * m_HotspotY);
        float const ay = (float)((double)y - sine * m_HotspotX -
                                            (double)cosine * m_HotspotY);

        double const rightX = (double)ax + (double)cosine * width;
        float const sineWidth = (float)(sine * width);
        float const sineHeight = (float)(sine * height);
        double const cosineHeight = (double)cosine * height;

        out[0] = ax;
        out[1] = ay;
        out[2] = (float)rightX;
        out[3] = (float)(sine * width + (double)ay);
        out[4] = (float)(rightX - (double)sineHeight);
        out[5] = (float)((double)sineWidth + cosineHeight +
                                    (double)ay);
        out[6] = (float)((double)ax - (double)sineHeight);
        out[7] = (float)(cosineHeight + (double)ay);
        return m_Shape != nullptr;
    }

    // A saved render state: built in place by RenderStateSaveAndSet (GetRenderState) and
    // restored by RenderStateRestore (SetRenderState).
    struct RenderStateSave
    {
        IRenderPipeline* Pipeline;
        int State;
        int Saved;
    };

    // Build the saver from the current DALib::g_Pipeline, then force Value through the saver's own
    // pipeline and state, as retail does after every GetRenderState.
    void RenderStateSaveAndSet(RenderStateSave* save, int state, int value)
    {
        save->Pipeline = DALib::g_Pipeline;
        save->State = state;
        save->Pipeline->GetRenderState((D3DRENDERSTATETYPE)state, &save->Saved);
        save->Pipeline->SetRenderState((D3DRENDERSTATETYPE)save->State, value);
    }

    // Retail: 0x00405840
    void RenderStateRestore(RenderStateSave* save)
    {
        save->Pipeline->SetRenderState((D3DRENDERSTATETYPE)save->State, save->Saved);
    }

    // The tail of MouseFrameUpdate: animate and draw the cursor in use.
    void MouseCursor::DrawCursor()
    {
        if (g_MouseCursorDrawFlag == 0)
            return;

        if (g_CurrentCursor != nullptr)
        {
            float const time = (float)GetClientElapsedTime();
            g_CurrentCursor->Animate(&g_MouseShapeDB, time);
        }

        if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_DRAW_MOUSE) == 0)
            return;
        if (g_CurrentCursor == nullptr)
            return;
        TexShape* const shape = g_CurrentCursor->m_Shape;
        if (shape == nullptr)
            return;

        Win3DSetOrtho2D();

        RenderStateSave zEnable;
        RenderStateSaveAndSet(&zEnable, RS_Z_ENABLE, 0);
        RenderStateSave cullMode;
        RenderStateSaveAndSet(&cullMode, RS_CULL_MODE, D3DCULL_NONE);
        RenderStateSave alphaTest;
        RenderStateSaveAndSet(&alphaTest, RS_ALPHA_TEST_ENABLE, 0);

        Win3DBindTexture(shape->GetGPUHandle(0));
        unsigned char filterToken = 0;                    // the token both filter calls get
        Win3DSetTextureFilterLinear(&filterToken);
        Win3DSetTextureFilterPoint();
        Win3DColor4Ubv(g_CurrentCursor->m_Color);

        // The blend switch on m_Blend.
        int sourceBlend = D3DBLEND_ONE;
        int destBlend = D3DBLEND_ZERO;
        switch (g_CurrentCursor->m_Blend)
        {
        case CURSOR_BLEND_ONE_ONE:
            sourceBlend = D3DBLEND_ONE;
            destBlend = D3DBLEND_ONE;
            break;
        case CURSOR_BLEND_ONE_INVSRCCOLOR:
            sourceBlend = D3DBLEND_ONE;
            destBlend = D3DBLEND_INVSRCCOLOR;
            break;
        case CURSOR_BLEND_SRCALPHA_ONE:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_ONE;
            break;
        case CURSOR_BLEND_SRCALPHA_INVSRCALPHA:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_INVSRCALPHA;
            break;
        case CURSOR_BLEND_SRCALPHA_INVSRCCOLOR:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_INVSRCCOLOR;
            break;
        default:
            break;
        }

        RenderStateSave srcBlend;
        RenderStateSaveAndSet(&srcBlend, RS_SRC_BLEND, sourceBlend);
        RenderStateSave dstBlend;
        RenderStateSaveAndSet(&dstBlend, RS_DEST_BLEND, destBlend);
        RenderStateSave alphaBlend;
        RenderStateSaveAndSet(&alphaBlend, RS_ALPHA_BLEND_ENABLE,
                              g_CurrentCursor->m_Blend != CURSOR_BLEND_NONE ? 1 : 0);

        float quad[8];
        if (g_CurrentCursor->ComputeQuad(quad, g_CursorX, g_CursorY))
        {
            Win3DBegin(WIN3D_QUADS);
            Win3DTexCoord2f(shape->u0, shape->v0);
            Win3DVertex3f(quad[0], quad[1], 0.0f);
            Win3DTexCoord2f(shape->u1, shape->v0);
            Win3DVertex3f(quad[2], quad[3], 0.0f);
            Win3DTexCoord2f(shape->u1, shape->v1);
            Win3DVertex3f(quad[4], quad[5], 0.0f);
            Win3DTexCoord2f(shape->u0, shape->v1);
            Win3DVertex3f(quad[6], quad[7], 0.0f);
            Win3DEnd();
        }

        RenderStateRestore(&alphaBlend);
        RenderStateRestore(&dstBlend);
        RenderStateRestore(&srcBlend);
        RenderStateRestore(&alphaTest);
        RenderStateRestore(&cullMode);
        RenderStateRestore(&zEnable);
    }

    // Every [Cursor] section with a nickname becomes a cursor record.
    // Retail: 0x0041df30
    void MouseCursor::LoadCursors(char const* path, IFileSystem* baseDir)
    {
        INIReader reader;

        char fullPath[0x104];
        if (baseDir != nullptr)
        {
            char baseDirPath[0x104];
            baseDir->GetFileSysPath(baseDirPath, 0x104);
            _makepath(fullPath, nullptr, baseDirPath, path, nullptr);
        }
        else
        {
            strcpy(fullPath, path);
        }

        if (!reader.Open(fullPath, false) || !reader.ReadHeader())
            return;

        do
        {
            if (!reader.IsHeader("Cursor") || !reader.ReadValue())
                continue;

            // Skip to the nickname; a section without one is dropped.
            bool hasNickname = false;
            do
            {
                if (reader.IsValue("nickname"))
                {
                    hasNickname = true;
                    break;
                }
            } while (reader.ReadValue());
            if (!hasNickname)
                continue;

            char const* const nickname = reader.GetValueString(0);
            MouseCursor* const cursor = static_cast<MouseCursor*>(operator new(sizeof(MouseCursor)));
            cursor->Construct();
            cursor->m_Name = nickname;

            // Past 0x14 cursors the record is still filled but never stored.
            if (g_CursorCount < MAX_CURSORS)
            {
                g_Cursors[g_CursorCount] = cursor;
                ++g_CursorCount;
            }

            if (!reader.ReadValue())
                continue;
            do
            {
                if (reader.IsValue("shape"))
                {
                    char const* const shape = reader.GetValueString(0);
                    if (shape == nullptr)
                    {
                        cursor->m_ShapeName.Length = 0;
                        cursor->m_ShapeName.Data[0] = '\0';
                    }
                    else
                    {
                        cursor->m_ShapeName.Length =
                            CopyBoundedString(cursor->m_ShapeName.Data, 0x18, shape);
                    }
                }
                else if (reader.IsValue("hotspot"))
                {
                    float const hotspotX = reader.GetValueFloat(0);
                    cursor->m_HotspotY = reader.GetValueFloat(1);
                    cursor->m_HotspotX = hotspotX;
                }
                else if (reader.IsValue("blend"))
                {
                    cursor->m_Blend = (CursorBlend)(int)reader.GetValueFloat(0);
                }
                else if (reader.IsValue("color"))
                {
                    int const red = (int)reader.GetValueFloat(0);
                    int const green = (int)reader.GetValueFloat(1);
                    int const blue = (int)reader.GetValueFloat(2);
                    int alpha = (int)reader.GetValueFloat(3);
                    if (alpha == 0)
                        alpha = 0xff;
                    cursor->m_Color[0] = (unsigned char)ClampColorByte(red);
                    cursor->m_Color[1] = (unsigned char)ClampColorByte(green);
                    cursor->m_Color[2] = (unsigned char)ClampColorByte(blue);
                    cursor->m_Color[3] = (unsigned char)ClampColorByte(alpha);
                }
                else if (reader.IsValue("anim"))
                {
                    // A FixedString<0x80> on the stack, then the frame count and the rate.
                    FixedString<0x80> format;
                    format.Length = 0;
                    format.Data[0] = '\0';
                    char const* const text = reader.GetValueString(0);
                    if (text != nullptr)
                        format.Length = CopyBoundedString(format.Data, 0x80, text);
                    double const frames = (double)reader.GetValueFloat(1);
                    float const fps = reader.GetValueFloat(2);
                    cursor->m_AnimName = format.Data;
                    cursor->m_FrameCount = (unsigned)(int)frames;
                    cursor->m_Fps = fps;
                }
                else if (reader.IsValue("angle"))
                {
                    cursor->m_Angle = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("spin"))
                {
                    cursor->m_Spin = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("scale"))
                {
                    cursor->m_Scale = reader.GetValueFloat(0);
                }
            } while (reader.ReadValue());
        } while (reader.ReadHeader());
    }
} // namespace

// Retail: 0x0041e890
void ClientInputOnMouseMove()
{
    // Gated on g_InputActive.
    if (!g_InputActive)
        return;
    EnsureDevice();
    SetActive(true);
}

// Retail: 0x0041eac0
void ClientInputOnFocusGained()
{
    EnsureDevice();
    SetActive(true);
    g_InputActive = true;
}

// Retail: 0x0041ecf0
void ClientInputOnFocusLost()
{
    EnsureDevice();
    SetActive(false);
    g_InputActive = false;
}

// Retail: 0x00420350
void MouseSetEnabled(bool enable, int width, int height, bool fullscreen)
{
    // width and height are passed by both callers and never read.
    (void)width;
    (void)height;

    if (!enable)
    {
        EnsureDevice();
        SetActive(false);
        g_InputActive = false;
        return;
    }

    // A windowed session only takes the mouse while the window has the focus.
    if (!fullscreen && GetFocus() != g_ClientGlobals.Window)
        return;

    EnsureDevice();
    g_Mouse.Flags = (unsigned char)((g_Mouse.Flags & ~MOUSE_CLAMP_TO_SURFACE) |
                                               (fullscreen ? MOUSE_CLAMP_TO_SURFACE : 0));
    // The original repeats the object / device ensure; both are no-ops at this point.
    EnsureDevice();
    SetActive(true);
    g_InputActive = true;
}

// Retail: 0x0041ef20
void MouseDispatchEvents()
{
    EnsureDevice();
    ++g_DispatchDepth;
    while (!g_Mouse.Events.empty())
    {
        MouseEvent event = g_Mouse.Events.front();
        g_Mouse.Events.pop_front();

        if (event.Move != 0)
        {
            HUDPostCommand(USER_MOVE, 0);
            continue;
        }
        if (event.Record.Key == 0)
            continue;
        // An unclaimed left press goes to NNMainButtonOnUnclaimedMouse(WM_LBUTTONDOWN, 0, 0).
        if (!KeyMapRouteMouseEvent(&event.Record) && event.ButtonIndex == 0 &&
            event.Record.KeyDown != 0)
        {
            NNMainButtonOnUnclaimedMouse(0x201, 0, 0);
        }
    }
    --g_DispatchDepth;
}

// Retail: 0x0041f150
void MouseFrameUpdate()
{
    // Nothing at all until the cursors are loaded.
    if (!g_CursorsReady)
        return;

    EnsureDevice();
    if (g_Mouse.Device != nullptr && (g_Mouse.Flags & MOUSE_ACTIVE) != 0 && SetExclusive() &&
        Acquire())
    {
        if ((g_Mouse.Flags & MOUSE_NEEDS_POLL) != 0)
            g_Mouse.Device->Poll();

        int const startX = g_CursorX;
        int const startY = g_CursorY;
        int const startZ = g_CursorZ;

        // Buffered mode reads the buffer (its result lands in MOUSE_ACQUIRED for a moment) and
        // then the immediate state; otherwise the buffer when there is one, else the immediate
        // state. The last read decides MOUSE_ACQUIRED.
        bool read = false;
        if ((g_Mouse.Flags & MOUSE_BUFFERED) != 0)
        {
            read = ReadBuffered();
            g_Mouse.Flags = (unsigned char)((g_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                       (read ? MOUSE_ACQUIRED : 0));
            read = ReadImmediate();
        }
        else if (g_Mouse.BufferSize != 0)
        {
            read = ReadBuffered();
        }
        else
        {
            read = ReadImmediate();
        }
        g_Mouse.Flags = (unsigned char)((g_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                   (read ? MOUSE_ACQUIRED : 0));

        int const dx = g_CursorX - startX;
        int const dy = g_CursorY - startY;
        int wheel = g_CursorZ - startZ;
        if (dx == 0 && dy == 0)
        {
            g_Mouse.Moved = false;
        }
        else
        {
            g_Mouse.Moved = true;
            if (ClampOrRelease(dx, dy))
                SetActive(false);
            QueueMoveEvent();
        }

        // The wheel delta is published and queued one notch at a time.
        g_MouseWheel = wheel;
        if (wheel < 0)
            wheel = -wheel;
        for (; wheel > 0; --wheel)
            QueueButtonEvent(MOUSE_WHEEL_BUTTON, g_MouseWheel < 0, false);
    }

    MouseCursor::DrawCursor();
}

// Retail: 0x0041e5c0
void MouseInitCursors()
{
    g_MouseShapeDB.Load("mouse.ini", DALib::g_DataFileSystem);
    MouseCursor::LoadCursors("mouse.ini", DALib::g_DataFileSystem);
    g_CursorsReady = true;
    MouseSetCursor("DEFAULT", false);
}

// Retail: 0x0041e610
void MouseShutdown()
{
    // The device ensure runs first, so a session that never created the device
    // creates it here only to release it.
    EnsureDevice();
    if (g_Mouse.Device != nullptr)
    {
        g_Mouse.Device->Unacquire();
        if (g_Mouse.Device != nullptr)
        {
            g_Mouse.Device->Release();
            g_Mouse.Device = nullptr;
        }
    }
    if (g_Mouse.DirectInput != nullptr)
    {
        g_Mouse.DirectInput->Release();
        g_Mouse.DirectInput = nullptr;
    }

    g_CurrentCursor = nullptr;
    unsigned index = 0;
    for (; index < g_CursorCount; ++index)
    {
        operator delete(g_Cursors[index]);
        g_Cursors[index] = nullptr;
    }
    g_CursorCount = 0;
    g_MouseShapeDB.Clear();
    g_CursorsReady = false;
}

// Retail: 0x0041dde0
void MouseSetCursor(char const* name, bool setDefault)
{
    if (setDefault)
        g_DefaultCursorName = name;

    if (!g_CursorsReady)
        return;
    // The cursor already in use is left alone. (A null name reaches _stricmp here only while a
    // cursor is set; no caller passes one.)
    if (g_CurrentCursor != nullptr && _stricmp(g_CurrentCursor->GetName().Data, name) == 0)
        return;

    MouseCursor* found = nullptr;
    if (name != nullptr)
    {
        char const* wanted = name;
        if (_stricmp(name, "DEFAULT") == 0)
            wanted = g_DefaultCursorName.Data;
        unsigned index = 0;
        for (; index < g_CursorCount; ++index)
        {
            if (_stricmp(g_Cursors[index]->GetName().Data, wanted) == 0)
            {
                found = g_Cursors[index];
                break;
            }
        }
    }

    if (found == nullptr && name != nullptr && name[0] != '\0' && _stricmp(name, "DEFAULT") != 0)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor (%s)\n", g_MouseCpp, 0x4ad, name);

    if (found == g_CurrentCursor)
        return;
    g_CurrentCursor = found;
    // Restart the animation (0 % FrameCount).
    if (found != nullptr && found->GetFrameCount() != 0)
        found->SetFrame(0 % found->GetFrameCount());
}

// Retail: 0x0041ddb0
bool MouseIsArrowCursor()
{
    return g_CurrentCursor != nullptr && _stricmp(g_CurrentCursor->GetName().Data, "Arrow") == 0;
}

int GetClientMouseWheel()
{
    return g_MouseWheel;
}

unsigned GetClientMouseButtons()
{
    return g_MouseButtons;
}

// Apply of the perf option "mouse_speed": clamp to [0.0, 1.0], then * 1.75 + 0.25 into
// g_MouseSpeed, rounded once to float (x87). A NaN fails both compares and passes through, as
// in the original.
// Retail: 0x0041d970
void ApplyMouseSpeedOption(float value)
{
    float clamped = value;
    if (value < 0.0f)
        clamped = 0.0f;
    else if (value > 1.0f)
        clamped = 1.0f;
    g_MouseSpeed = (float)((double)clamped * 1.75 + 0.25);
}

void GetClientSoftwareCursor(int* outX, int* outY, int* outZ)
{
    if (outX != nullptr)
        *outX = g_CursorX;
    if (outY != nullptr)
        *outY = g_CursorY;
    if (outZ != nullptr)
        *outZ = g_CursorZ;
}

// Retail: 0x0041dd90
unsigned char GetClientMouseCursorDrawFlag()
{
    return g_MouseCursorDrawFlag;
}

// Retail: 0x0041dda0
void SetClientMouseCursorDrawFlag(unsigned char value)
{
    g_MouseCursorDrawFlag = value;
}
