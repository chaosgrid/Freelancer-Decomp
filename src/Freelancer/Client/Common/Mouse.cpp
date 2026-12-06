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
#include "NeuroNet/NNModal.h" // NNMainButtonOnUnclaimedMouse (FUN_0045a270)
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

// DirectInput8Create, and IID_IDirectInput8A / GUID_SysMouse / c_dfDIMouse2 (retail links the
// same three statically: .rdata 0x005e752c, 0x005e74ec, 0x005e772c).
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

static_assert(sizeof(DIDEVICEOBJECTDATA) == 0x14, "FUN_0041fa10 walks 0x14-byte records");
static_assert(sizeof(DIMOUSESTATE2) == 0x14, "FUN_0041fd90 reads 0x14 bytes into +0x2c");

// Types and helpers local to this file.
namespace
{
    char const g_MouseCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\mouse.cpp"; // 005c952c

    // The flags byte at +0x14 (DAT_006167cc).
    unsigned char const MOUSE_ACTIVE = 0x01;
    unsigned char const MOUSE_ABSOLUTE = 0x02;
    unsigned char const MOUSE_ACQUIRED = 0x04;
    unsigned char const MOUSE_EXCLUSIVE = 0x08;
    unsigned char const MOUSE_CLAMP_TO_SURFACE = 0x10;
    unsigned char const MOUSE_NEEDS_POLL = 0x20;
    unsigned char const MOUSE_BUFFERED = 0x40;

    // FUN_00420060 / its inlined copies: the buffered-data size they ask for.
    unsigned const MOUSE_BUFFER_ENTRIES = 0x80;
    unsigned const MOUSE_BUTTON_COUNT = 8;
    // FUN_0041f150 queues the wheel as "button" 8.
    unsigned const MOUSE_WHEEL_BUTTON = 8;
    // FUN_0041fa10: the double-click slop, in pixels, per axis.
    int const DOUBLE_CLICK_SLOP = 4;
    // FUN_0041df30 keeps at most 0x14 cursors.
    unsigned const MAX_CURSORS = 0x14;

    // .rdata 0x005c9680 (double) and 0x005c967c (float, 1/120): the axis and wheel scales.
    double const AXIS_SCALE = 0.00125;
    float const WHEEL_SCALE = 0.008333333767950535f;
    // .rdata 0x005c8d30 (float): the cursor quad's surface-width scale in FUN_0041d9c0.
    float const CURSOR_QUAD_SCALE = 0.0012499999720603228f;

    // The render states FUN_0041f150 saves and forces around the cursor quad.
    int const RS_Z_ENABLE = 7;
    int const RS_ALPHA_TEST_ENABLE = 0xf;
    int const RS_SRC_BLEND = 0x13;
    int const RS_DEST_BLEND = 0x14;
    int const RS_CULL_MODE = 0x16;
    int const RS_ALPHA_BLEND_ENABLE = 0x1b;

    // The mouse object at DAT_006167b8 (0x74 bytes). Retail constructs it on first use behind
    // DAT_0061682c bit 0 (FUN_0041e740, then atexit LAB_0041e880 -> FUN_004a2d30, which only
    // destroys the list). The constructor has no effect beyond these stores, so the port holds
    // it as a namespace-scope object: zero-initialised like retail's .bss, then the stores below.
    struct MouseDevice
    {
        // +0x04 head / +0x08 size: 0x2c-byte nodes, the event at node+8 (FUN_004207b0 /
        // FUN_0041f850 / FUN_0041f8a0 insert before the sentinel; FUN_0041ef20 pops the front).
        std::list<MouseEvent> events;
        IDirectInput8A* directInput;   // +0x0c DAT_006167c4
        IDirectInputDevice8A* device;  // +0x10 DAT_006167c8
        unsigned char flags;           // +0x14 DAT_006167cc
        int absoluteBase[3];           // +0x18 / +0x1c / +0x20 -- FUN_0041f7b0, absolute mode only
        unsigned bufferSize;           // +0x24 DAT_006167dc
        DIDEVICEOBJECTDATA* buffer;    // +0x28 DAT_006167e0
        DIMOUSESTATE2 state;           // +0x2c
        unsigned doubleClickTime;      // +0x40 DAT_006167f8
        unsigned lastPressTime[MOUSE_BUTTON_COUNT]; // +0x44
        float remainder[3];            // +0x64 / +0x68 / +0x6c -- sub-pixel carry per axis
        bool moved;                   // +0x70 DAT_00616828 -- written only

