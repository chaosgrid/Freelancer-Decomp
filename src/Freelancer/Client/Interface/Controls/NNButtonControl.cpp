// The button controls: construction, Init and Create from ini properties, state handling,
// drawing and mouse and key input. Declared in NNButtonControl.h.
//
// Retail: freelancer.exe, class ButtonControl.

#include "NNButtonControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"

#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "ButtonMontage.h"
#include "NNToolTipControl.h"
#include "UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/ThirdPersonCamera.h"
#include "ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <math.h>
#include <string.h>

CWinfactory<CNNButtonControl> g_ButtonControlFactory("ButtonControl");
CWinfactory<CNNToggleButtonControl> g_ToggleButtonControlFactory("ToggleButtonControl");
CWinfactory<CNNRichTextButtonControl> g_RichTextButtonControlFactory("RichTextButtonControl");

// Helpers local to this file.
namespace
{
    // The 3DMathEngine this file acquires on first use, shared by SetOrientation and
    // MouseEvent.
    CI3DMathEngine* g_ButtonMathEngine = nullptr;

    CI3DMathEngine* ButtonMathEngine()
    {
        if (g_ButtonMathEngine == nullptr)
            g_ButtonMathEngine = Acquire3DMathEngine();
        return g_ButtonMathEngine;
    }

    float const ONE = 1.0f;
    float const INV255 = 1.0f / 255.0f;
    // The body draw's icon size without a montage tile
    float const DEFAULT_ICON_SIZE = 0.022f;
    float const SQRT2 = 1.41421354f;

    bool HasInstance(CWinControl const* control)
    {
        return control->GetMeshHolder().EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    // The parent notification: when the parent is a WinControl, its SetProperty with
    // (msg, this as a WinControl, 0).
    intptr_t TellParent(CWinControl* self, int msg)
    {
        CWin3D* const parent = self->GetParent();
        if (parent == nullptr)
            return 0;
        CWinControl* const parentControl = parent->AsWinControl();
        if (parentControl == nullptr)
            return 0;
        return parentControl->SetProperty(msg, reinterpret_cast<uintptr_t>(self->AsWinControl()),
                                          0);
    }

    // The tile search of Init and Create: loads ButtonMontage on first use, then the first tile
    // whose name stricmp-equals path, else null.
    ButtonMontageTile* FindMontageTileForPath(char const* path)
    {
        if (!g_ButtonMontageLoaded)
            LoadButtonMontage();
        int const count = (int)g_ButtonMontageTiles.size();
        for (int index = 0; index < count; ++index)
        {
            if (_stricmp(g_ButtonMontageTiles[index].Name.c_str(), path) == 0)
                return &g_ButtonMontageTiles[index];
        }
        return nullptr;
    }

    // The holder tint the body draw and Draw write before submitting the instance: bytes 0..2
    // into user floats 0..2, byte 3 into user float 4, each times 1/255.
    void SetHolderTint(CClientMeshHolder* holder, unsigned char const* rgba)
    {
        holder->SetUserFloat(0, (float)((double)rgba[0] * INV255));
        holder->SetUserFloat(1, (float)((double)rgba[1] * INV255));
        holder->SetUserFloat(2, (float)((double)rgba[2] * INV255));
        holder->SetUserFloat(4, (float)((double)rgba[3] * INV255));
    }

    // The button body: the ButtonMontage icon at the instance's position (or
    // Placement.translation + Offset) through NNMontageDrawTileAt, sized by the tile's scale
    // (the instance's extent when the scale is 0; 0.022 without a tile), times sqrt(2); when no
    // icon was drawn and an instance is bound, the instance tinted by rgba. The original also
    // takes m_MontageMode as a third argument and never reads it.
    // Retail: 0x00559aa0
    void ButtonDrawBody(CNNButtonControl* button, unsigned char const* rgba)
    {
        float size = DEFAULT_ICON_SIZE;
        ButtonMontageTile* const tile = button->MontageTile;
        if (tile != nullptr)
        {
            size = tile->Scale;
            if (size == 0.0f)
            {
                // No instance test, as in the original.
                Vector centre;
                DALib::g_Engine->GetInstanceExtent(button->GetMeshHolder().EngineInstance, 1, &size,
                                                 &centre);
            }
        }
        size = size * SQRT2;

        Vector where;
        if (HasInstance(button))
        {
            const Vector* const placed = button->GetMeshHolder().GetPosition();
            where = *placed;
        }
        else
        {
            where.x = button->Offset.x + button->Placement.translation.x;
            where.y = button->Placement.translation.y + button->Offset.y;
            where.z = button->Placement.translation.z + button->Offset.z;
        }

        if (NNMontageDrawTileAt(tile, &where.x, rgba, size, MONTAGE_MIRROR_NONE, 0.0f))
            return;
        if (!HasInstance(button))
            return;
        SetHolderTint(&button->GetMeshHolder(), rgba);
        button->GetMeshHolder().SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
    }

    void SetRGBA(unsigned char* out, unsigned char r, unsigned char g, unsigned char b,
                 unsigned char a)
    {
        out[0] = r;
        out[1] = g;
        out[2] = b;
        out[3] = a;
    }
} // namespace

// Retail: 0x0055a490
void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs)
{
    *outCommandID = 0;
    *outToolTipIDs = 0;
    if (_stricmp(keyName, "tractor") == 0)
    {
        *outCommandID = USER_TRACTOR_BEAM;
        *outToolTipIDs = 0xbc2;
        return;
    }
    if (_stricmp(keyName, "next") == 0)
    {
        *outCommandID = USER_NEXT_TARGET;
        *outToolTipIDs = 0xbb9;
        return;
    }
    if (_stricmp(keyName, "prev") == 0)
    {
        *outCommandID = USER_PREV_TARGET;
        *outToolTipIDs = 0xbba;
        return;
    }
    if (_stricmp(keyName, "next_subtarget") == 0)
    {
        *outCommandID = USER_NEXT_SUBTARGET;
        *outToolTipIDs = 0x41f;
        return;
    }
    if (_stricmp(keyName, "prev_subtarget") == 0)
    {
        *outCommandID = USER_PREV_SUBTARGET;
        *outToolTipIDs = 0x420;
    }
}

