// WireStaticControl, WireButtonControl and RichTextWireButtonControl: wire-box drawing, hit
// test, blinking and button states. Declared in WireControls.h.
//
// Retail: freelancer.exe, the Wire control classes.

#include "WireControls.h"

#include "NeuroNet/Chat/ChatInit.h"        // TEXT_STYLE_BUTTON
#include "Core/GameOptions.h"        // GetGameOption (FUN_005792b0)
#include "Core/FrameTimer.h"          // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Common/Fonts/IDsRdl.h"             // LoadIDsIntoRdl (FUN_0057da40), RdlAppendNode (FUN_0046c800)
#include "Common/Mouse.h"       // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Common/Audio/ClientSoundArch.h"     // LookupClientSoundArch / PlayClientSoundArchIfIdle
#include "Interface/UISounds.h"        // FindUISoundSlot / PlayOrRewindUISoundSlot / PlayUIRolloverSound
#include "NNToolTipControl.h"          // NNToolTipHideGlobal (FUN_004be390)
#include "UIPulse.h"         // NNUIPulseReset / NNUIPulseBlendARGB / idle palette
#include "Space/Cameras/SpaceCamera.h"        // CSpaceCamera (DAT_0067dbf8)
#include "ToolTipHoverInfo.h"       // ToolTipHoverInfo / NNToolTipFeedHover (FUN_004be370)
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"   // Win3DTransformByMatrix (FUN_00423b90)
#include "Interface/Win3DRenderables.h"   // Win3DImmedBatchFlushAll / Win3DImmedBatchReset
#include "Interface/WinFactory.h"

#include "Common/Csys.h"         // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/FLIDMaker.h"           // CreateID
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>
#include <windows.h>

// Retail DAT_0067de10 / DAT_0067dde4 / DAT_0067ddb8 -- the three WINFACTORY<T> statics
// (initializers LAB_005a2830 / LAB_005a2860 / LAB_005a2890).
CWinfactory<CWireStaticControl> g_WireStaticControlFactory("WireStaticControl");
CWinfactory<CWireButtonControl> g_WireButtonControlFactory("WireButtonControl");
CWinfactory<CRichTextWireButtonControl> g_RichTextWireButtonControlFactory(
    "RichTextWireButtonControl");

// Helpers local to this file.
namespace
{
    // DAT_0067de48 -- acquired on first use, shared by SetOrientation and MouseEvent.
    CI3DMathEngine* g_WireMathEngine = nullptr;

    CI3DMathEngine* WireMathEngine()
    {
        if (g_WireMathEngine == nullptr)
            g_WireMathEngine = Acquire3DMathEngine();
        return g_WireMathEngine;
    }

    // DAT_005c75dc
    float const ONE = 1.0f;
    // 0x3b449ba6
    float const WIRE_LINE_WIDTH = 0.003f;

    // FUN_005a2a40 on the batcher DAT_0067dd90.
    void WireBatchAddLine(Vector const* from, Vector const* to, unsigned long argb,
                          unsigned long rgb, float width)
    {
        g_ImmedBatchA.AddLine(from, to, argb, rgb, width);
    }

    void SetIdentity9(Matrix* out)
    {
        MatrixSetIdentity(*out);
    }

    // The parent notification every WireButtonControl handler inlines. Returns the parent's
    // answer, or 0 when there is no WinControl parent.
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

    // The ToolTip record FUN_005a3c30 / FUN_005a46c0 build; retail writes the key and alt id
    // twice.
    void FeedWireToolTip(CWireStaticControl* self, int aux)
    {
        ToolTipHoverInfo info;
        info.IDsAlt = 0;                  // +0x04
        info.IDs = -1;                    // +0x00
        info.AuxField = 0;                // +0x44
        info.IDs = self->GetToolTipIDs();      // +0x00 <- +0xcc
        info.IDsAlt = self->GetToolTipIDs();   // +0x04 <- +0xcc
        info.AuxField = aux;              // +0x44
        info.WorldPos[0] = self->GetWireCenter().x;   // +0x48 <- +0x350
        info.WorldPos[1] = self->GetWireCenter().y;
        info.WorldPos[2] = self->GetWireCenter().z;
        info.HalfExtents[0] = self->GetHalfExtents().x; // +0x54 <- +0xb4
        info.HalfExtents[1] = self->GetHalfExtents().y;
        info.HalfExtents[2] = self->GetHalfExtents().z;
        info.Live = 1;                   // +0x60
        NNToolTipFeedHover(&info);
    }
} // namespace