        // FUN_0041e740: +0x0c, +0x10, the +0x14 dword, +0x68, +0x64, +0x24, +0x44..+0x63, +0x28
        // and the +0x70 byte. +0x6c, +0x18..+0x20, +0x2c..+0x40 are left as the .bss gave them.
        MouseDevice()
            : directInput(nullptr)
            , device(nullptr)
            , flags(0)
            , bufferSize(0)
            , buffer(nullptr)
            , moved(false)
        {
            remainder[1] = 0.0f;
            remainder[0] = 0.0f;
            unsigned index = 0;
            for (; index < MOUSE_BUTTON_COUNT; ++index)
                lastPressTime[index] = 0;
        }
    };

    MouseDevice g_Mouse;              // DAT_006167b8

    bool g_DeviceCreated = false;     // DAT_00616854
    bool g_CursorsReady = false;      // DAT_00616855
    bool g_InputActive = false;       // DAT_0061685c
    int g_DispatchDepth = 0;           // DAT_00616860 -- FUN_0041ef20 nesting; written only

    int g_CursorX = 0;                 // DAT_00616840
    int g_CursorY = 0;                 // DAT_00616844
    int g_CursorZ = 0;                 // DAT_00616848
    int g_MouseWheel = 0;              // DAT_0061684c
    unsigned g_MouseButtons = 0;       // DAT_00616850

    // DAT_006107d0 -- the axis multiplier, .data 1.0f; written only by LAB_0041d970.
    float g_MouseSpeed = 1.0f;
    // DAT_006107d4 / DAT_006107d8 -- the cursor position at the last press, .data -777 / -777.
    int g_LastClickX = -777;
    int g_LastClickY = -777;
    // DAT_006107dc -- .data 01; FUN_0041dd90 / FUN_0041dda0.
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

    // The cursor record FUN_0041df30 allocates (operator new 0x90) and FUN_0041e550 constructs.
    struct MouseCursor
    {
    private:
        FixedString<32> m_Name;       // +0x00 "nickname" (FUN_00420750)
        TexShape* m_Shape;       // +0x24 resolved by FUN_0041dae0 from ShapeName
        FixedString<24> m_ShapeName;  // +0x28 "shape" (FUN_00417c50, 0x18)
        float m_HotspotX;         // +0x44 "hotspot" [0]
        float m_HotspotY;         // +0x48 "hotspot" [1]
        unsigned char m_Color[4]; // +0x4c "color" R, G, B, A (each 0..0xff; A 0 reads as 0xff)
        CursorBlend m_Blend;      // +0x50 "blend" -- the FUN_0041f150 blend-mode switch
        float m_Scale;            // +0x54 "scale"
        float m_Angle;            // +0x58 "angle", or Spin * time
        float m_Spin;             // +0x5c "spin"
        unsigned m_FrameCount;    // +0x60 "anim" [1]
        unsigned m_Frame;         // +0x64
        float m_Fps;              // +0x68 "anim" [2]
        FixedString<32> m_AnimName;   // +0x6c "anim" [0] -- a printf format taking the frame

    public:
        // FUN_0041e550 -- the constructor FUN_0041df30 runs on the new record.
        void Construct();
        // FUN_0041dae0 (RET 8) -- frame, shape name and shape from the elapsed time.
        void Animate(ShapeDB* shapeDB, float time);
        // FUN_0041d9c0 (RET 0xc) -- the four corners of the cursor quad at X, Y.
        bool ComputeQuad(float* out, int x, int y) const;
        static void DrawCursor();
        static void LoadCursors(char const* path, IFileSystem* baseDir);

        FixedString<32> const& GetName() const { return m_Name; }
        unsigned GetFrameCount() const { return m_FrameCount; }
        void SetFrame(unsigned frame) { m_Frame = frame; }
    };

    // FUN_0041e550. Fps (+0x68) is not written by retail; operator new leaves it as it finds it.
    // The port zeroes it -- it is read only after "anim" has stored it (FUN_0041dae0 tests
    // m_AnimName first).
    void MouseCursor::Construct()
    {
        m_Name.length = 0;
        m_Name.data[0] = '\0';
        m_ShapeName.length = 0;
        m_ShapeName.data[0] = '\0';
        m_AnimName.length = 0;
        m_AnimName.data[0] = '\0';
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

    MouseCursor* g_Cursors[MAX_CURSORS] = {}; // DAT_00616744
    unsigned g_CursorCount = 0;                 // DAT_00616740 (LAB_0041dc10)
    MouseCursor* g_CurrentCursor = nullptr;    // DAT_00616858
    FixedString<32> g_DefaultCursorName = {0, {0}}; // DAT_00616794 (LAB_0041dc00)

    // FUN_0041e5a0.
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }

