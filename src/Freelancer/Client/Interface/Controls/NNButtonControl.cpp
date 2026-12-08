// The button controls: construction, Init and Create from ini properties, state handling,
// drawing and mouse and key input. Declared in NNButtonControl.h.
//
// Retail: freelancer.exe, class ButtonControl.

#include "NNButtonControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"   // port-only (widescreen)

#include "Core/GameOptions.h"         // GetGameOption (FUN_005792b0)
#include "Core/FrameTimer.h"           // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Common/Mouse.h"        // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Common/Audio/ClientSoundArch.h"      // LookupClientSoundArch / PlayClientSoundArchIfIdle
#include "Interface/UISounds.h"         // FindUISoundSlot / PlayOrRewindUISoundSlot / PlayUIRolloverSound
#include "ButtonMontage.h"      // ButtonMontage tiles, NNMontageDrawTileAt (FUN_00559900)
#include "NNToolTipControl.h"           // NNToolTipHideGlobal (FUN_004be390)
#include "UIPulse.h"          // NNUIPulseReset / NNUIPulseBlendARGB / palette
#include "Space/Cameras/SpaceCamera.h"         // CSpaceCamera (DAT_0067dbf8)
#include "Space/Cameras/ThirdPersonCamera.h"   // CockpitMulMatrix (FUN_0051a140)
#include "ToolTipHoverInfo.h"        // ToolTipHoverInfo / NNToolTipFeedHover (FUN_004be370)
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"  // CClientMeshHolder::CClientMeshHolder::SubmitWin3DEngineInstance / ..TintedEngineInstanceWrapped
#include "Common/Graphics/OpenGL.h"      // Win3DDisable (FUN_00421ed0)
#include "Interface/WinFactory.h"

#include "Common/Csys.h"          // RotateMatrix, Acquire3DMathEngine (FUN_005b73e0)
#include "Common/FLIDMaker.h"            // CreateID
#include "Common/INIReader.h"           // INI_Reader
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <math.h>
#include <string.h>

// Retail DAT_00679aac -- WINFACTORY<ButtonControl> (static init LAB_005597a0: FUN_0055d240
// "ButtonControl" + atexit LAB_005597c0 -> FUN_00579380); Create FUN_0055d2b0.
CWinfactory<CNNButtonControl> g_ButtonControlFactory("ButtonControl");

// Retail DAT_00679a80 -- WINFACTORY<ToggleButtonControl> (static init LAB_005597d0:
// FUN_0055d350 "ToggleButtonControl" + atexit LAB_005597f0 -> FUN_00579380); Create
// FUN_0055d3c0.
CWinfactory<CNNToggleButtonControl> g_ToggleButtonControlFactory("ToggleButtonControl");

// Retail DAT_00679a54 -- WINFACTORY<RichTextButtonControl> (static init LAB_00559800:
// FUN_0055d4e0 "RichTextButtonControl" + atexit LAB_00559820 -> FUN_00579380); Create
// FUN_0055d550.
CWinfactory<CNNRichTextButtonControl> g_RichTextButtonControlFactory("RichTextButtonControl");

// Helpers local to this file.
namespace
{
    // DAT_00679aec -- the 3DMathEngine this class acquires on first use (FUN_005b73e0), shared
    // by SetOrientation and MouseEvent.
    CI3DMathEngine* g_ButtonMathEngine = nullptr;

    CI3DMathEngine* ButtonMathEngine()
    {
        if (g_ButtonMathEngine == nullptr)
            g_ButtonMathEngine = Acquire3DMathEngine();
        return g_ButtonMathEngine;
    }

    // DAT_005c75dc
    float const ONE = 1.0f;
    // DAT_005c7f68 -- 1/255 (0x3b808081)
    float const INV255 = 1.0f / 255.0f;
    // 0x3cb43958 -- FUN_00559aa0's icon size without a tile scale
    float const DEFAULT_ICON_SIZE = 0.022f;
    // DAT_005e1514 -- 0x3fb504f3, sqrt(2)
    float const SQRT2 = 1.41421354f;

    bool HasInstance(CWinControl const* control)
    {
        // The `CMP [ESI+0x84],-1` every slot below inlines.
        return control->GetMeshHolder().GetEngineInstance() !=
               INVALID_INSTANCE_INDEX;
    }

    // The parent notification the handlers spell out: the parent as a WinControl (slot 2),
    // and if it is one, its slot 42 with (Msg, this as a WinControl, 0).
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

    // The tile search Init and Create inline:
    // load ButtonMontage on first use (FUN_00559db0), then the first tile whose name stricmp-
    // equals Path, else null.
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

    // The mouse ray LAB_0055b660 builds inline from the software cursor through the Win3D
    // camera: near-plane point, FUN_00423b90 with a copy of the camera
    // orientation, normalised by 1 / sqrt.
    void CursorRayForUpdate(Vector* ray)
    {
        CSpaceCamera* const cam = Win3DGetCamera(); // DAT_0067dbf8
        int cursorX = 0;
        int cursorY = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
        Vector local;
        local.x = (float)(((double)cursorX - cam->GetScreenCenterX()) /
                                     cam->GetXScale() * cam->GetStoredZNear());
        local.y = (float)(((double)cursorY - cam->GetScreenCenterY()) /
                                     cam->GetYScale() * cam->GetStoredZNear());
        local.z = -cam->GetStoredZNear();
        Matrix camOrientation;
        camOrientation = cam->GetWorld(); // DAT_0067dbfc
        Vector world;
        Win3DTransformByMatrix(world, camOrientation, local); // FUN_00423b90
        double const inv =
            ONE / sqrt((double)world.x * world.x +
                        (double)world.y * world.y +
                        (double)world.z * world.z);
        ray->x = (float)(world.x * inv);
        ray->y = (float)(world.y * inv);
        ray->z = (float)(world.z * inv);
    }