// The sound-name store of FUN_005a3ee0 / FUN_005a4810: only a non-empty name replaces
// +0x368, and then FUN_00564610 looks it up in the UI sound table.
void CWireStaticControl::StoreSoundName(char const* newSoundName)
{
    if (newSoundName == nullptr || newSoundName[0] == '\0')
        return;
    m_SoundName.assign(newSoundName);
    m_SoundSlot = FindUISoundSlot(m_SoundName.c_str());
}

// ---------------------------------------------------------------------------------------
// WireStaticControl
// ---------------------------------------------------------------------------------------

CWireStaticControl::CWireStaticControl()
{
    // FUN_005a3210 after FUN_0059f860.
    SetIdentity9(&m_WireOrientation);
    m_WireCenter = {0.0f, 0.0f, 0.0f};
    m_Colour[0] = 0;
    m_Colour[1] = 0;
    m_Colour[2] = 0;
    m_Colour[3] = 0;
    m_SoundSlot = 0;
    m_UseColour = 0;
    // Only bit 0 of +0x35d is cleared; the other bits keep whatever the allocation held. Only
    // bit 0 is ever read.
    m_FlushFlags = (unsigned char)(m_FlushFlags & ~WIRE2_FLUSH_BATCHERS);
    m_Blink = 0;
    m_BlinkPhase = 0;
    m_BlinkTimer = 0.0f;
    m_WireState = WIRE_LIT_WHILE_PRESSED | WIRE_PULSE_WHILE_HOVERED;
    // +0x364 (m_ToolTipAux) and +0x384 (m_EdgeMask) are not written here; Init writes the mask.
}

CWireStaticControl::~CWireStaticControl()
{
    // FUN_005a3310.
}

bool CWireStaticControl::HitTest(Vector const* ray)
{
    // FUN_0053f330.
    return CWin3D::HitTest(ray);
}

void CWireStaticControl::SetPosition(Vector const* newPosition)
{
    // LAB_005a3950 (RET 4).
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

    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        m_WireCenter.x = m_Offset.x + m_Placement.translation.x;
        m_WireCenter.y = m_Offset.y + m_Placement.translation.y;
        m_WireCenter.z = m_Offset.z + m_Placement.translation.z;
    }
    else
    {
        m_WireCenter = m_Placement.translation;
    }
}

void CWireStaticControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_005a3a30. Unlike WinControl's FUN_005a0950 it neither moves an engine instance nor
    // recurses into children.
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    WireMathEngine()->MulMatrix(result, *newOrientation, attach);
    m_Placement.rotation = result;
    m_WireOrientation = result;
}

bool CWireStaticControl::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_005a3ea0: re-placing the parent at its own position positions this control with it.
    CWin3D::Reparent(this, newParent); // FUN_0059dd00
    Win3DRegister(this);            // FUN_0059dbf0
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->GetPosition());
    return true;
}