// Retail: 0x0055a560
CNNButtonControl::CNNButtonControl()
    : m_ToolTip2IDs(0)
    , m_ButtonBits(0)
    , m_ButtonOptionBits(0)
    , m_Spin(0)
    , m_Blink(0)
    , m_BlinkPhase(0)
    , m_MontageMode(0)
    , m_UseColour(0)
    , m_Glow(0)
    , MontageTile(nullptr)
    , m_SpinAngle(0.0f)
    , m_SpinSpeed(180.0f)
    , m_BlinkTimer(0.0f)
    , m_GlowARGB(0)
    , m_CommandID(0)
    , m_UISoundSlot(0)
{
    // Two empty strings, m_Colour = 0, then the masks on m_ButtonBits and m_ButtonOptionBits;
    // the bits the masks keep are whatever the allocation held in the original and 0 here.
    // The original constructor does not write MontageTile and m_GlowARGB (Init / Create and
    // Draw write them); here they start at null / 0.
    m_Colour[0] = 0;
    m_Colour[1] = 0;
    m_Colour[2] = 0;
    m_Colour[3] = 0;
    m_ButtonBits = (unsigned char)(m_ButtonBits & BUTTON_DOUBLE_CLICK);
    m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~(BUTTON_NO_MESH_RENDER | BUTTON_DRAW_WHILE_INACTIVE)) |
        BUTTON_ENABLED | BUTTON_LIGHT_WHILE_PRESSED | BUTTON_PULSE_WHEN_HOVERED);
}

// Retail: 0x0055d610
CNNButtonControl::~CNNButtonControl()
{
    // A button still holding the capture leaves the capture stack; then the two strings
    // (m_SoundName first) and CWinControl's destructor.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
        CWin3D::RemoveCapture(this);
}

// Retail: 0x0055b4a0
void CNNButtonControl::SetPosition(Vector const* newPosition)
{
    m_RequestedPosition = *newPosition;
    m_Attached = 1;

    Vector placed;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        Vector attach;
        GetAttachPosition(&attach);
        placed.x = newPosition->x + attach.x;
        placed.y = attach.y + newPosition->y;
        placed.z = attach.z + newPosition->z;
    }
    else
    {
        placed = *newPosition;
    }
    CWinControl::SetPosition(&placed);

    // The instance is placed again, at Placement.translation (+ Offset under
    // WIN_POSITION_ADD_OFFSET).
    if (!HasInstance(this))
        return;
    Vector instance;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        instance.x = Offset.x + Placement.translation.x;
        instance.y = Offset.y + Placement.translation.y;
        instance.z = Offset.z + Placement.translation.z;
    }
    else
    {
        instance = Placement.translation;
    }
    DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &instance);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
}

// Retail: 0x0055b5c0
void CNNButtonControl::SetOrientation(Matrix const* newOrientation)
{
    // The new orientation times the attach orientation through the 3DMathEngine's MulMatrix
    // into Placement.rotation, then onto the instance. Unlike CWinControl's it does not recurse
    // into children.
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    ButtonMathEngine()->MulMatrix(result, *newOrientation,
                                  attach);
    Placement.rotation = result;
    if (!HasInstance(this))
        return;
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &Placement.rotation);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
}