    // The mouse ray FUN_0055b950 and LAB_0055c690 build inline: the near-plane
    // point (FUN_004bdd40), the 3DMathEngine's TransformMatrix (DAT_00679aec +0x2c) with a copy
    // of the camera orientation (DAT_0067dbfc), normalised by 1 / sqrt.
    void CursorRayThroughMathEngine(Vector* ray)
    {
        CSpaceCamera* const cam = Win3DGetCamera(); // DAT_0067dbf8
        int cursorX = 0;
        int cursorY = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, nullptr); // DAT_00616840 / DAT_00616844
        Vector local;
        cam->ScreenToNearPlane(local, (float)cursorX,
                               (float)cursorY);
        Matrix camOrientation;
        camOrientation = cam->GetWorld();
        Vector world;
        ButtonMathEngine()->TransformMatrix(world, camOrientation, local);
        double const inv =
            ONE / sqrt((double)world.x * world.x +
                        (double)world.y * world.y +
                        (double)world.z * world.z);
        ray->x = (float)(world.x * inv);
        ray->y = (float)(world.y * inv);
        ray->z = (float)(world.z * inv);
    }

    // The holder tint FUN_00559aa0 and Draw write before FUN_0059efa0: bytes 0..2 into +0x14 / +0x18 / +0x1c, byte 3 into +0x24,
    // each times 1/255.
    void SetHolderTint(CClientMeshHolder* holder, unsigned char const* rgba)
    {
        holder->SetUserFloat(0, (float)((double)rgba[0] * INV255));
        holder->SetUserFloat(1, (float)((double)rgba[1] * INV255));
        holder->SetUserFloat(2, (float)((double)rgba[2] * INV255));
        holder->SetUserFloat(4, (float)((double)rgba[3] * INV255));
    }

    // FUN_00559aa0 (cdecl Button, Rgba; Draw pushes +0x335 as a third argument that the
    // function never reads) -- the button body: the ButtonMontage icon at the instance's
    // position (or +0x60 + +0xa8) through FUN_00559900, sized by the tile's scale, else by the
    // instance's extent (Engine vt+0x88), else 0.022, times sqrt(2); when no icon was drawn
    // and an instance is bound, the instance tinted by Rgba through FUN_0059efa0.
    void ButtonDrawBody(CNNButtonControl* button, unsigned char const* rgba)
    {
        float size = DEFAULT_ICON_SIZE;
        ButtonMontageTile* const tile = button->GetMontageTile();
        if (tile != nullptr)
        {
            size = tile->Scale;
            if (size == 0.0f)
            {
                // GetInstanceExtent(+0x84, 1, &Size, &Centre) -- no instance test.
                Vector centre;
                DALib::g_Engine->GetInstanceExtent(button->GetMeshHolder().GetEngineInstance(), 1, &size,
                                                 &centre);
            }
        }
        size = size * SQRT2;

        Vector where;
        if (HasInstance(button))
        {
            const Vector* const placed = button->GetMeshHolder().GetPosition(); // FUN_00420fb0
            where = *placed;
        }
        else
        {
            where.x = button->GetOffset().x + button->GetPosition().x;
            where.y = button->GetPosition().y + button->GetOffset().y;
            where.z = button->GetPosition().z + button->GetOffset().z;
        }

        if (NNMontageDrawTileAt(tile, &where.x, rgba, size, MONTAGE_MIRROR_NONE, 0.0f)) // FUN_00559900
            return;
        if (!HasInstance(button))
            return;
        SetHolderTint(&button->GetMeshHolder(), rgba);
        button->GetMeshHolder().SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0); // FUN_0059efa0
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

void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs)
{
    // FUN_0055a490.
    *outCommandID = 0;
    *outToolTipIDs = 0;
    if (_stricmp(keyName, "tractor") == 0)
    {
        *outCommandID = 0x8b;
        *outToolTipIDs = 0xbc2;
        return;
    }
    if (_stricmp(keyName, "next") == 0) // DAT_005e15d4
    {
        *outCommandID = 0x1d;
        *outToolTipIDs = 0xbb9;
        return;
    }
    if (_stricmp(keyName, "prev") == 0) // DAT_005e15cc
    {
        *outCommandID = 0x1e;
        *outToolTipIDs = 0xbba;
        return;
    }
    if (_stricmp(keyName, "next_subtarget") == 0)
    {
        *outCommandID = 0x21;
        *outToolTipIDs = 0x41f;
        return;
    }
    if (_stricmp(keyName, "prev_subtarget") == 0)
    {
        *outCommandID = 0x22;
        *outToolTipIDs = 0x420;
    }
}

CNNButtonControl::CNNButtonControl()
    : m_ToolTip2IDs(0)
    , m_ButtonBits(0)
    , m_ButtonBits2(0)
    , m_Spin(0)
    , m_Blink(0)
    , m_BlinkPhase(0)
    , m_MontageMode(0)
    , m_UseColour(0)
    , m_Glow(0)
    , m_MontageTile(nullptr)
    , m_SpinAngle(0.0f)
    , m_SpinSpeed(180.0f) // 0x43340000
    , m_BlinkTimer(0.0f)
    , m_GlowARGB(0)
    , m_CommandID(0)
    , m_UISoundSlot(0)
{
    // FUN_0055a560 after FUN_0059f860. Two empty strings, the colour +0x370 = 0, then
    // +0x330 &= 0x80 and +0x331 = (+0x331 & 0xee) | 0xe; the bits the masks keep are whatever
    // the allocation held in retail and 0 here. +0x338 and +0x348 are not written by the ctor
    // (Init / Create and Draw write them); the port starts them at null / 0.
    m_Colour[0] = 0;
    m_Colour[1] = 0;
    m_Colour[2] = 0;
    m_Colour[3] = 0;
    m_ButtonBits = (unsigned char)(m_ButtonBits & BUTTON_DOUBLE_CLICK);
    m_ButtonBits2 = (unsigned char)((m_ButtonBits2 & ~(BUTTON_NO_MESH_RENDER | BUTTON_DRAW_WHILE_INACTIVE)) |
        BUTTON_ENABLED | BUTTON_LIGHT_WHILE_PRESSED | BUTTON_PULSE_WHEN_HOVERED);
}