void CWireStaticControl::UpdateBlink()
{
    // Every whole second past 1.0 flips the phase. The compares are on the double sum; an
    // unordered result stops.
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

void CWireStaticControl::Update()
{
    // FUN_005a3aa0.
    CWin3D::Update();
    UpdateBlink();
}

void CWireStaticControl::Draw()
{
    // LAB_005a3420.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0) // FUN_005792b0(6)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)       // FUN_005792b0(9)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if ((m_WireState & WIRE_DRAW_INACTIVE) == 0 && !HasFlag(WIN3D_ACTIVE))
        return;
    if (m_Blink != 0 && m_BlinkPhase != 0)
        return;

    DrawChildren(); // FUN_0059e5c0

    unsigned char const savedLit = (unsigned char)((m_WireState >> 4) & 1);
    unsigned char rgba[4];
    if (!HasFlag(WIN3D_ACTIVE))
    {
        m_WireState = (unsigned char)(m_WireState & ~(WIRE_PRESSED | WIRE_LIT));
        rgba[0] = 0x80;
        rgba[1] = 0x80;
        rgba[2] = 0x80;
        rgba[3] = 0xff;
    }
    else if (savedLit != 0 || ((m_WireState & WIRE_LIT_WHILE_PRESSED) != 0 && (m_WireState & WIRE_PRESSED) != 0))
    {
        rgba[0] = 0xff;
        rgba[1] = 0xff;
        rgba[2] = 0x00;
        rgba[3] = 0xff;
    }
    else if ((m_WireState & WIRE_FOCUSED) != 0 || ((m_WireState & WIRE_HOVERED) != 0 && (m_WireState & WIRE_PULSE_WHILE_HOVERED) != 0))
    {
        // FUN_00561da0 twice: the first result is the colour, the second lands in a scratch
        // dword nobody reads.
        unsigned long pulse = 0;
        NNUIPulseBlendARGB(&pulse);
        unsigned long scratch = 0;
        NNUIPulseBlendARGB(&scratch);
        memcpy(rgba, &pulse, sizeof(rgba));
    }
    else
    {
        memcpy(rgba, &g_NNPaletteCyan, sizeof(rgba)); // DAT_00679bb0
    }
    if ((m_WireState & WIRE_ALWAYS_WHITE) != 0)
    {
        rgba[0] = 0xff;
        rgba[1] = 0xff;
        rgba[2] = 0xff;
        rgba[3] = 0xff;
    }
    if (m_UseColour != 0)
        memcpy(rgba, m_Colour, sizeof(rgba));

    float const center[3] = {m_Placement.translation.x + m_Offset.x, m_Placement.translation.y + m_Offset.y,
                             m_Placement.translation.z + m_Offset.z};
    m_WireCenter = {center[0], center[1], center[2]};
    Vector cornerA = {-m_HalfExtents.x, -m_HalfExtents.y, -m_HalfExtents.z};
    Vector cornerB = {-cornerA.x, cornerA.y, cornerA.z};
    unsigned long const argb = ((unsigned long)rgba[3] << 24) |
                               ((unsigned long)rgba[0] << 16) |
                               ((unsigned long)rgba[1] << 8) |
                               (unsigned long)rgba[2];
    unsigned long const rgb = ((unsigned long)rgba[0] << 16) |
                              ((unsigned long)rgba[1] << 8) |
                              (unsigned long)rgba[2];

    // Bit 2, the bottom edge, (-hx, -hy) -> (hx, -hy).
    if ((m_EdgeMask & WIRE_EDGE_BOTTOM) != 0)
    {
        Vector const to = {center[0] + cornerB.x, center[1] + cornerB.y,
                           center[2] + cornerB.z};
        Vector const from = {center[0] + cornerA.x, center[1] + cornerA.y,
                             center[2] + cornerA.z};
        WireBatchAddLine(&from, &to, argb, rgb, WIRE_LINE_WIDTH);
    }
    // Bit 1, the right edge, (hx, -hy) -> (hx, hy).
    cornerA.x = -cornerA.x;
    cornerA.y = -cornerA.y;
    if ((m_EdgeMask & WIRE_EDGE_RIGHT) != 0)
    {
        Vector const to = {center[0] + cornerA.x, center[1] + cornerA.y,
                           center[2] + cornerA.z};
        Vector const from = {center[0] + cornerB.x, center[1] + cornerB.y,
                             center[2] + cornerB.z};
        WireBatchAddLine(&from, &to, argb, rgb, WIRE_LINE_WIDTH);
    }
    // Bit 0, the top edge, (hx, hy) -> (-hx, hy).
    cornerB.x = -cornerB.x;
    cornerB.y = -cornerB.y;
    if ((m_EdgeMask & WIRE_EDGE_TOP) != 0)
    {
        Vector const to = {center[0] + cornerB.x, center[1] + cornerB.y,
                           center[2] + cornerB.z};
        Vector const from = {center[0] + cornerA.x, center[1] + cornerA.y,
                             cornerA.z + center[2]};
        WireBatchAddLine(&from, &to, argb, rgb, WIRE_LINE_WIDTH);
    }
    // Bit 3, the left edge, (-hx, hy) -> (-hx, -hy).
    cornerA.x = -m_HalfExtents.x;
    cornerA.y = -m_HalfExtents.y;
    cornerA.z = -m_HalfExtents.z;
    if ((m_EdgeMask & WIRE_EDGE_LEFT) != 0)
    {
        Vector const to = {cornerA.x + center[0], cornerA.y + center[1],
                           cornerA.z + center[2]};
        Vector const from = {center[0] + cornerB.x, center[1] + cornerB.y,
                             center[2] + cornerB.z};
        WireBatchAddLine(&from, &to, argb, rgb, WIRE_LINE_WIDTH);
    }

    // Bit 4 goes back to what it was before the inactive branch could clear it.
    m_WireState = (unsigned char)((m_WireState & ~WIRE_LIT) | (savedLit << 4));
    PostDraw(); // vt+0x9c

    // FUN_005a29b0 inlined: flush both batchers (DAT_0067dd90, DAT_0067dd68).
    if ((m_FlushFlags & WIRE2_FLUSH_BATCHERS) != 0)
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
    }
}