// Retail: 0x0055a6b0
bool CNNButtonControl::Create(CWin3D* newParent, void* data)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr)
    {
        while (ini->ReadValue())
        {
            if (ini->IsValue("mesh"))
            {
                SetMesh(ini->GetValueString(), 0);
                continue;
            }
            if (ini->IsValue("mesh2"))
            {
                m_Mesh2.assign(ini->GetValueString());
                continue;
            }
            if (ini->IsValue("button_sound"))
            {
                char const* const value = ini->GetValueString();
                if (value[0] == '\0')
                    continue;
                m_SoundName.assign(value);
                m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str());
                continue;
            }
            if (ini->IsValue("event"))
            {
                // A null value still reaches the lookup; only an empty one is
                // skipped.
                char const* const value = ini->GetValueString();
                if (value != nullptr && value[0] == '\0')
                    continue;
                ButtonKeyCommandLookup(value, &m_CommandID, &m_ToolTipIDs);
                if (m_CommandID != 0 || m_ToolTipIDs != 0)
                    RefreshAttachment();
                continue;
            }
            if (ini->IsValue("offset"))
            {
                float const y = ini->GetValueFloat(1);
                float const x = ini->GetValueFloat(0);
                float const z = ini->GetValueFloat(2);
                Offset = {x, y, z};
                if (!HasInstance(this))
                    continue;

                // The instance moves to Placement.translation + Offset.
                Vector placed;
                placed.z = Offset.z + Placement.translation.z;
                placed.y = Offset.y + Placement.translation.y;
                placed.x = Placement.translation.x + Offset.x;
                DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &placed);
                DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
                continue;
            }
            if (ini->IsValue("hardpoint"))
            {
                // The attach transform is reset, then filled from the new parent's
                // hardpoint of that name. The name itself is not kept (m_HardpointName is
                // untouched).
                MatrixSetIdentity(m_AttachXform.rotation);
                m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
                if (newParent == nullptr)
                    continue;
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl == nullptr)
                    continue;
                parentControl->GetHardpointTransform(ini->GetValueString(), &m_AttachXform);
                continue;
            }
            if (ini->IsValue("mouse_size"))
            {
                float const y = ini->GetValueFloat(1);
                float const x = ini->GetValueFloat(0);
                float const z = ini->GetValueFloat(2);
                HalfExtents = {x, y, z};
                continue;
            }
            if (ini->IsValue("no_mesh_render"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_NO_MESH_RENDER : 0;
                m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) | bit);
                continue;
            }
            if (ini->IsValue("action_button"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_ACTION : 0;
                m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_ACTION) | bit);
                continue;
            }
            if (ini->IsValue("no_color_change"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_NO_COLOR_CHANGE : 0;
                m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_NO_COLOR_CHANGE) | bit);
                continue;
            }
            if (ini->IsValue("no_z_enable"))
            {
                m_NoZEnable = (ini->GetValueFloat(0) != 0.0f) ? 1 : 0;
                continue;
            }
            if (ini->IsValue("tooltip"))
            {
                m_ToolTipIDs = (int)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("tooltip2"))
                m_ToolTip2IDs = (int)ini->GetValueFloat(0);
        }

        // The ButtonMontage tile of the (possibly just loaded) mesh path.
        MontageTile = FindMontageTileForPath(m_MeshPath);
    }

    // The parent is re-placed at its own position, which positions this
    // control with it.
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->Placement.translation);
    return true;
}

// Retail: 0x0055b660
void CNNButtonControl::Update()
{
    // CWin3D's child walk first.
    CWin3D::Update();

    // While the button holds the capture, follow the cursor and set / clear
    // BUTTON_LIT_WHILE_PRESSED as it moves on and off.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        Win3DCursorRay(&ray);
        if (HitTest(&ray))
        {
            if ((m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) == 0)
            {
                m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_LIT_WHILE_PRESSED);
                TellParent(this, WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset();
                    TellParent(this, WIN_NOTIFY_HIGHLIGHT);
                }
            }
        }
        else if ((m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) != 0)
        {
            m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_LIT_WHILE_PRESSED);
            TellParent(this, WIN_NOTIFY_CAPTURED_LEAVE);
            TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
        }
    }

    // The blink. The timer gains the frame time; every whole second past 1.0 flips
    // m_BlinkPhase (x87: "not above", unordered included, stops).
    if (m_Blink == 0)
        return;
    double timer = GetClientFrameTimeCapped() + (double)m_BlinkTimer;
    m_BlinkTimer = (float)timer;
    if (!(timer > ONE))
        return;
    unsigned char phase = m_BlinkPhase;
    do
    {
        timer = timer - ONE;
        phase = (phase == 0) ? 1 : 0;
    } while (timer > ONE);
    m_BlinkTimer = (float)timer;
    m_BlinkPhase = phase;
}