CNNButtonControl::~CNNButtonControl()
{
    // FUN_0055d610: a button still holding the capture leaves the capture stack
    // (FUN_0059d960); then the two strings (+0x360 first) and WinControl's FUN_0059fa50.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
        CWin3D::RemoveCapture(this);
}

void CNNButtonControl::SetPosition(Vector const* newPosition)
{
    // FUN_0055b4a0 (RET 4).
    m_RequestedPosition = *newPosition;
    m_Attached = 1;

    Vector placed;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        Vector attach;
        GetAttachPosition(&attach); // slot 41
        placed.x = newPosition->x + attach.x;
        placed.y = attach.y + newPosition->y;
        placed.z = attach.z + newPosition->z;
    }
    else
    {
        placed = *newPosition;
    }
    CWinControl::SetPosition(&placed); // FUN_005a0880

    // The instance is placed again, at +0x60 (+ +0xa8 under m_PositionFlags bit 0).
    if (!HasInstance(this))
        return;
    Vector instance;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        instance.x = m_Offset.x + m_Placement.translation.x;
        instance.y = m_Offset.y + m_Placement.translation.y;
        instance.z = m_Offset.z + m_Placement.translation.z;
    }
    else
    {
        instance = m_Placement.translation;
    }
    DALib::g_Engine->SetInstancePosition(m_MeshHolder.GetEngineInstance(), &instance);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
}

void CNNButtonControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_0055b5c0 (RET 4): the new orientation times the attach orientation (slot 40) through
    // the 3DMathEngine's MulMatrix (+0x20) into Win3D's +0x3c, then onto the instance. Unlike
    // WinControl's FUN_005a0950 it does not recurse into children.
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    ButtonMathEngine()->MulMatrix(result, *newOrientation,
                                  attach);
    m_Placement.rotation = result;
    if (!HasInstance(this))
        return;
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.GetEngineInstance(), &m_Placement.rotation);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
}

bool CNNButtonControl::Create(CWin3D* newParent, void* data)
{
    // FUN_0055a6b0 (RET 8).
    CWin3D::Reparent(this, newParent); // FUN_0059dd00
    Win3DRegister(this);            // FUN_0059dbf0
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr)
    {
        while (ini->ReadValue())
        {
            if (ini->IsValue("mesh"))
            {
                SetMesh(ini->GetValueString(), 0); // slot 38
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
                m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str()); // FUN_00564610
                continue;
            }
            if (ini->IsValue("event"))
            {
                // A null value still reaches the lookup; only an empty one is
                // skipped.
                char const* const value = ini->GetValueString();
                if (value != nullptr && value[0] == '\0')
                    continue;
                ButtonKeyCommandLookup(value, &m_CommandID, &m_ToolTipIDs); // FUN_0055a490
                if (m_CommandID != 0 || m_ToolTipIDs != 0)
                    RefreshAttachment(); // slot 35
                continue;
            }
            if (ini->IsValue("offset"))
            {
                float const y = ini->GetValueFloat(1);
                float const x = ini->GetValueFloat(0);
                float const z = ini->GetValueFloat(2);
                m_Offset = {x, y, z};
                if (!HasInstance(this))
                    continue;

                // FUN_00422b80 builds {+0x60 + offset} and the instance moves.
                Vector placed;
                placed.z = m_Offset.z + m_Placement.translation.z;
                placed.y = m_Offset.y + m_Placement.translation.y;
                placed.x = m_Placement.translation.x + m_Offset.x;
                DALib::g_Engine->SetInstancePosition(m_MeshHolder.GetEngineInstance(), &placed);
                DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
                continue;
            }
            if (ini->IsValue("hardpoint"))
            {
                // The attach transform is reset, then filled from the NEW parent's
                // hardpoint of that name. The name itself is not kept (+0x1d0 is untouched).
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
                m_HalfExtents = {x, y, z};
                continue;
            }
            if (ini->IsValue("no_mesh_render"))
            {
                unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? BUTTON_NO_MESH_RENDER : 0;
                m_ButtonBits2 = (unsigned char)((m_ButtonBits2 & ~BUTTON_NO_MESH_RENDER) | bit);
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
                m_ToolTipIDs = (int)ini->GetValueFloat(0); // ftol
                continue;
            }
            if (ini->IsValue("tooltip2"))
                m_ToolTip2IDs = (int)ini->GetValueFloat(0); // ftol
        }

        // The ButtonMontage tile of the (possibly just loaded) mesh path.
        m_MontageTile = FindMontageTileForPath(m_MeshPath);
    }

    // The parent is re-placed at its own position (slot 5), which positions this
    // control with it.
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->GetPosition());
    return true;
}