void CWireStaticControl::ShowToolTip()
{
    // FUN_005a3c30.
    FeedWireToolTip(this, m_ToolTipAux);
}

intptr_t CWireStaticControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_005a3b00.
    switch (msg)
    {
    case WIN_PROP_LIT:
        m_WireState = (unsigned char)((m_WireState & ~WIRE_LIT) | ((a != 0) ? WIRE_LIT : 0));
        return 0;
    case WIN_NOTIFY_HIGHLIGHT:
        m_WireState = (unsigned char)(m_WireState | WIRE_FOCUSED);
        return 0;
    case WIN_NOTIFY_UNHIGHLIGHT:
        m_WireState = (unsigned char)(m_WireState & ~WIRE_FOCUSED);
        return 0;
    case WIN_PROP_COLOUR:
        memcpy(m_Colour, reinterpret_cast<void const*>(a), sizeof(m_Colour));
        m_UseColour = (b == 1) ? 1 : 0;
        return 0;
    case WIN_PROP_DRAW_INACTIVE:
        m_WireState = (unsigned char)(m_WireState & ~WIRE_DRAW_INACTIVE);
        if (a != 0)
            m_WireState = (unsigned char)(m_WireState | WIRE_DRAW_INACTIVE);
        return 0;
    case WIN_PROP_BLINK:
        m_Blink = 0;
        if (a != 0)
            m_Blink = 1;
        return 0;
    default:
        return CWinControl::SetProperty(msg, a, b);
    }
}

void CWireStaticControl::Init(Vector const* newOffset, Vector const* newHalfExtents,
                             unsigned char alwaysWhite, unsigned char newNoZEnable,
                             int newToolTipIDs, unsigned newEdgeMask)
{
    // FUN_005a3360.
    m_EdgeMask = (newEdgeMask != 0) ? newEdgeMask : WIRE_EDGE_ALL;
    m_Offset = *newOffset;
    m_WireCenter.x = m_Offset.x + m_Placement.translation.x;
    m_WireCenter.y = m_Offset.y + m_Placement.translation.y;
    m_WireCenter.z = m_Offset.z + m_Placement.translation.z;
    m_HalfExtents = *newHalfExtents;
    m_WireState = (unsigned char)((m_WireState & ~WIRE_ALWAYS_WHITE) | ((alwaysWhite << 3) & WIRE_ALWAYS_WHITE));
    m_NoZEnable = newNoZEnable;
    m_ToolTipIDs = newToolTipIDs;
}

// ---------------------------------------------------------------------------------------
// WireButtonControl
// ---------------------------------------------------------------------------------------

CWireButtonControl::CWireButtonControl()
{
    // Bits 1 and 3..7 keep what the allocation held (bit 1 is written by every press before it
    // is read).
    m_ButtonState = (unsigned char)((m_ButtonState & ~WIRE_BUTTON_CAPTURED) | WIRE_BUTTON_ENABLED);
    m_CommandID = 0;
}

CWireButtonControl::~CWireButtonControl()
{
    // FUN_005a3db0.
    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) != 0)
        CWin3D::RemoveCapture(this);
}

bool CWireButtonControl::HitTest(Vector const* ray)
{
    // LAB_005a42c0.
    return CWinControl::HitTest(ray);
}