// Retail: 0x0055af90
void CNNButtonControl::Draw()
{
    // Port-only: owners that walk their children themselves (CHUDTargetBase, CNNMainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    m_GlowARGB = 0;
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_BUTTON_CONTROLS) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if ((m_ButtonOptionBits & BUTTON_DRAW_WHILE_INACTIVE) == 0 && !HasFlag(WIN3D_ACTIVE))
        return;
    if (m_Blink != 0 && m_BlinkPhase != 0)
        return;

    DrawChildren();
    unsigned char const savedSelected = (unsigned char)((m_ButtonBits >> 6) & 1);

    if (m_Spin != 0)
    {
        // The spin. With a positive speed the angle runs forward while BUTTON_HOVERED is
        // set, otherwise it winds back to 0 the short way (up through 359, down through 1).
        double const frame = GetClientFrameTimeCapped();
        if (m_SpinSpeed > 0.0f)
        {
            double const step = frame * m_SpinSpeed;
            if ((m_ButtonBits & BUTTON_HOVERED) != 0)
            {
                m_SpinAngle = (float)(step + m_SpinAngle);
            }
            else if (m_SpinAngle > 180.0f)
            {
                double const angle = step + step + m_SpinAngle;
                m_SpinAngle = (float)angle;
                if (angle > 359.0)
                    m_SpinAngle = 0.0f;
            }
            else
            {
                double const angle = m_SpinAngle - (step + step);
                m_SpinAngle = (float)angle;
                if (angle < ONE)
                    m_SpinAngle = 0.0f;
            }
        }
        // Wrap into (-360, 360).
        if (m_SpinAngle >= 360.0f)
            m_SpinAngle = m_SpinAngle - 360.0f;
        else if (m_SpinAngle <= -360.0f)
            m_SpinAngle = m_SpinAngle + 360.0f;

        // RotateMatrix({0, angle, 0}) onto the instance. As in the original, there is no
        // instance test here.
        Vector angles;
        angles = {0.0f, m_SpinAngle, 0.0f};
        Matrix spun = RotateMatrix(angles);
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &spun);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
    }

    // The colours. Glow starts black. The original tests BUTTON_ACTION here, but both arms
    // produce the same pair, so the test is left out.
    unsigned char glow[4] = {0, 0, 0, 0};
    unsigned char body[4] = {0, 0, 0, 0};
    if (!HasFlag(WIN3D_ACTIVE))
    {
        // Inactive: grey, and the selected / lit bits are dropped.
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~(BUTTON_SELECTED | BUTTON_LIT_WHILE_PRESSED));
        SetRGBA(glow, 0x80, 0x80, 0x80, 0xff);
        SetRGBA(body, 0x80, 0x80, 0x80, 0xff);
    }
    else if ((m_ButtonBits & BUTTON_SELECTED) != 0 || ((m_ButtonOptionBits & BUTTON_LIGHT_WHILE_PRESSED) != 0 && (m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) != 0))
    {
        // Selected, or lit while pressed: yellow.
        SetRGBA(glow, 0xff, 0xff, 0x00, 0xff);
        SetRGBA(body, 0xff, 0xff, 0x00, 0xff);
    }
    else if ((m_ButtonBits & BUTTON_FOCUSED) != 0 || ((m_ButtonBits & BUTTON_HOVERED) != 0 && (m_ButtonOptionBits & BUTTON_PULSE_WHEN_HOVERED) != 0))
    {
        // Focused, or hovered with the hover pulse on: two pulse samples.
        unsigned long pulse = 0;
        NNUIPulseBlendARGB(&pulse);
        memcpy(body, &pulse, sizeof(body));
        NNUIPulseBlendARGB(&pulse);
        memcpy(glow, &pulse, sizeof(glow));
    }
    else
    {
        // Idle: the palette cyan.
        memcpy(glow, &g_NNPaletteCyan, sizeof(glow));
        memcpy(body, &g_NNPaletteCyan, sizeof(body));
    }
    if ((m_ButtonBits & BUTTON_NO_COLOR_CHANGE) != 0)
        SetRGBA(body, 0xff, 0xff, 0xff, 0xff); // no_color_change
    if (m_UseColour != 0)
    {
        memcpy(body, m_Colour, sizeof(body));
        memcpy(glow, m_Colour, sizeof(glow));
    }

    // The body, unless no_mesh_render.
    if ((m_ButtonOptionBits & BUTTON_NO_MESH_RENDER) == 0)
    {
        if (m_Spin != 0 && (m_ButtonBits & BUTTON_HOVERED) != 0)
        {
            if (HasInstance(this))
            {
                SetHolderTint(&m_MeshHolder, body);
                m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
            }
        }
        else
        {
            ButtonDrawBody(this, body);
        }
    }

    Win3DDisable(WIN3D_DEPTH_TEST);
    if (((m_ButtonOptionBits & BUTTON_NO_MESH_RENDER) != 0 || m_Glow != 0) && HasInstance(this))
    {
        m_GlowARGB = ((unsigned long)glow[3] << 24) |
                   ((unsigned long)glow[0] << 16) |
                   ((unsigned long)glow[1] << 8) |
                   (unsigned long)glow[2];
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.EngineInstance,
                                              1, glow, 1, 1.0f, 0);
    }
    Win3DDisable(WIN3D_DEPTH_TEST);

    // BUTTON_SELECTED goes back to what it was before the inactive arm could clear it.
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_SELECTED) | (savedSelected << 6));
    PostDraw();
}

// Retail: 0x0055b8a0
void CNNButtonControl::MouseEnter(Vector const* /*Ray*/)
{
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_HOVERED);
    if ((m_ButtonOptionBits & BUTTON_ENABLED) != 0)
        PlayUIRolloverSound();
}

// Retail: 0x0055b900
void CNNButtonControl::MouseLeave(Vector const* /*Ray*/)
{
    if (m_ToolTipIDs != 0)
        NNToolTipHideGlobal();
    TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
    m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
}