void CNNButtonControl::Update()
{
    // LAB_0055b660: Win3D's child walk (FUN_005a17b0) first.
    CWin3D::Update();

    // While the button holds the capture, follow the cursor and light / unlight
    // bit 2 as it moves on and off.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        CursorRayForUpdate(&ray);
        if (HitTest(&ray)) // slot 4
        {
            if ((m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) == 0)
            {
                m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_LIT_WHILE_PRESSED);
                TellParent(this, WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset(); // FUN_0059d580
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

    // The blink. The timer gains the frame time; every whole second past 1.0 flips +0x334
    // (x87: "not above", unordered included, stops).
    if (m_Blink == 0)
        return;
    double timer = GetClientFrameTimeCapped() + (double)m_BlinkTimer; // FUN_0042d680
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

void CNNButtonControl::Draw()
{
    // Port-only: owners that walk their children themselves (CHUDTargetBase, NN_MainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    // FUN_0055af90.
    m_GlowARGB = 0;
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0) // FUN_005792b0(6)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0) // (9)
        return;
    if (GetGameOption(GAME_OPT_DRAW_BUTTON_CONTROLS) == 0) // (0x14)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if ((m_ButtonBits2 & BUTTON_DRAW_WHILE_INACTIVE) == 0 && !HasFlag(WIN3D_ACTIVE))
        return;
    if (m_Blink != 0 && m_BlinkPhase != 0)
        return;

    DrawChildren(); // FUN_0059e5c0
    unsigned char const savedSelected = (unsigned char)((m_ButtonBits >> 6) & 1);

    if (m_Spin != 0)
    {
        // The spin. With a positive speed the angle runs forward while bit 0 is
        // set, otherwise it winds back to 0 the short way (up through 359, down through 1).
        double const frame = GetClientFrameTimeCapped(); // FUN_0042d680
        if (m_SpinSpeed > 0.0f) // FCOMP 0 / TEST AH,0x41 / JNZ: not above skips
        {
            double const step = frame * m_SpinSpeed;
            if ((m_ButtonBits & BUTTON_HOVERED) != 0)
            {
                m_SpinAngle = (float)(step + m_SpinAngle);
            }
            else if (m_SpinAngle > 180.0f) // DAT_005da41c
            {
                double const angle = step + step + m_SpinAngle;
                m_SpinAngle = (float)angle;
                if (angle > 359.0) // DAT_005e1734
                    m_SpinAngle = 0.0f;
            }
            else
            {
                double const angle = m_SpinAngle - (step + step);
                m_SpinAngle = (float)angle;
                if (angle < ONE) // TEST AH,5 / JP: not below skips
                    m_SpinAngle = 0.0f;
            }
        }
        // Wrap into (-360, 360) -- DAT_005ca23c / DAT_005e1730.
        if (m_SpinAngle >= 360.0f)
            m_SpinAngle = m_SpinAngle - 360.0f;
        else if (m_SpinAngle <= -360.0f)
            m_SpinAngle = m_SpinAngle + 360.0f;

        // RotateMatrix({0, angle, 0}) onto the instance (Engine vt+0x94, vt+0x6c).
        // Retail tests no instance here.
        Vector angles;
        angles = {0.0f, m_SpinAngle, 0.0f};
        Matrix spun = RotateMatrix(angles);
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.GetEngineInstance(), &spun);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
    }

    // The colours. Glow starts black; both +0x330 bit-3 arms in retail produce the same pair,
    // so the test is not repeated.
    unsigned char glow[4] = {0, 0, 0, 0};
    unsigned char body[4] = {0, 0, 0, 0};
    if (!HasFlag(WIN3D_ACTIVE))
    {
        // Inactive: grey, and the selected / lit bits are dropped.
        m_ButtonBits = (unsigned char)(m_ButtonBits & ~(BUTTON_SELECTED | BUTTON_LIT_WHILE_PRESSED));
        SetRGBA(glow, 0x80, 0x80, 0x80, 0xff);
        SetRGBA(body, 0x80, 0x80, 0x80, 0xff);
    }
    else if ((m_ButtonBits & BUTTON_SELECTED) != 0 || ((m_ButtonBits2 & BUTTON_LIGHT_WHILE_PRESSED) != 0 && (m_ButtonBits & BUTTON_LIT_WHILE_PRESSED) != 0))
    {
        // Selected, or lit while pressed: yellow.
        SetRGBA(glow, 0xff, 0xff, 0x00, 0xff);
        SetRGBA(body, 0xff, 0xff, 0x00, 0xff);
    }
    else if ((m_ButtonBits & BUTTON_FOCUSED) != 0 || ((m_ButtonBits & BUTTON_HOVERED) != 0 && (m_ButtonBits2 & BUTTON_PULSE_WHEN_HOVERED) != 0))
    {
        // Focused, or hovered with the hover pulse on: two FUN_00561da0 samples.
        unsigned long pulse = 0;
        NNUIPulseBlendARGB(&pulse);
        memcpy(body, &pulse, sizeof(body));
        NNUIPulseBlendARGB(&pulse);
        memcpy(glow, &pulse, sizeof(glow));
    }
    else
    {
        // Idle: DAT_00679bb0.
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
    if ((m_ButtonBits2 & BUTTON_NO_MESH_RENDER) == 0)
    {
        if (m_Spin != 0 && (m_ButtonBits & BUTTON_HOVERED) != 0)
        {
            if (HasInstance(this))
            {
                SetHolderTint(&m_MeshHolder, body);
                m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0); // FUN_0059efa0
            }
        }
        else
        {
            ButtonDrawBody(this, body); // FUN_00559aa0(this, Body, +0x335)
        }
    }

    Win3DDisable(WIN3D_DEPTH_TEST); // FUN_00421ed0(0xb71)
    if (((m_ButtonBits2 & BUTTON_NO_MESH_RENDER) != 0 || m_Glow != 0) && HasInstance(this))
    {
        m_GlowARGB = ((unsigned long)glow[3] << 24) |
                   ((unsigned long)glow[0] << 16) |
                   ((unsigned long)glow[1] << 8) |
                   (unsigned long)glow[2];
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.GetEngineInstance(),
                                              1, glow, 1, 1.0f, 0); // FUN_00434630
    }
    Win3DDisable(WIN3D_DEPTH_TEST); // FUN_00421ed0(0xb71)

    // Bit 6 goes back to what it was before the inactive arm could clear it.
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_SELECTED) | (savedSelected << 6));
    PostDraw(); // vt+0x9c
}