    // FUN_00420620 -- vsprintf into a 0x18-byte stack buffer, then TString<24> assignment
    // (length clamped to 0x17). Retail's vsprintf is unbounded and a longer result overruns its
    // frame; the port bounds the format to the same buffer, which gives the same string for
    // every result retail survives.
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

    // FUN_0041f8a0's / FUN_0041fd00's event: -1 - button in Key (0 for an index past the table,
    // which then leaves the three flag bytes unwritten), the flags, move 0, the index. Retail
    // builds it in an uninitialised stack slot; the fields no reader touches are zero here.
    void BuildButtonEvent(MouseEvent* event, unsigned buttonIndex, bool down, bool doubleFlag)
    {
        memset(event, 0, sizeof(*event));
        event->move = 0;
        event->buttonIndex = buttonIndex;
        if (buttonIndex >= 9)
        {
            event->record.key = 0;
            return;
        }
        // The nine-entry table on the stack: -1, -2, ... -9.
        event->record.key = (unsigned)(-1 - (int)buttonIndex);
        event->record.keyDown = down ? 1 : 0;
        event->record.repeat = 0;
        event->record.doubleClick = doubleFlag ? 1 : 0;
    }

    // FUN_0041f8a0 (thiscall, RET 0xc): build and queue a button / wheel event.
    void QueueButtonEvent(unsigned buttonIndex, bool down, bool doubleFlag)
    {
        MouseEvent event;
        BuildButtonEvent(&event, buttonIndex, down, doubleFlag);
        g_Mouse.events.push_back(event);
    }

    // FUN_0041f850: queue a move event -- only +0x1c is written.
    void QueueMoveEvent()
    {
        MouseEvent event;
        memset(&event, 0, sizeof(event));
        event.move = 1;
        g_Mouse.events.push_back(event);
    }

    // Unacquire the device (when there is one), drop the acquired / exclusive bits and empty the
    // queue: the prologue FUN_0041e790, FUN_0041f720 and FUN_004201a0(0) share.
    void UnacquireAndFlush()
    {
        if (g_Mouse.device != nullptr)
            g_Mouse.device->Unacquire();
        g_Mouse.flags = (unsigned char)(g_Mouse.flags & ~(MOUSE_ACQUIRED | MOUSE_EXCLUSIVE));
        g_Mouse.events.clear();
    }

    // FUN_0041e790 (thiscall, RET 4): resize the directInput buffer. Nothing happens when the
    // size is already right. SetProperty is called on the device without a null test.
    bool SetBufferSize(unsigned entries)
    {
        if (g_Mouse.bufferSize == entries)
            return false;

        UnacquireAndFlush();

        DIPROPDWORD property;
        property.diph.dwSize = 0x14;
        property.diph.dwHeaderSize = 0x10;
        property.diph.dwObj = 0;
        property.diph.dwHow = DIPH_DEVICE;
        property.dwData = entries;
        if (g_Mouse.device->SetProperty(DIPROP_BUFFERSIZE, &property.diph) < 0)
            return false;

        g_Mouse.bufferSize = entries;
        operator delete(g_Mouse.buffer);
        g_Mouse.buffer = nullptr;
        if (g_Mouse.bufferSize != 0)
        {
            g_Mouse.buffer = static_cast<DIDEVICEOBJECTDATA*>(
                operator new(g_Mouse.bufferSize * sizeof(DIDEVICEOBJECTDATA)));
        }
        return true;
    }

    // FUN_00420060 (thiscall, RET 8; the first argument, the window, is not read). No HRESULT is
    // tested: a failed DirectInput8Create leaves +0x0c null and the next call faults, as in
    // retail.
    void CreateDevice(bool buffered)
    {
        g_Mouse.doubleClickTime = GetDoubleClickTime();
        DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A,
                           reinterpret_cast<void**>(&g_Mouse.directInput), nullptr);
        g_Mouse.directInput->CreateDevice(GUID_SysMouse, &g_Mouse.device, nullptr);
        g_Mouse.device->SetDataFormat(&c_dfDIMouse2);