// Retail: 0x0055b950
bool CNNButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    if ((m_ButtonOptionBits & BUTTON_ENABLED) == 0)
        return false;
    // While some control holds the mouse, a button whose WinControl parent does
    // not hold it ignores the event.
    if (m_Parent != nullptr && Win3DAnyCaptured())
    {
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr && !parentControl->IsCaptured())
            return false;
    }

    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        // The release of a press this button captured.
        if (event->Button != WIN3D_MOUSE_LEFT || event->Action != WIN3D_MOUSE_RELEASE)
            return false;
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~(BUTTON_CAPTURED | BUTTON_LIT_WHILE_PRESSED));
        CWin3D::RemoveCapture(this);

        // The cursor ray, through the math engine.
        Vector ray;
        Win3DCursorRayFromNearPlane(&ray, g_ButtonMathEngine);

        if (!HitTest(&ray))
        {
            // Released off the button.
            TellParent(this, WIN_NOTIFY_RELEASE);
            m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
            return true;
        }

        // The click sound -- the UI sound slot, else the sound archetype named by
        // a non-empty m_SoundName.
        if (m_UISoundSlot != -1)
        {
            PlayOrRewindUISoundSlot((unsigned)m_UISoundSlot);
        }
        else if (!m_SoundName.empty())
        {
            IDString soundID;
            soundID.ID = CreateID(m_SoundName.c_str());
            Archetype::ISound* const arch = LookupClientSoundArch(&soundID);
            PlayClientSoundArchIfIdle(arch, nullptr, nullptr);
        }

        if ((m_ButtonBits & BUTTON_DOUBLE_CLICK) != 0)
        {
            // A double click only tells the parent WIN_NOTIFY_DOUBLE_CLICK (its answer is
            // ignored).
            TellParent(this, WIN_NOTIFY_DOUBLE_CLICK);
            return true;
        }
        Activate();
        return true;
    }

    // A left press, single or double click.
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (event->Action != WIN3D_MOUSE_PRESS && event->Action != WIN3D_MOUSE_DOUBLE_CLICK)
        return false;
    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
        m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_DOUBLE_CLICK);
    else
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_DOUBLE_CLICK);
    TellParent(this, WIN_NOTIFY_PRESS);
    m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_CAPTURED | BUTTON_LIT_WHILE_PRESSED);
    if (m_Parent != nullptr)
    {
        NNUIPulseReset();
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    CWin3D::PushCapture(this);
    return true;
}

// Retail: 0x0055bde0
void CNNButtonControl::ShowToolTip()
{
    // Key -1 and no alt id first, then both ids from m_ToolTipIDs, m_CommandID as the aux
    // value, the instance's position or Placement.translation + Offset, the half extents and
    // the live byte; then NNToolTipFeedHover. The record's constructor and destructor set up
    // and free the caption.
    ToolTipHoverInfo info;
    info.IDsAlt = 0;
    info.IDs = -1;
    info.Live = 0;
    info.IDs = m_ToolTipIDs;
    info.IDsAlt = m_ToolTipIDs;
    info.AuxField = m_CommandID;
    if (HasInstance(this))
    {
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
    }
    else
    {
        info.WorldPos[0] = Placement.translation.x + Offset.x;
        info.WorldPos[1] = Offset.y + Placement.translation.y;
        info.WorldPos[2] = Offset.z + Placement.translation.z;
    }
    info.HalfExtents[0] = HalfExtents.x;
    info.HalfExtents[1] = HalfExtents.y;
    info.HalfExtents[2] = HalfExtents.z;
    info.Live = 1;
    NNToolTipFeedHover(&info);
}

// Retail: 0x0055bc30
intptr_t CNNButtonControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // Every own case answers 0; the rest go to CWinControl's.
    switch (msg)
    {
    case WIN_PROP_LIT:
        m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_SELECTED) | (a != 0 ? BUTTON_SELECTED : 0));
        return 0;
    case WIN_NOTIFY_HIGHLIGHT:
        m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_FOCUSED);
        return 0;
    case WIN_NOTIFY_UNHIGHLIGHT:
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_FOCUSED);
        return 0;
    case BUTTON_PROP_GET_COMMAND:
        *reinterpret_cast<int*>(a) = m_CommandID;
        return 0;
    case BUTTON_PROP_NO_MESH_RENDER:
        m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) | (a != 0 ? BUTTON_NO_MESH_RENDER : 0));
        return 0;
    case WIN_PROP_COLOUR:
        memcpy(m_Colour, reinterpret_cast<void const*>(a), sizeof(m_Colour));
        m_UseColour = (b == 1) ? 1 : 0;
        return 0;
    case WIN_PROP_DRAW_INACTIVE:
        m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_DRAW_WHILE_INACTIVE) | (a != 0 ? BUTTON_DRAW_WHILE_INACTIVE : 0));
        return 0;
    case BUTTON_PROP_GLOW:
        m_Glow = (a != 0) ? 1 : 0;
        return 0;
    case BUTTON_PROP_SPIN:
        m_Spin = (a == 1) ? 1 : 0;
        return 0;
    case WIN_PROP_BLINK:
        m_Blink = (a != 0) ? 1 : 0;
        return 0;
    default:
        return CWinControl::SetProperty(msg, a, b);
    }
}

// Retail: 0x0055a660
void CNNButtonControl::Activate()
{
    if (m_CommandID != 0)
    {
        HUDPostCommand((unsigned)m_CommandID, 0);
        return;
    }
    TellParent(this, WIN_NOTIFY_CLICK);
}