void CWireButtonControl::Update()
{
    // LAB_005a4080.
    CWin3D::Update(); // FUN_005a17b0
    UpdateBlink();

    // While the button holds the capture, light / unlight as the cursor moves on and off.
    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) == 0)
        return;

    CSpaceCamera* const cam = Win3DGetCamera(); // DAT_0067dbf8
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr); // DAT_00616840 / DAT_00616844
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
    Vector ray;
    ray.x = (float)(world.x * inv);
    ray.y = (float)(world.y * inv);
    ray.z = (float)(world.z * inv);

    if (HitTest(&ray)) // slot 4
    {
        if ((m_WireState & WIRE_PRESSED) != 0)
            return;
        m_WireState = (unsigned char)(m_WireState | WIRE_PRESSED);
        TellParent(this, WIN_NOTIFY_CAPTURED_ENTER);
        if (m_Parent == nullptr)
            return;
        NNUIPulseReset(); // FUN_0059d580
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
        return;
    }
    if ((m_WireState & WIRE_PRESSED) == 0)
        return;
    m_WireState = (unsigned char)(m_WireState & ~WIRE_PRESSED);
    TellParent(this, WIN_NOTIFY_CAPTURED_LEAVE);
    TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
}

void CWireButtonControl::MouseEnter(Vector const* /*Ray*/)
{
    // FUN_005a42d0.
    if (m_Parent != nullptr)
    {
        NNUIPulseReset(); // FUN_0059d580
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    m_WireState = (unsigned char)(m_WireState | WIRE_HOVERED);
    if ((m_ButtonState & WIRE_BUTTON_ENABLED) != 0)
        PlayUIRolloverSound(); // FUN_00564700
}

void CWireButtonControl::MouseLeave(Vector const* /*Ray*/)
{
    // FUN_005a4330.
    if (m_ToolTipIDs != 0)
        NNToolTipHideGlobal(); // FUN_004be390
    TellParent(this, WIN_NOTIFY_UNHIGHLIGHT);
    m_WireState = (unsigned char)(m_WireState & ~WIRE_HOVERED);
}

bool CWireButtonControl::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_005a4380.
    if ((m_ButtonState & WIRE_BUTTON_ENABLED) == 0)
        return false;
    // While some control holds the mouse, a button whose WinControl parent does not hold it
    // ignores the event.
    if (m_Parent != nullptr && Win3DAnyCaptured())
    {
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr && !parentControl->IsCaptured())
            return false;
    }

    if ((m_ButtonState & WIRE_BUTTON_CAPTURED) != 0)
    {
        // The release of a press this button captured.
        if (event->Button != WIN3D_MOUSE_LEFT || event->Action != WIN3D_MOUSE_RELEASE)
            return false;
        m_WireState = (unsigned char)(m_WireState & ~WIRE_PRESSED);
        m_ButtonState = (unsigned char)(m_ButtonState & ~WIRE_BUTTON_CAPTURED);
        CWin3D::RemoveCapture(this); // FUN_0059d960

        // The cursor ray (FUN_004bdd40); unlike Update this goes through the math engine.
        CSpaceCamera* const cam = Win3DGetCamera();
        int cursorX = 0;
        int cursorY = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
        Vector local;
        cam->ScreenToNearPlane(local, (float)cursorX,
                               (float)cursorY);
        Matrix camOrientation;
        camOrientation = cam->GetWorld();
        Vector world;
        WireMathEngine()->TransformMatrix(world, camOrientation, local);
        double const inv =
            ONE / sqrt((double)world.x * world.x +
                        (double)world.y * world.y +
                        (double)world.z * world.z);
        Vector ray;
        ray.x = (float)(world.x * inv);
        ray.y = (float)(world.y * inv);
        ray.z = (float)(world.z * inv);

        if (!HitTest(&ray)) // slot 4
        {
            // Released off the button.
            TellParent(this, WIN_NOTIFY_RELEASE);
            m_WireState = (unsigned char)(m_WireState & ~WIRE_HOVERED);
            return true;
        }

        // The click sound: the UI sound slot, else the sound archetype by name.
        if (m_SoundSlot != -1)
        {
            PlayOrRewindUISoundSlot((unsigned)m_SoundSlot); // FUN_005645c0
        }
        else
        {
            IDString soundID;
            soundID.ID = CreateID(m_SoundName.c_str());
            Archetype::ISound* const arch = LookupClientSoundArch(&soundID); // FUN_0042ae40
            PlayClientSoundArchIfIdle(arch, nullptr, nullptr);          // FUN_004285f0
        }

        if ((m_ButtonState & WIRE_BUTTON_DOUBLE_CLICK) != 0)
        {
            // A double click asks the parent 0x27 first; a zero answer becomes 0x26.
            if (m_Parent == nullptr)
                return true;
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl == nullptr)
                return true;
            if (parentControl->SetProperty(WIN_NOTIFY_DOUBLE_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()),
                                           0) != 0)
                return true;
            parentControl->SetProperty(WIN_NOTIFY_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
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
        m_ButtonState = (unsigned char)(m_ButtonState | WIRE_BUTTON_DOUBLE_CLICK);
    else
        m_ButtonState = (unsigned char)(m_ButtonState & ~WIRE_BUTTON_DOUBLE_CLICK);
    TellParent(this, WIN_NOTIFY_PRESS);
    m_WireState = (unsigned char)(m_WireState | WIRE_PRESSED);
    m_ButtonState = (unsigned char)(m_ButtonState | WIRE_BUTTON_CAPTURED);
    if (m_Parent != nullptr)
    {
        NNUIPulseReset(); // FUN_0059d580
        TellParent(this, WIN_NOTIFY_HIGHLIGHT);
    }
    CWin3D::PushCapture(this); // FUN_0059d8d0
    return true;
}