void CNNButtonControl::MouseEnter(Vector const* /*Ray*/)
{
    // FUN_0055b8a0 (RET 4).
    if (m_Parent != nullptr)
    {
        NNUIPulseReset(); // FUN_0059d580
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    m_ButtonBits = (unsigned char)(m_ButtonBits | BUTTON_HOVERED);
    if ((m_ButtonBits2 & BUTTON_ENABLED) != 0)
        PlayUIRolloverSound(); // FUN_00564700
}

void CNNButtonControl::MouseLeave(Vector const* /*Ray*/)
{
    // FUN_0055b900 (RET 4).
    if (m_ToolTipIDs != 0)
        NNToolTipHideGlobal(); // FUN_004be390
    TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
    m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
}

bool CNNButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_0055b950 (RET 4).
    if ((m_ButtonBits2 & BUTTON_ENABLED) == 0)
        return false;
    // While some control holds the mouse, a button whose WinControl parent does
    // not hold it ignores the event.
    if (m_Parent != nullptr && Win3DAnyCaptured()) // FUN_0059e6a0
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
        CWin3D::RemoveCapture(this); // FUN_0059d960

        // The cursor ray (FUN_004bdd40), through the math engine.
        Vector ray;
        CursorRayThroughMathEngine(&ray);

        if (!HitTest(&ray)) // slot 4
        {
            // Released off the button.
            TellParent(this, WIN_NOTIFY_RELEASE);
            m_ButtonBits = (unsigned char)(m_ButtonBits & ~BUTTON_HOVERED);
            return true;
        }

        // The click sound -- the UI sound slot, else the sound archetype named by
        // a non-empty +0x360.
        if (m_UISoundSlot != -1)
        {
            PlayOrRewindUISoundSlot((unsigned)m_UISoundSlot); // FUN_005645c0
        }
        else if (!m_SoundName.empty())
        {
            IDString soundID;
            soundID.ID = CreateID(m_SoundName.c_str());
            Archetype::ISound* const arch = LookupClientSoundArch(&soundID); // FUN_0042ae40
            PlayClientSoundArchIfIdle(arch, nullptr, nullptr);          // FUN_004285f0
        }

        if ((m_ButtonBits & BUTTON_DOUBLE_CLICK) != 0)
        {
            // A double click only tells the parent 0x27 (its answer is ignored).
            TellParent(this, WIN_NOTIFY_DOUBLE_CLICK);
            return true;
        }
        Activate(); // slot 45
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
        NNUIPulseReset(); // FUN_0059d580
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    CWin3D::PushCapture(this); // FUN_0059d8d0
    return true;
}

void CNNButtonControl::ShowToolTip()
{
    // FUN_0055bde0: key -1 and no alt id first, the empty caption (FUN_00413df0), then both ids
    // from +0xcc, the command +0x34c as the aux dword, the instance's position (Engine vt+0xa0
    // [9..11]) or +0x60 + +0xa8, the half extents +0xb4 and the live byte; FUN_004be370; then
    // the record's teardown (~ToolTipHoverInfo). The caption +0x08 / +0x0c zeroing and
    // FUN_004144b0 on +0x10 are the record's constructor.
    ToolTipHoverInfo info;
    info.IDsAlt = 0;                  // +0x04
    info.IDs = -1;                    // +0x00
    info.Live = 0;                   // +0x60
    info.IDs = m_ToolTipIDs;            // +0x00 <- +0xcc
    info.IDsAlt = m_ToolTipIDs;         // +0x04 <- +0xcc
    info.AuxField = m_CommandID;        // +0x44 <- +0x34c
    if (HasInstance(this))
    {
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.GetEngineInstance());
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
    }
    else
    {
        info.WorldPos[0] = m_Placement.translation.x + m_Offset.x;
        info.WorldPos[1] = m_Offset.y + m_Placement.translation.y;
        info.WorldPos[2] = m_Offset.z + m_Placement.translation.z;
    }
    info.HalfExtents[0] = m_HalfExtents.x; // +0x54 <- +0xb4
    info.HalfExtents[1] = m_HalfExtents.y;
    info.HalfExtents[2] = m_HalfExtents.z;
    info.Live = 1;
    NNToolTipFeedHover(&info);
}

intptr_t CNNButtonControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_0055bc30. Every own case answers 0; the rest go to WinControl's FUN_005a13c0.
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
        m_ButtonBits2 = (unsigned char)((m_ButtonBits2 & ~BUTTON_NO_MESH_RENDER) | (a != 0 ? BUTTON_NO_MESH_RENDER : 0));
        return 0;
    case WIN_PROP_COLOUR:
        memcpy(m_Colour, reinterpret_cast<void const*>(a), sizeof(m_Colour));
        m_UseColour = (b == 1) ? 1 : 0;
        return 0;
    case WIN_PROP_DRAW_INACTIVE:
        m_ButtonBits2 = (unsigned char)((m_ButtonBits2 & ~BUTTON_DRAW_WHILE_INACTIVE) | (a != 0 ? BUTTON_DRAW_WHILE_INACTIVE : 0));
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
        return CWinControl::SetProperty(msg, a, b); // JMP FUN_005a13c0
    }
}