// Retail: 0x0055ac30
void CNNButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                           char const* newSoundName, char const* keyCommandName,
                           Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, unsigned char noMeshRender,
                           unsigned char actionButton, unsigned char noColorChange,
                           unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
                           int newCommandID)
{
    if (newMeshPath != nullptr)
    {
        strcpy(m_MeshPath, newMeshPath);
        MontageTile = FindMontageTileForPath(m_MeshPath);
        // Without a tile, or with a tile of scale 0 (x87: a non-zero or unordered scale skips),
        // the mesh itself is loaded.
        if (MontageTile == nullptr || MontageTile->Scale == 0.0f)
            SetMesh(newMeshPath, 0);
    }
    if (newMesh2 != nullptr)
        m_Mesh2.assign(newMesh2);
    if (newSoundName != nullptr && newSoundName[0] != '\0')
    {
        m_SoundName.assign(newSoundName);
        m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str());
    }
    if (keyCommandName != nullptr && keyCommandName[0] != '\0')
    {
        ButtonKeyCommandLookup(keyCommandName, &m_CommandID, &m_ToolTipIDs);
        if (m_CommandID != 0 || m_ToolTipIDs != 0)
            RefreshAttachment();
    }

    Offset = *newOffset;
    if (HasInstance(this))
    {
        Vector placed;
        placed.x = Offset.x + Placement.translation.x;
        placed.y = Offset.y + Placement.translation.y;
        placed.z = Offset.z + Placement.translation.z;
        DALib::g_Engine->SetInstancePosition(m_MeshHolder.EngineInstance, &placed);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
    }

    if (hardpoint != nullptr)
    {
        // The name is kept, the attach transform reset and filled from the
        // parent's hardpoint of that name (its answer is not used).
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(m_AttachXform.rotation);
        m_AttachXform.translation = {0.0f, 0.0f, 0.0f};
        if (m_Parent != nullptr)
        {
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
        }
    }

    HalfExtents = *newHalfExtents;
    m_ButtonOptionBits = (unsigned char)((m_ButtonOptionBits & ~BUTTON_NO_MESH_RENDER) | (noMeshRender & BUTTON_NO_MESH_RENDER));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_ACTION) | ((actionButton << 3) & BUTTON_ACTION));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_NO_COLOR_CHANGE) | ((noColorChange << 5) & BUTTON_NO_COLOR_CHANGE));
    m_NoZEnable = newNoZEnable;
    m_ToolTipIDs = newToolTipIDs;
    m_ToolTip2IDs = newToolTip2IDs;
    m_CommandID = newCommandID;
}

// ---------------------------------------------------------------------------------------
// CNNToggleButtonControl
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Pi rounded to float, held as a double: the Draw glow pass turns the instance half a turn
    // about y.
    double const TOGGLE_GLOW_ANGLE = 3.1415927410125732;

    bool HasToggleInstance(CNNToggleButtonControl const* control)
    {
        return control->GetToggleMesh().EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    // The parent notification with a b argument (Activate's WIN_NOTIFY_TOGGLED carries the
    // state).
    void TellParentWithValue(CWinControl* self, int msg, uintptr_t value)
    {
        CWin3D* const parent = self->GetParent();
        if (parent == nullptr)
            return;
        CWinControl* const parentControl = parent->AsWinControl();
        if (parentControl == nullptr)
            return;
        parentControl->SetProperty(msg, reinterpret_cast<uintptr_t>(self->AsWinControl()), value);
    }

    // The hover record CNNToggleButtonControl::Update feeds: the ids twice, no aux value
    // (unlike CNNButtonControl::ShowToolTip it leaves AuxField at 0), the main instance's
    // position (no instance test), the half extents and the live byte; then
    // NNToolTipFeedHover.
    void FeedToggleToolTip(CNNToggleButtonControl* control, int ids)
    {
        // The record's constructor sets up the empty caption.
        ToolTipHoverInfo info;
        info.IDsAlt = 0;
        info.IDs = -1;
        info.AuxField = 0;
        info.Live = 0;
        info.IDs = ids;
        info.IDsAlt = ids;
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().EngineInstance);
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
        info.HalfExtents[0] = control->HalfExtents.x;
        info.HalfExtents[1] = control->HalfExtents.y;
        info.HalfExtents[2] = control->HalfExtents.z;
        info.Live = 1;
        NNToolTipFeedHover(&info);
    }
} // namespace

CNNToggleButtonControl::CNNToggleButtonControl()
    : m_ToggleState(0)
    , m_UISoundSlotState0(0)
    , m_UISoundSlotState1(0)
{
    // m_ToggleMesh with CClientMeshHolder's defaults and two empty strings. The original does
    // not write m_ToggleState and the two UI sound slots here (Create / Init set them); here
    // they start at 0.
}

// Retail: 0x0055d710
CNNToggleButtonControl::~CNNToggleButtonControl()
{
    // m_SoundState1, then m_SoundState0, then m_ToggleMesh, then CNNButtonControl's
    // destructor: all by the member / base destructors in that order.
}

void CNNToggleButtonControl::PlaceToggleMesh()
{
    if (HasToggleInstance(this))
    {
        Vector placed;
        placed.x = Offset.x + Placement.translation.x;
        placed.y = Offset.y + Placement.translation.y;
        placed.z = Offset.z + Placement.translation.z;
        DALib::g_Engine->SetInstancePosition(m_ToggleMesh.EngineInstance, &placed);
        DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, nullptr);
        if (HasInstance(this))
        {
            Transform xform;
            xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
            DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.EngineInstance, &xform.rotation);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, nullptr);
        }
    }
    RefreshAttachment();
}