void CWireButtonControl::ShowToolTip()
{
    // FUN_005a46c0: the record's aux dword is the command id.
    FeedWireToolTip(this, m_CommandID);
}

intptr_t CWireButtonControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_005a4690.
    if (msg == BUTTON_PROP_GET_COMMAND)
    {
        *reinterpret_cast<int*>(a) = m_CommandID;
        return 0;
    }
    return CWireStaticControl::SetProperty(msg, a, b);
}

void CWireButtonControl::Activate()
{
    // FUN_005a3e50.
    if (m_CommandID != 0)
    {
        HUDPostCommand((unsigned)m_CommandID, 0); // FUN_005763b0
        return;
    }
    TellParent(this, WIN_NOTIFY_CLICK);
}

void CWireButtonControl::Init(char const* newSoundName, Vector const* newOffset,
                             Vector const* newHalfExtents, unsigned char alwaysWhite,
                             unsigned char newNoZEnable, int newToolTipIDs, int newCommandID,
                             unsigned newEdgeMask)
{
    // FUN_005a3ee0 (FUN_005a3360 inlined).
    CWireStaticControl::Init(newOffset, newHalfExtents, alwaysWhite, newNoZEnable,
                            newToolTipIDs, newEdgeMask);
    m_CommandID = newCommandID;
    StoreSoundName(newSoundName);
}

// ---------------------------------------------------------------------------------------
// RichTextWireButtonControl
// ---------------------------------------------------------------------------------------

CRichTextWireButtonControl::CRichTextWireButtonControl()
{
    m_TextWinRef = &m_TextWin;
    m_TextWin = nullptr;
}

CRichTextWireButtonControl::~CRichTextWireButtonControl()
{
}