void CNNButtonControl::Activate()
{
    // FUN_0055a660.
    if (m_CommandID != 0)
    {
        HUDPostCommand((unsigned)m_CommandID, 0); // FUN_005763b0
        return;
    }
    TellParent(this, WIN_NOTIFY_CLICK);
}

void CNNButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                           char const* newSoundName, char const* keyCommandName,
                           Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, unsigned char noMeshRender,
                           unsigned char actionButton, unsigned char noColorChange,
                           unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
                           int newCommandID)
{
    // FUN_0055ac30 (RET 0x38).
    if (newMeshPath != nullptr)
    {
        strcpy(m_MeshPath, newMeshPath);
        m_MontageTile = FindMontageTileForPath(m_MeshPath);
        // Without a tile, or with a tile of scale 0 (x87: a non-zero or unordered scale skips),
        // the mesh itself is loaded (slot 38).
        if (m_MontageTile == nullptr || m_MontageTile->Scale == 0.0f)
            SetMesh(newMeshPath, 0);
    }
    if (newMesh2 != nullptr)
        m_Mesh2.assign(newMesh2);
    if (newSoundName != nullptr && newSoundName[0] != '\0')
    {
        m_SoundName.assign(newSoundName);
        m_UISoundSlot = FindUISoundSlot(m_SoundName.c_str()); // FUN_00564610
    }
    if (keyCommandName != nullptr && keyCommandName[0] != '\0')
    {
        ButtonKeyCommandLookup(keyCommandName, &m_CommandID, &m_ToolTipIDs); // FUN_0055a490
        if (m_CommandID != 0 || m_ToolTipIDs != 0)
            RefreshAttachment(); // slot 35
    }

    m_Offset = *newOffset;
    if (HasInstance(this))
    {
        Vector placed;
        placed.x = m_Offset.x + m_Placement.translation.x;
        placed.y = m_Offset.y + m_Placement.translation.y;
        placed.z = m_Offset.z + m_Placement.translation.z;
        DALib::g_Engine->SetInstancePosition(m_MeshHolder.GetEngineInstance(), &placed);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
    }

    if (hardpoint != nullptr)
    {
        // The name is kept, the attach transform reset and filled from the
        // parent's hardpoint of that name (slot 36; its answer is not used).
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

    m_HalfExtents = *newHalfExtents;
    m_ButtonBits2 = (unsigned char)((m_ButtonBits2 & ~BUTTON_NO_MESH_RENDER) | (noMeshRender & BUTTON_NO_MESH_RENDER));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_ACTION) | ((actionButton << 3) & BUTTON_ACTION));
    m_ButtonBits = (unsigned char)((m_ButtonBits & ~BUTTON_NO_COLOR_CHANGE) | ((noColorChange << 5) & BUTTON_NO_COLOR_CHANGE));
    m_NoZEnable = newNoZEnable;
    m_ToolTipIDs = newToolTipIDs;
    m_ToolTip2IDs = newToolTip2IDs;
    m_CommandID = newCommandID;
}

// ---------------------------------------------------------------------------------------
// ToggleButtonControl (NNButtonControl.h)
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // DAT_005e1738 -- the double 0x400921fb51000000 (pi rounded to float): the Draw glow pass
    // turns the instance half a turn about y.
    double const TOGGLE_GLOW_ANGLE = 3.1415927410125732;

    bool HasToggleInstance(CNNToggleButtonControl const* control)
    {
        // The `CMP [reg+0x37c],-1` the slots inline.
        return control->GetToggleMesh().GetEngineInstance() !=
               INVALID_INSTANCE_INDEX;
    }

    // The parent notification with a B argument (FUN_0055cc90's 0x30 carries the state).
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

    // The hover record LAB_0055c690 packs inline: the ids twice, no
    // aux dword (unlike FUN_0055bde0 it leaves +0x44 at 0), the main instance's position
    // (Engine vt+0xa0 [9..11], no instance test), the half extents +0xb4 and the live byte;
    // FUN_004be370; then the record's teardown (~ToolTipHoverInfo).
    void FeedToggleToolTip(CNNToggleButtonControl* control, int ids)
    {
        // The caption +0x08 / +0x0c and FUN_004144b0 on +0x10: the record's constructor;
        // FUN_00413df0(0, -1) on the null caption does nothing.
        ToolTipHoverInfo info;
        info.IDsAlt = 0;                 // +0x04
        info.IDs = -1;                   // +0x00
        info.AuxField = 0;               // +0x44
        info.Live = 0;                  // +0x60
        info.IDs = ids;
        info.IDsAlt = ids;
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().GetEngineInstance());
        info.WorldPos[0] = xform.translation.x;
        info.WorldPos[1] = xform.translation.y;
        info.WorldPos[2] = xform.translation.z;
        info.HalfExtents[0] = control->GetHalfExtents().x;
        info.HalfExtents[1] = control->GetHalfExtents().y;
        info.HalfExtents[2] = control->GetHalfExtents().z;
        info.Live = 1;
        NNToolTipFeedHover(&info);
    }
} // namespace

CNNToggleButtonControl::CNNToggleButtonControl()
    : m_ToggleState(0)
    , m_UISoundSlotState0(0)
    , m_UISoundSlotState1(0)
{
    // The ctor FUN_0055d3c0 inlines after FUN_0055a560: the +0x378 holder (FUN_00420d40, the
    // five floats 1.0f, +0x10 = -1 -- CClientMeshHolder's defaults) and two empty strings.
    // +0x3a0 / +0x3c4 / +0x3c8 are not written (Create / Init set them); the port starts them
    // at 0.
}