// Retail: 0x0055bfd0
bool CNNToggleButtonControl::Create(CWin3D* newParent, void* data)
{
    // Montage mode first, then CNNButtonControl's INI parser.
    m_MontageMode = 1;
    bool const result = CNNButtonControl::Create(newParent, data);

    // A non-empty "mesh2" goes into m_ToggleMesh, whose instance takes the main holder's user
    // floats as user data.
    if (m_Mesh2.c_str()[0] != '\0')
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false);
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.EngineInstance, m_MeshHolder.GetMutableUserFloats());
        PlaceToggleMesh();
    }

    // State 0, both state sounds from "button_sound", and their UI slots.
    m_ToggleState = 0;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
    return result;
}

// Retail: 0x0055c1c0
void CNNToggleButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                                 char const* newSoundName, char const* keyCommandName,
                                 Vector const* newOffset, char const* hardpoint,
                                 Vector const* newHalfExtents, unsigned char noMeshRender,
                                 unsigned char actionButton, unsigned char noColorChange,
                                 unsigned char newNoZEnable, int newToolTipIDs,
                                 int newToolTip2IDs)
{
    m_MontageMode = 1;
    CNNButtonControl::Init(newMeshPath, newMesh2, newSoundName, keyCommandName, newOffset,
                          hardpoint, newHalfExtents, noMeshRender, actionButton,
                          noColorChange, newNoZEnable, newToolTipIDs, newToolTip2IDs,
                          0);

    // A non-null newMesh2 (only null is tested here) into m_ToggleMesh.
    if (newMesh2 != nullptr)
    {
        m_ToggleMesh.LoadFromPath(newMesh2, 0, false);
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.EngineInstance, m_MeshHolder.GetMutableUserFloats());
        PlaceToggleMesh();
    }

    // As Create's tail.
    m_ToggleState = 0;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
}

// Retail: 0x0055c510
void CNNToggleButtonControl::SetPosition(Vector const* newPosition)
{
    // CNNButtonControl's, then with both instances bound the main instance's whole transform
    // onto m_ToggleMesh's.
    CNNButtonControl::SetPosition(newPosition);
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform;
    xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
    DALib::g_Engine->SetInstanceMatrix(m_ToggleMesh.EngineInstance, &xform);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, nullptr);
}

// Retail: 0x0055c5a0
void CNNToggleButtonControl::SetOrientation(Matrix const* newOrientation)
{
    // The new orientation times the attach orientation into Placement.rotation, onto the main
    // instance, then the main instance's orientation onto m_ToggleMesh's.
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    CockpitMulMatrix(&result, newOrientation, &attach);
    Placement.rotation = result;
    if (HasInstance(this))
    {
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &Placement.rotation);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
    }
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform;
    xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.EngineInstance);
    DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.EngineInstance, &xform.rotation);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, nullptr);
}

// Retail: 0x0055c690
void CNNToggleButtonControl::Update()
{
    // m_ToggleMesh is loaded late when it is still unbound and "mesh2" is set, without the
    // user data Create / Init give it.
    if (!m_ToggleMesh.HasInstance() && m_Mesh2.c_str()[0] != '\0')
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false);
        PlaceToggleMesh();
    }

    CWin3D::Update();

    // Under the cached mouse ray the tooltip of the current state: m_ToolTip2IDs in state 1,
    // else m_ToolTipIDs, each only when non-zero.
    Vector mouseRay;
    Win3DGetMouseRay(&mouseRay);
    if (HitTest(&mouseRay))
    {
        if (m_ToggleState == 1)
        {
            if (m_ToolTip2IDs != 0)
                FeedToggleToolTip(this, m_ToolTip2IDs);
        }
        else if (m_ToolTipIDs != 0)
        {
            FeedToggleToolTip(this, m_ToolTipIDs);
        }
    }

    // While the button holds the capture: the cursor ray from the space camera, then HitTest.
    // Unlike CNNButtonControl::Update no m_ButtonBits bit is written: on the button it tests
    // BUTTON_HOVERED (not BUTTON_LIT_WHILE_PRESSED), off it tests BUTTON_LIT_WHILE_PRESSED.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        Win3DCursorRayFromNearPlane(&ray, g_ButtonMathEngine);

        bool const hit = HitTest(&ray);
        unsigned char const bits = m_ButtonBits; // read after the call
        if (hit)
        {
            if ((bits & BUTTON_HOVERED) == 0)
            {
                TellParent(this, WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset();
                    TellParent(this, WIN_NOTIFY_HIGHLIGHT);
                }
            }
        }
        else if ((bits & BUTTON_LIT_WHILE_PRESSED) != 0)
        {
            TellParent(this, WIN_NOTIFY_CAPTURED_LEAVE);
            TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
        }
    }

    // The blink, as CNNButtonControl's.
    if (m_Blink == 0)
        return;
    double timer = GetClientFrameTimeCapped() + (double)m_BlinkTimer;
    m_BlinkTimer = (float)timer;
    if (!(timer > ONE))
        return;
    unsigned char phase = m_BlinkPhase;
    do
    {
        timer = timer - ONE;
        phase = (phase == 0) ? 1 : 0;
    } while (timer > ONE);
    m_BlinkTimer = (float)timer;
    m_BlinkPhase = phase;
}