        unsigned char const flags = (unsigned char)(g_Mouse.flags | MOUSE_NEEDS_POLL);
        g_Mouse.flags = (unsigned char)((flags & ~MOUSE_BUFFERED) |
                                                   (buffered ? MOUSE_BUFFERED : 0));
        if ((g_Mouse.flags & MOUSE_BUFFERED) != 0)
            SetBufferSize(MOUSE_BUFFER_ENTRIES);
    }

    // The `if (!DAT_00616854) { DAT_00616854 = 1; FUN_00420060(DAT_0067eca0, 1); }` block every
    // entry point opens with (inlined in most of them).
    void EnsureDevice()
    {
        if (g_DeviceCreated)
            return;
        g_DeviceCreated = true;
        CreateDevice(true);
    }

    // FUN_004201a0 (thiscall, RET 4).
    void SetActive(bool active)
    {
        if (active)
        {
            g_Mouse.flags = (unsigned char)(g_Mouse.flags | MOUSE_ACTIVE);
            g_Mouse.remainder[1] = 0.0f;
            g_Mouse.remainder[0] = 0.0f;

            // A windowed session picks the cursor up where the OS pointer is.
            POINT point;
            if (g_Display.m_Width != 0 && g_Display.m_Height != 0 && g_Display.m_Fullscreen == 0 &&
                GetCursorPos(&point) != 0 && ScreenToClient(g_Client.window, &point) != 0)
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

        g_Mouse.flags = (unsigned char)(g_Mouse.flags & ~MOUSE_ACTIVE);
        UnacquireAndFlush();
        if (g_Mouse.device != nullptr)
        {
            g_Mouse.device->SetCooperativeLevel(g_Client.window,
                                                DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
            g_Mouse.flags = (unsigned char)(g_Mouse.flags & ~MOUSE_EXCLUSIVE);
        }

        CURSORINFO info;
        info.cbSize = 0x14;
        GetCursorInfo(&info);
        if ((info.flags & CURSOR_SHOWING) != 0)
            return;

        POINT point;
        point.x = g_CursorX;
        point.y = g_CursorY;
        if (ClientToScreen(g_Client.window, &point) != 0)
            SetCursorPos(point.x, point.y);
        while (ShowCursor(TRUE) <= 0)
        {
        }
    }

    // FUN_0041f720: take the device exclusive and foreground once. SetCooperativeLevel is called
    // without a null test on the device.
    bool SetExclusive()
    {
        if ((g_Mouse.flags & MOUSE_EXCLUSIVE) != 0)
            return (g_Mouse.flags & MOUSE_EXCLUSIVE) != 0;

        UnacquireAndFlush();
        HRESULT const result = g_Mouse.device->SetCooperativeLevel(
            g_Client.window, DISCL_EXCLUSIVE | DISCL_FOREGROUND);
        g_Mouse.flags = (unsigned char)((g_Mouse.flags & ~MOUSE_EXCLUSIVE) |
                                                   (result >= 0 ? MOUSE_EXCLUSIVE : 0));
        return (g_Mouse.flags & MOUSE_EXCLUSIVE) != 0;
    }

    // FUN_0041f7b0: acquire while the game window is in front, retrying up to 100 times while
    // directInput answers DIERR_INPUTLOST; in absolute mode latch the axis base.
    bool Acquire()
    {
        if ((g_Mouse.flags & MOUSE_ACQUIRED) != 0 || GetForegroundWindow() != g_Client.window)
            return (g_Mouse.flags & MOUSE_ACQUIRED) != 0;

        HRESULT result = 0;
        int attempt = 0;
        do
        {
            result = g_Mouse.device->Acquire();
            if (result != DIERR_INPUTLOST)
                break;
            ++attempt;
        } while (attempt < 100);

        g_Mouse.flags = (unsigned char)((g_Mouse.flags & ~MOUSE_ACQUIRED) |
                                                   (result >= 0 ? MOUSE_ACQUIRED : 0));
        if ((g_Mouse.flags & MOUSE_ACQUIRED) != 0 && (g_Mouse.flags & MOUSE_ABSOLUTE) != 0 &&
            g_Mouse.device->GetDeviceState(0x14, &g_Mouse.state) >= 0)
        {
            g_Mouse.absoluteBase[0] = g_Mouse.state.lX - g_CursorX;
            g_Mouse.absoluteBase[1] = g_Mouse.state.lY - g_CursorY;
            g_Mouse.absoluteBase[2] = g_Mouse.state.lZ - g_CursorZ;
        }
        return (g_Mouse.flags & MOUSE_ACQUIRED) != 0;
    }

    // Surface width (DAT_00610850) * 0.00125 * DAT_006107d0, kept unrounded as on the x87 stack.
    double AxisScale()
    {
        return (double)static_cast<int>(g_RenderSurfaceWidth) * AXIS_SCALE *
               (double)g_MouseSpeed;
    }

    // One X / Y / Z step. Absolute mode: the position is (value - base) * scale, truncated.
    // Relative mode: value * scale plus the carried fraction; the whole part (ftol truncates)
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

    // The press bookkeeping FUN_0041fa10 and FUN_0041fd90 inline: a press within the double-click time of the previous one
    // on this button, and within four pixels of the previous press on either axis, is a double
    // click; the button's time is then pulled back by one double-click time so a third press does
    // not pair with the second.
    bool DetectDoubleClick(unsigned buttonIndex, unsigned timestamp)
    {
        unsigned const previous = g_Mouse.lastPressTime[buttonIndex];
        unsigned const elapsed = (timestamp > previous) ? timestamp - previous : 0;
        int const dx = g_CursorX - g_LastClickX;
        int const dy = g_CursorY - g_LastClickY;
        g_LastClickX = g_CursorX;
        g_LastClickY = g_CursorY;
        if (elapsed < g_Mouse.doubleClickTime && abs(dx) <= DOUBLE_CLICK_SLOP &&
            abs(dy) <= DOUBLE_CLICK_SLOP)
        {
            g_Mouse.lastPressTime[buttonIndex] = timestamp - g_Mouse.doubleClickTime;
            return true;
        }
        g_Mouse.lastPressTime[buttonIndex] = timestamp;
        return false;
    }

    // A button changed state: keep DAT_00616850, detect the double click on a press, queue it.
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

    // FUN_0041fa10: drain the directInput buffer. Axis records are skipped in buffered mode
    // (FUN_0041fd90 reads the axes from the immediate state instead); buttons always count, with
    // the record's own timestamp.
    bool ReadBuffered()
    {
        DWORD count = g_Mouse.bufferSize;
        HRESULT const result = g_Mouse.device->GetDeviceData(sizeof(DIDEVICEOBJECTDATA),
                                                             g_Mouse.buffer, &count, 0);
        bool const ok = result >= 0;
        if (!ok || count == 0)
            return ok;

        DWORD index = 0;
        for (; index < count; ++index)
        {
            DIDEVICEOBJECTDATA const* const entry = &g_Mouse.buffer[index];
            bool const absolute = (g_Mouse.flags & MOUSE_ABSOLUTE) != 0;
            switch (entry->dwOfs)
            {
            case DIMOFS_X:
                if ((g_Mouse.flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.absoluteBase[0],
                              AxisScale(), &g_Mouse.remainder[0], &g_CursorX);
                }
                break;
            case DIMOFS_Y:
                if ((g_Mouse.flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.absoluteBase[1],
                              AxisScale(), &g_Mouse.remainder[1], &g_CursorY);
                }
                break;
            case DIMOFS_Z:
                if ((g_Mouse.flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis(static_cast<int>(entry->dwData), absolute, g_Mouse.absoluteBase[2],
                              (double)WHEEL_SCALE, &g_Mouse.remainder[2],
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

    // FUN_0041fd90: the immediate state -- all three axes, then every button whose bit in
    // DAT_00616850 disagrees with the device, stamped with the frame time FUN_0042d670.
    bool ReadImmediate()
    {
        HRESULT const result = g_Mouse.device->GetDeviceState(0x14, &g_Mouse.state);
        bool const ok = result >= 0;
        if (!ok)
            return false;

        ApplyAxis(g_Mouse.state.lX, (g_Mouse.flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.absoluteBase[0], AxisScale(), &g_Mouse.remainder[0], &g_CursorX);
        ApplyAxis(g_Mouse.state.lY, (g_Mouse.flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.absoluteBase[1], AxisScale(), &g_Mouse.remainder[1], &g_CursorY);
        ApplyAxis(g_Mouse.state.lZ, (g_Mouse.flags & MOUSE_ABSOLUTE) != 0,
                  g_Mouse.absoluteBase[2], (double)WHEEL_SCALE,
                  &g_Mouse.remainder[2], &g_CursorZ);

        unsigned const timestamp = static_cast<unsigned>(GetClientFrameTimestampMs());
        unsigned index = 0;
        for (; index < MOUSE_BUTTON_COUNT; ++index)
        {
            bool const down = (g_Mouse.state.rgbButtons[index] >> 7) != 0;
            bool const held = (g_MouseButtons & (1u << index)) != 0;
            if (down == held)
                continue;
            OnButtonChange(index, down, timestamp);
        }
        return ok;
    }

    // FUN_0041f970 (thiscall, RET 8): keep a moved cursor on the surface. Without flags bit 0x10
    // (a windowed session) leaving the surface asks the caller to release the mouse instead.
    bool ClampOrRelease(int dx, int dy)
    {
        bool const mayRelease = (g_Mouse.flags & MOUSE_CLAMP_TO_SURFACE) == 0;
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

    // FUN_0041dae0 (thiscall on the cursor, RET 8: ShapeDB, time). An animated cursor picks its
    // frame from the elapsed time and re-formats its shape name; the shape is looked up whenever
    // it is not resolved; a spinning cursor's angle follows the time.
    void MouseCursor::Animate(ShapeDB* shapeDB, float time)
    {
        if (m_AnimName.length != 0 &&
            (m_FrameCount > 1 || m_ShapeName.length == 0))
        {
            // x87 equality test: skipped only when Fps equals 0 (a NaN does not skip).
            if (!(m_Fps == 0.0f))
            {
                unsigned const tick =
                    (unsigned)(int)((double)time *
                                                           (double)m_Fps);
                m_Frame = tick % m_FrameCount;
            }
            FormatShapeName(&m_ShapeName, m_AnimName.data, m_Frame);
            m_Shape = nullptr;
        }

        if (m_Shape == nullptr)
        {
            // The ShapeDB.h:0xf2 find, inlined (key FUN_004205c0, cache FUN_00420690, lookup
            // FUN_004206c0, warning with ShapeDB.h's full path).
            TexShape* const found = shapeDB->Find(m_ShapeName.data, g_ShapeDBHeaderFull);
            m_Shape = found;
            if (found == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor shape (%s)\n", g_MouseCpp,
                      0x430, m_ShapeName.data);
            }
        }

        // The same equality test on Spin.
        if (!(m_Spin == 0.0f))
            m_Angle = time * m_Spin;
    }

    // FUN_0041d9c0 (thiscall on the cursor, RET 0xc: out[8], x, y): the four corners of the
    // cursor quad, rotated by Angle about the hotspot and scaled by Scale and the surface width.
    bool MouseCursor::ComputeQuad(float* out, int x, int y) const
    {
        // Port-only Hor+: the cursor keeps its size relative to the height-scaled interface
        // (retail scales by the surface width itself).
        float const surfaceScale = (float)(
            WidescreenEquivalentSurfaceWidth() * (double)CURSOR_QUAD_SCALE);
        if (m_Shape == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing shape (%s)\n", g_MouseCpp, 0x401,
                  m_Name.data);
            return m_Shape != nullptr;
        }

        double const width = (double)m_Shape->m_PixelW;
        double const height = (double)m_Shape->m_PixelH;
        // S stays on the x87 stack; C is stored to a float first.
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
        float const sineWidth = (float)(sine * width);   // [param_3]
        float const sineHeight = (float)(sine * height); // [param_1]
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

    // FUN_00405840's object: {Pipeline, State, Saved}. Built in place (GetRenderState, slot
    // 0xf4) and restored by FUN_00405840 (SetRenderState, slot 0xf0).
    struct RenderStateSave
    {
        IRenderPipeline* pipeline;
        int state;
        int saved;
    };

    // Build the saver from the current DALib::g_Pipeline, then force Value through the saver's own
    // pipeline and state, as retail does after every GetRenderState.
    void RenderStateSaveAndSet(RenderStateSave* save, int state, int value)
    {
        save->pipeline = DALib::g_Pipeline;
        save->state = state;
        save->pipeline->GetRenderState((D3DRENDERSTATETYPE)state, &save->saved);
        save->pipeline->SetRenderState((D3DRENDERSTATETYPE)save->state, value);
    }

    void RenderStateRestore(RenderStateSave* save)
    {
        save->pipeline->SetRenderState((D3DRENDERSTATETYPE)save->state, save->saved);
    }

    // Tail of FUN_0041f150: animate and draw the cursor in use.
    void MouseCursor::DrawCursor()
    {
        if (g_MouseCursorDrawFlag == 0)
            return;

        if (g_CurrentCursor != nullptr)
        {
            float const time = (float)GetClientElapsedTime(); // FUN_0042d660
            g_CurrentCursor->Animate(&g_MouseShapeDB, time);
        }

        if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_DRAW_MOUSE) == 0)
            return;
        if (g_CurrentCursor == nullptr)
            return;
        TexShape* const shape = g_CurrentCursor->m_Shape;
        if (shape == nullptr)
            return;

        Win3DSetOrtho2D(); // FUN_004225e0

        RenderStateSave zEnable;
        RenderStateSaveAndSet(&zEnable, RS_Z_ENABLE, 0);
        RenderStateSave cullMode;
        RenderStateSaveAndSet(&cullMode, RS_CULL_MODE, D3DCULL_NONE);
        RenderStateSave alphaTest;
        RenderStateSaveAndSet(&alphaTest, RS_ALPHA_TEST_ENABLE, 0);

        Win3DBindTexture(shape->GetGPUHandle(0)); // FUN_00425640 / FUN_004220a0
        unsigned char filterToken = 0;                    // the ECX both filter calls get
        Win3DSetTextureFilterLinear(&filterToken);         // FUN_004223d0
        Win3DSetTextureFilterPoint();                      // FUN_00422410
        Win3DColor4Ubv(g_CurrentCursor->m_Color);            // FUN_00421ba0

        // The blend switch on +0x50.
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
            Win3DTexCoord2f(shape->m_U0, shape->m_V0);
            Win3DVertex3f(quad[0], quad[1], 0.0f);
            Win3DTexCoord2f(shape->m_U1, shape->m_V0);
            Win3DVertex3f(quad[2], quad[3], 0.0f);
            Win3DTexCoord2f(shape->m_U1, shape->m_V1);
            Win3DVertex3f(quad[4], quad[5], 0.0f);
            Win3DTexCoord2f(shape->m_U0, shape->m_V1);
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

    // FUN_0041df30(Path, BaseDir): every [Cursor] section with a nickname becomes a cursor record.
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
            cursor->m_Name = nickname; // FUN_00420750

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
                        cursor->m_ShapeName.length = 0;
                        cursor->m_ShapeName.data[0] = '\0';
                    }
                    else
                    {
                        cursor->m_ShapeName.length =
                            CopyBoundedString(cursor->m_ShapeName.data, 0x18, shape);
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
                    // A TString<0x80> on the stack, then the frame count and the rate.
                    FixedString<0x80> format;
                    format.length = 0;
                    format.data[0] = '\0';
                    char const* const text = reader.GetValueString(0);
                    if (text != nullptr)
                        format.length = CopyBoundedString(format.data, 0x80, text);
                    double const frames = (double)reader.GetValueFloat(1);
                    float const fps = reader.GetValueFloat(2);
                    cursor->m_AnimName = format.data;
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

void ClientInputOnMouseMove()
{
    // FUN_0041e890: gated on DAT_0061685c; the device ensure and FUN_004201a0(1) inlined.
    if (!g_InputActive)
        return;
    EnsureDevice();
    SetActive(true);
}

void ClientInputOnFocusGained()
{
    // FUN_0041eac0.
    EnsureDevice();
    SetActive(true);
    g_InputActive = true;
}

void ClientInputOnFocusLost()
{
    // FUN_0041ecf0.
    EnsureDevice();
    SetActive(false);
    g_InputActive = false;
}

void MouseSetEnabled(bool enable, int width, int height, bool fullscreen)
{
    // FUN_00420350 (cdecl). Width and Height are pushed by both callers and never read.
    (void)width;
    (void)height;

    if (!enable)
    {
        // The device ensure, FUN_004201a0(0) inlined, DAT_0061685c = 0.
        EnsureDevice();
        SetActive(false);
        g_InputActive = false;
        return;
    }

    // A windowed session only takes the mouse while the window has the focus.
    if (!fullscreen && GetFocus() != g_Client.window)
        return;

    EnsureDevice();
    g_Mouse.flags = (unsigned char)((g_Mouse.flags & ~MOUSE_CLAMP_TO_SURFACE) |
                                               (fullscreen ? MOUSE_CLAMP_TO_SURFACE : 0));
    // Retail repeats the object / device ensure; both are no-ops now.
    EnsureDevice();
    SetActive(true);
    g_InputActive = true;
}

void MouseDispatchEvents()
{
    // FUN_0041ef20.
    EnsureDevice();
    ++g_DispatchDepth;
    while (!g_Mouse.events.empty())
    {
        MouseEvent event = g_Mouse.events.front();
        g_Mouse.events.pop_front();

        if (event.move != 0)
        {
            HUDPostCommand(USER_MOVE, 0); // FUN_005763b0(5, 0)
            continue;
        }
        if (event.record.key == 0)
            continue;
        // An unclaimed left press goes to FUN_0045a270(WM_LBUTTONDOWN, 0, 0).
        if (!KeyMapRouteMouseEvent(&event.record) && event.buttonIndex == 0 &&
            event.record.keyDown != 0)
        {
            NNMainButtonOnUnclaimedMouse(0x201, 0, 0);
        }
    }
    --g_DispatchDepth;
}

void MouseFrameUpdate()
{
    // FUN_0041f150 -- nothing at all until the cursors are loaded (DAT_00616855).
    if (!g_CursorsReady)
        return;

    EnsureDevice();
    if (g_Mouse.device != nullptr && (g_Mouse.flags & MOUSE_ACTIVE) != 0 && SetExclusive() &&
        Acquire())
    {
        if ((g_Mouse.flags & MOUSE_NEEDS_POLL) != 0)
            g_Mouse.device->Poll();

        int const startX = g_CursorX;
        int const startY = g_CursorY;
        int const startZ = g_CursorZ;

        // Buffered mode reads the buffer (its result lands in bit 2 for
        // a moment) and then the immediate state; otherwise the buffer when there is one, else
        // the immediate state. The last read decides bit 2.
        bool read = false;
        if ((g_Mouse.flags & MOUSE_BUFFERED) != 0)
        {
            read = ReadBuffered();
            g_Mouse.flags = (unsigned char)((g_Mouse.flags & ~MOUSE_ACQUIRED) |
                                                       (read ? MOUSE_ACQUIRED : 0));
            read = ReadImmediate();
        }
        else if (g_Mouse.bufferSize != 0)
        {
            read = ReadBuffered();
        }
        else
        {
            read = ReadImmediate();
        }
        g_Mouse.flags = (unsigned char)((g_Mouse.flags & ~MOUSE_ACQUIRED) |
                                                   (read ? MOUSE_ACQUIRED : 0));

        int const dx = g_CursorX - startX;
        int const dy = g_CursorY - startY;
        int wheel = g_CursorZ - startZ;
        if (dx == 0 && dy == 0)
        {
            g_Mouse.moved = false;
        }
        else
        {
            g_Mouse.moved = true;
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

void MouseInitCursors()
{
    // FUN_0041e5c0.
    g_MouseShapeDB.Load("mouse.ini", DALib::g_Data); // FUN_00425b30
    MouseCursor::LoadCursors("mouse.ini", DALib::g_Data);         // FUN_0041df30
    g_CursorsReady = true;
    MouseSetCursor("DEFAULT", false);
}

void MouseShutdown()
{
    // FUN_0041e610. The device ensure runs first, so a session that never created the device
    // creates it here only to release it.
    EnsureDevice();
    if (g_Mouse.device != nullptr)
    {
        g_Mouse.device->Unacquire();
        if (g_Mouse.device != nullptr)
        {
            g_Mouse.device->Release();
            g_Mouse.device = nullptr;
        }
    }
    if (g_Mouse.directInput != nullptr)
    {
        g_Mouse.directInput->Release();
        g_Mouse.directInput = nullptr;
    }

    g_CurrentCursor = nullptr;
    unsigned index = 0;
    for (; index < g_CursorCount; ++index)
    {
        operator delete(g_Cursors[index]);
        g_Cursors[index] = nullptr;
    }
    g_CursorCount = 0;
    g_MouseShapeDB.Clear(); // FUN_00425a20
    g_CursorsReady = false;
}

void MouseSetCursor(char const* name, bool setDefault)
{
    // FUN_0041dde0.
    if (setDefault)
        g_DefaultCursorName = name;

    if (!g_CursorsReady)
        return;
    // The cursor already in use is left alone. (A null Name reaches DACOM stricmp
    // here only while a cursor is set; no caller in the PE passes one.)
    if (g_CurrentCursor != nullptr && _stricmp(g_CurrentCursor->GetName().data, name) == 0)
        return;

    MouseCursor* found = nullptr;
    if (name != nullptr)
    {
        char const* wanted = name;
        if (_stricmp(name, "DEFAULT") == 0)
            wanted = g_DefaultCursorName.data;
        unsigned index = 0;
        for (; index < g_CursorCount; ++index)
        {
            if (_stricmp(g_Cursors[index]->GetName().data, wanted) == 0)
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

bool MouseIsArrowCursor()
{
    // FUN_0041ddb0.
    return g_CurrentCursor != nullptr && _stricmp(g_CurrentCursor->GetName().data, "Arrow") == 0;
}

int GetClientMouseWheel()
{
    return g_MouseWheel;
}

unsigned GetClientMouseButtons()
{
    return g_MouseButtons;
}

// LAB_0041d970 -- apply of the perf option "mouse_speed": clamp to [DAT_005c7474 = 0.0,
// DAT_005c75dc = 1.0], then * DAT_005c94fc (1.75) + DAT_005c94f8 (0.25) into DAT_006107d0,
// rounded once to float as on the x87. A NaN fails both compares and passes through, as in
// retail.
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

unsigned char GetClientMouseCursorDrawFlag()
{
    // FUN_0041dd90.
    return g_MouseCursorDrawFlag;
}

void SetClientMouseCursorDrawFlag(unsigned char value)
{
    // FUN_0041dda0.
    g_MouseCursorDrawFlag = value;
}