CNNToggleButtonControl::~CNNToggleButtonControl()
{
    // FUN_0055d710: +0x3b4, then +0x3a4, then the holder (FUN_0059ef20), then ButtonControl's
    // body inlined -- all by the member / base destructors in that order.
}

void CNNToggleButtonControl::PlaceToggleMesh()
{
    if (HasToggleInstance(this))
    {
        // FUN_00422b80(+0xa8 + +0x60, +0xac + +0x64, +0xb0 + +0x68).
        Vector placed;
        placed.x = m_Offset.x + m_Placement.translation.x;
        placed.y = m_Offset.y + m_Placement.translation.y;
        placed.z = m_Offset.z + m_Placement.translation.z;
        DALib::g_Engine->SetInstancePosition(m_ToggleMesh.GetEngineInstance(), &placed);
        DALib::g_Engine->UpdateInstance(m_ToggleMesh.GetEngineInstance(), 0, nullptr);
        if (HasInstance(this))
        {
            Transform xform;
            xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.GetEngineInstance());
            DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.GetEngineInstance(), &xform.rotation);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.GetEngineInstance(), 0, nullptr);
        }
    }
    RefreshAttachment(); // slot 35
}

bool CNNToggleButtonControl::Create(CWin3D* newParent, void* data)
{
    // FUN_0055bfd0 (RET 8): montage mode first, then ButtonControl's INI parser.
    m_MontageMode = 1; // +0x335
    bool const result = CNNButtonControl::Create(newParent, data); // FUN_0055a6b0

    // A non-empty "mesh2" goes into the +0x378 holder (FUN_0059ec80(path, 0, 0)),
    // whose instance takes the main holder's floats +0x94 as user data (Engine vt+0x7c).
    if (m_Mesh2.c_str()[0] != '\0')
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false);
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.GetEngineInstance(), m_MeshHolder.GetMutableUserFloats());
        PlaceToggleMesh();
    }

    // State 0, both state sounds from "button_sound", and their UI slots.
    m_ToggleState = 0;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str()); // FUN_00564610
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
    return result;
}

void CNNToggleButtonControl::Init(char const* newMeshPath, char const* newMesh2,
                                 char const* newSoundName, char const* keyCommandName,
                                 Vector const* newOffset, char const* hardpoint,
                                 Vector const* newHalfExtents, unsigned char noMeshRender,
                                 unsigned char actionButton, unsigned char noColorChange,
                                 unsigned char newNoZEnable, int newToolTipIDs,
                                 int newToolTip2IDs)
{
    // FUN_0055c1c0 (RET 0x34).
    m_MontageMode = 1; // +0x335
    CNNButtonControl::Init(newMeshPath, newMesh2, newSoundName, keyCommandName, newOffset,
                          hardpoint, newHalfExtents, noMeshRender, actionButton,
                          noColorChange, newNoZEnable, newToolTipIDs, newToolTip2IDs,
                          0); // FUN_0055ac30

    // A non-null NewMesh2 (only null is tested here) into the +0x378 holder.
    if (newMesh2 != nullptr)
    {
        m_ToggleMesh.LoadFromPath(newMesh2, 0, false); // FUN_0059ec80(path, 0, 0)
        DALib::g_Engine->SetInstanceUserData(m_ToggleMesh.GetEngineInstance(), m_MeshHolder.GetMutableUserFloats());
        PlaceToggleMesh();
    }

    // As Create's tail.
    m_ToggleState = 0;
    m_SoundState0 = m_SoundName;
    m_SoundState1 = m_SoundName;
    m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str());
    m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
}

void CNNToggleButtonControl::SetPosition(Vector const* newPosition)
{
    // LAB_0055c510 (RET 4): ButtonControl's, then with both instances bound the main
    // instance's whole transform onto the +0x378 one (Engine vt+0x9c).
    CNNButtonControl::SetPosition(newPosition); // FUN_0055b4a0
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform;
    xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.GetEngineInstance());
    DALib::g_Engine->SetInstanceMatrix(m_ToggleMesh.GetEngineInstance(), &xform);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.GetEngineInstance(), 0, nullptr);
}

void CNNToggleButtonControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_0055c5a0 (RET 4): the new orientation times the attach orientation (slot 40) through
    // FUN_0051a140 into +0x3c, onto the main instance, then the main instance's transform onto
    // the +0x378 one.
    m_Attached = 1; // +0x328
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    CockpitMulMatrix(&result, newOrientation, &attach); // FUN_0051a140
    m_Placement.rotation = result;
    if (HasInstance(this))
    {
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.GetEngineInstance(), &m_Placement.rotation);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
    }
    if (!HasToggleInstance(this))
        return;
    if (!HasInstance(this))
        return;
    Transform xform;
    xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.GetEngineInstance());
    DALib::g_Engine->SetInstanceOrientation(m_ToggleMesh.GetEngineInstance(), &xform.rotation);
    DALib::g_Engine->UpdateInstance(m_ToggleMesh.GetEngineInstance(), 0, nullptr);
}