// Retail: 0x0055c3b0
void CNNToggleButtonControl::Draw()
{
    // In state 1 CNNButtonControl's Draw runs with m_ToggleMesh's instance standing in for the
    // main one (restored after); the instance drawn is kept for the glow pass below.
    InstanceIndex instance = 0;
    if (m_ToggleState == 1)
    {
        instance = m_ToggleMesh.EngineInstance;
        const InstanceIndex saved = m_MeshHolder.EngineInstance;
        m_MeshHolder.EngineInstance = instance;
        CNNButtonControl::Draw();
        m_MeshHolder.EngineInstance = saved;
    }
    else
    {
        instance = m_MeshHolder.EngineInstance;
        CNNButtonControl::Draw();
    }

    Win3DDisable(WIN3D_DEPTH_TEST);
    // After a glow pass (m_GlowARGB non-zero) the glow again, half a turn about y: the
    // orientation {C,0,S, 0,1,0, -S,0,C} of TOGGLE_GLOW_ANGLE replaces the instance's (updated),
    // the tinted submit in the glow colour, and the saved orientation goes back without an
    // update.
    if (m_GlowARGB != 0 && instance != INVALID_INSTANCE_INDEX)
    {
        Matrix saved;
        saved = *DALib::g_Engine->GetInstanceOrientation(instance);
        float const c = (float)cos(TOGGLE_GLOW_ANGLE);
        float const s = (float)sin(TOGGLE_GLOW_ANGLE);
        Matrix turned;
        turned.e[0][0] = c;
        turned.e[0][1] = 0.0f;
        turned.e[0][2] = s;
        turned.e[1][0] = 0.0f;
        turned.e[1][1] = 1.0f;
        turned.e[1][2] = 0.0f;
        turned.e[2][0] = -s;
        turned.e[2][1] = 0.0f;
        turned.e[2][2] = c;
        DALib::g_Engine->SetInstanceOrientation(instance, &turned);
        DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
        unsigned char glow[4];
        glow[0] = (unsigned char)(m_GlowARGB >> 16);
        glow[1] = (unsigned char)(m_GlowARGB >> 8);
        glow[2] = (unsigned char)m_GlowARGB;
        glow[3] = (unsigned char)(m_GlowARGB >> 24);
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), instance, 1, glow, 1, 1.0f,
                                               0);
        DALib::g_Engine->SetInstanceOrientation(instance, &saved);
    }
    Win3DDisable(WIN3D_DEPTH_TEST);
}

// Retail: 0x0055cd20
bool CNNToggleButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    // The button sound and its UI slot of the current state, then CNNButtonControl's handler.
    if (m_ToggleState == 0)
    {
        m_SoundName = m_SoundState0;
        m_UISoundSlot = m_UISoundSlotState0;
    }
    else
    {
        m_SoundName = m_SoundState1;
        m_UISoundSlot = m_UISoundSlotState1;
    }
    return CNNButtonControl::MouseEvent(event);
}

// Retail: 0x0055cf90
intptr_t CNNToggleButtonControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        // The offset from a; with a main instance bound m_ToggleMesh's instance moves to
        // Placement.translation (+ Offset under WIN_POSITION_ADD_OFFSET). Then
        // CNNButtonControl's WIN_PROP_OFFSET as well.
        float const* const newOffset = reinterpret_cast<float const*>(a);
        Offset = {newOffset[0], newOffset[1], newOffset[2]};
        if (HasInstance(this))
        {
            Vector placed;
            if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
            {
                placed.x = Offset.x + Placement.translation.x;
                placed.y = Offset.y + Placement.translation.y;
                placed.z = Offset.z + Placement.translation.z;
            }
            else
            {
                placed = Placement.translation;
            }
            DALib::g_Engine->SetInstancePosition(m_ToggleMesh.EngineInstance, &placed);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.EngineInstance, 0, nullptr);
        }
        return CNNButtonControl::SetProperty(msg, a, b);
    }
    case BUTTON_TOGGLE_PROP_GET_STATE:
        *reinterpret_cast<int*>(a) = m_ToggleState;
        return 0;
    case BUTTON_TOGGLE_PROP_SET_STATE:
        // A zero a selects state 1.
        m_ToggleState = (a == 0) ? 1 : 0;
        return 0;
    case BUTTON_TOGGLE_PROP_SOUNDS:
        // The two state sounds, each only when its pointer is non-null.
        if (a != 0)
        {
            m_SoundState0.assign(reinterpret_cast<char const*>(a));
            m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
        }
        if (b != 0)
        {
            m_SoundState1.assign(reinterpret_cast<char const*>(b));
            m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
        }
        return 0;
    default:
        return CNNButtonControl::SetProperty(msg, a, b);
    }
}

// Retail: 0x0055cc90
void CNNToggleButtonControl::Activate()
{
    // CNNButtonControl's Activate (the command, else the parent's WIN_NOTIFY_CLICK), then the
    // state flips and the parent hears WIN_NOTIFY_TOGGLED with the new state as b.
    CNNButtonControl::Activate();
    m_ToggleState = (m_ToggleState == 0) ? 1 : 0;
    TellParentWithValue(this, WIN_NOTIFY_TOGGLED, (uintptr_t)m_ToggleState);
}