void CRichTextWireButtonControl::Init(char const* newSoundName, Vector const* newOffset,
                                     Vector const* newHalfExtents, unsigned char alwaysWhite,
                                     unsigned char newNoZEnable, int newToolTipIDs,
                                     unsigned captionIDs, int newCommandID,
                                     unsigned newEdgeMask)
{
    // FUN_005a4810.
    CWireStaticControl::Init(newOffset, newHalfExtents, alwaysWhite, newNoZEnable,
                            newToolTipIDs, newEdgeMask); // FUN_005a3360
    m_CommandID = newCommandID;
    StoreSoundName(newSoundName);

    // "Text" is DAT_005d075c.
    std::string nickname(GetName());
    nickname.append("Text");
    m_TextWin = static_cast<CRichTextWin*>(
        WinFactoryCreate(nickname.c_str(), "RichTextWin", this, nullptr)); // FUN_0059db20
    if (m_TextWin == nullptr)
        return;

    // The caption box sits on the wire box's top-left corner.
    Vector attachOffset;
    attachOffset.x = m_Offset.x - m_HalfExtents.x;
    attachOffset.y = m_Offset.y + m_HalfExtents.y;
    attachOffset.z = m_Offset.z;
    m_TextWin->SetAttachOffset(&attachOffset);                               // FUN_00579c40
    m_TextWin->SetNormSize(m_HalfExtents.x + m_HalfExtents.x,
                         m_HalfExtents.y + m_HalfExtents.y);                // FUN_00579cc0
    m_TextWin->SetAutoScrollbar(false);                                     // FUN_005799f0
    m_TextWin->SetNeverHit(true);                                           // FUN_00579880
    m_TextWin->SetAlignMode(RICH_ALIGN_MIDDLE);                                             // FUN_00579a60

    if (captionIDs == 0)
        return;

    // FUN_0057da40 loads the ids without the trailing-paragraph trim; FUN_0057b3e0 appends.
    RenderDisplayList caption;
    CStyleNode style(TEXT_STYLE_BUTTON);
    RdlAppendNode(caption, style.Clone());
    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    RdlAppendNode(caption, justify.Clone());
    LoadIDsIntoRdl(captionIDs, caption);
    m_TextWin->AppendContent(caption);
}

void CWireStaticControl::JoinColumn(CWinControl* const* controls, int count)
{
    // FUN_005a4b50.
    CWireStaticControl* prev = nullptr;
    for (int index = 0; index < count; ++index)
    {
        CWireStaticControl* const cur = static_cast<CWireStaticControl*>(controls[index]);
        CWireStaticControl* const next = (index + 1 != count)
                                            ? static_cast<CWireStaticControl*>(controls[index + 1])
                                            : nullptr;

        // Highlighted (hovered or focused) with no lit (bit 4) neighbour on either side.
        unsigned char const state = cur->m_WireState;
        unsigned char const focused = (unsigned char)((state >> 1) & 1);
        unsigned char alone = 0;
        if (focused != 0 || (state & WIRE_HOVERED) != 0)
        {
            alone = 1;
            if (next != nullptr && (next->m_WireState & WIRE_LIT) != 0)
                alone = 0;
            else if (prev != nullptr && (prev->m_WireState & WIRE_LIT) != 0)
                alone = 0;
        }

        // The full box unless the next control is shown, this one is not lit and not
        // highlighted alone.
        if (next == nullptr || !next->HasFlag(WIN3D_VISIBLE) || !next->HasFlag(WIN3D_ACTIVE)
            || (cur->m_WireState & WIRE_LIT) != 0 || alone != 0)
        {
            cur->m_EdgeMask = WIRE_EDGE_ALL;
        }
        else if (focused == 0 && (cur->m_WireState & WIRE_HOVERED) == 0)
        {
            if (prev != nullptr && (prev->m_WireState & (WIRE_HOVERED | WIRE_FOCUSED | WIRE_LIT)) != 0)
                cur->m_EdgeMask = WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            else
                cur->m_EdgeMask = WIRE_EDGE_TOP | WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
        }
        else
        {
            cur->m_EdgeMask = WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            if (prev == nullptr || (prev->m_WireState & WIRE_LIT) == 0)
                cur->m_EdgeMask = WIRE_EDGE_TOP | WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
            if ((next->m_WireState & WIRE_LIT) == 0)
                cur->m_EdgeMask |= WIRE_EDGE_BOTTOM;
        }

        // A coloured control below an uncoloured one takes over the shared edge: the previous
        // one gets its bottom edge, this one loses its top edge.
        if (prev != nullptr && (prev->m_EdgeMask & WIRE_EDGE_BOTTOM) == 0 &&
            (cur->m_EdgeMask & WIRE_EDGE_TOP) != 0 && prev->m_UseColour == 0 && cur->m_UseColour != 0)
        {
            prev->m_EdgeMask |= WIRE_EDGE_BOTTOM;
            cur->m_EdgeMask &= ~(unsigned)WIRE_EDGE_TOP;
        }

        prev = cur;
    }
}