void CNNToggleButtonControl::Update()
{
    // LAB_0055c690. The +0x378 mesh is loaded late when it is still unbound and
    // "mesh2" is set -- without the user data Create / Init give it.
    if (!m_ToggleMesh.HasInstance() && m_Mesh2.c_str()[0] != '\0') // FUN_00420d60
    {
        m_ToggleMesh.LoadFromPath(m_Mesh2.c_str(), 0, false); // FUN_0059ec80(path, 0, 0)
        PlaceToggleMesh();
    }

    CWin3D::Update(); // FUN_005a17b0

    // Under the cached mouse ray (FUN_0059da70, slot 4) the tooltip of the current
    // state: +0x32c in state 1, else +0xcc -- each only when non-zero.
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

    // While the button holds the capture -- the cursor ray (FUN_004bdd40 on
    // DAT_0067dbf8, the 3DMathEngine's TransformMatrix with a copy of the camera orientation,
    // normalised by 1 / sqrt), then slot 4. Unlike ButtonControl's LAB_0055b660 no +0x330 bit is
    // written: on the button it tests bit 0 (not bit 2), off it tests bit 2.
    if ((m_ButtonBits & BUTTON_CAPTURED) != 0)
    {
        Vector ray;
        CursorRayThroughMathEngine(&ray);

        bool const hit = HitTest(&ray); // slot 4
        unsigned char const bits = m_ButtonBits; // read after the call (0x0055cb68)
        if (hit)
        {
            if ((bits & BUTTON_HOVERED) == 0)
            {
                TellParent(this, WIN_NOTIFY_CAPTURED_ENTER);
                if (m_Parent != nullptr)
                {
                    NNUIPulseReset(); // FUN_0059d580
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

    // The blink, as ButtonControl's.
    if (m_Blink == 0)
        return;
    double timer = GetClientFrameTimeCapped() + (double)m_BlinkTimer; // FUN_0042d680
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

void CNNToggleButtonControl::Draw()
{
    // LAB_0055c3b0: in state 1 ButtonControl's Draw runs with the +0x378 instance standing in
    // for +0x84 (restored after); the instance drawn is kept for the glow pass below.
    InstanceIndex instance = 0;
    if (m_ToggleState == 1)
    {
        instance = m_ToggleMesh.GetEngineInstance();
        const InstanceIndex saved = m_MeshHolder.GetEngineInstance();
        m_MeshHolder.SetEngineInstance(instance);
        CNNButtonControl::Draw(); // FUN_0055af90
        m_MeshHolder.SetEngineInstance(saved);
    }
    else
    {
        instance = m_MeshHolder.GetEngineInstance();
        CNNButtonControl::Draw(); // FUN_0055af90
    }

    Win3DDisable(WIN3D_DEPTH_TEST); // FUN_00421ed0(0xb71)
    // After a glow pass (+0x348 non-zero) the glow again, half a turn about y --
    // the orientation {C,0,S, 0,1,0, -S,0,C} of DAT_005e1738 replaces the instance's (updated),
    // the tinted submit FUN_00434630 in the glow colour, and the saved orientation goes back
    // without an update.
    if (m_GlowARGB != 0 && instance != INVALID_INSTANCE_INDEX)
    {
        Matrix saved;
        saved = *DALib::g_Engine->GetInstanceOrientation(instance); // vt+0x98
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
                                               0); // FUN_00434630
        DALib::g_Engine->SetInstanceOrientation(instance, &saved);
    }
    Win3DDisable(WIN3D_DEPTH_TEST); // FUN_00421ed0(0xb71)
}

bool CNNToggleButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_0055cd20 (RET 4): the button sound and its UI slot of the current state, then
    // ButtonControl's handler.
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
    return CNNButtonControl::MouseEvent(event); // FUN_0055b950
}

intptr_t CNNToggleButtonControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0055cf90.
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        // The offset from A; with a MAIN instance bound the +0x378 instance moves to
        // +0x60 (+ +0xa8 under +0x2f4 bit 0). Then ButtonControl's 6 as well.
        float const* const newOffset = reinterpret_cast<float const*>(a);
        m_Offset = {newOffset[0], newOffset[1], newOffset[2]};
        if (HasInstance(this))
        {
            Vector placed;
            if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
            {
                placed.x = m_Offset.x + m_Placement.translation.x;
                placed.y = m_Offset.y + m_Placement.translation.y;
                placed.z = m_Offset.z + m_Placement.translation.z;
            }
            else
            {
                placed = m_Placement.translation;
            }
            DALib::g_Engine->SetInstancePosition(m_ToggleMesh.GetEngineInstance(), &placed);
            DALib::g_Engine->UpdateInstance(m_ToggleMesh.GetEngineInstance(), 0, nullptr);
        }
        return CNNButtonControl::SetProperty(msg, a, b); // FUN_0055bc30
    }
    case BUTTON_TOGGLE_PROP_GET_STATE:
        *reinterpret_cast<int*>(a) = m_ToggleState;
        return 0;
    case BUTTON_TOGGLE_PROP_SET_STATE:
        // SETZ: a zero A selects state 1.
        m_ToggleState = (a == 0) ? 1 : 0;
        return 0;
    case BUTTON_TOGGLE_PROP_SOUNDS:
        // The two state sounds, each only when its pointer is non-null.
        if (a != 0)
        {
            m_SoundState0.assign(reinterpret_cast<char const*>(a));
            m_UISoundSlotState0 = FindUISoundSlot(m_SoundState0.c_str()); // FUN_00564610
        }
        if (b != 0)
        {
            m_SoundState1.assign(reinterpret_cast<char const*>(b));
            m_UISoundSlotState1 = FindUISoundSlot(m_SoundState1.c_str());
        }
        return 0;
    default:
        return CNNButtonControl::SetProperty(msg, a, b); // FUN_0055bc30
    }
}

void CNNToggleButtonControl::Activate()
{
    // FUN_0055cc90: ButtonControl's FUN_0055a660 body inlined (the command, else the parent's
    // 0x26), then the state flips and the parent hears 0x30 with the new state as B.
    CNNButtonControl::Activate();
    m_ToggleState = (m_ToggleState == 0) ? 1 : 0;
    TellParentWithValue(this, WIN_NOTIFY_TOGGLED, (uintptr_t)m_ToggleState);
}

