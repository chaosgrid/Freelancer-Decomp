// The HUD button: WinButton (spinning mesh with a projected-rectangle hit test) and the
// HUD_Button element built on it, with its factory.
//
// The classes are declared in HUDButton.h.
//
// Retail: freelancer.exe, classes WinButton and HUD_Button.

#include "HUDButton.h"

#include "Space/CockpitLoad.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/RichText.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // FUN_00421050 + FUN_00421070 on the holder: IEngine::SetInstanceMatrix(+0x04, Transform)
    // then UpdateInstance(+0x04, 0, 0).
    void HolderSetMatrixAndUpdate(CClientMeshHolder* holder, Transform const* transform)
    {
        DALib::g_Engine->SetInstanceMatrix(holder->GetEngineInstance(), transform);
        holder->Update();
    }
} // namespace

// ============================================================================================
// WinButton
// ============================================================================================

CWinButton::CWinButton()
{
    // Inlined in FUN_004c8d40; the rest pose starts at identity (FUN_004b5150).
    TransformSetIdentity(m_RestPose);
    m_Hover = 0;
    m_SpinAngle = 0.0f;
    m_SpinSpeed = 180.0f;
    m_FieldE8 = 0.85f;
    m_FieldEC = 0.75f;
    m_ByteF0 = 0;
}

bool WinButtonProjectedRect(CClientMeshHolder* holder, float* outRect4)
{
    // FUN_0059f200.
    if (!holder->HasInstance())
        return false;

    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(holder->GetEngineInstance(), 0, &radius, &center);
    const Vector* const pos = DALib::g_Engine->GetInstancePosition(holder->GetEngineInstance());
    Vector world;
    world.x = center.x + pos->x;
    world.y = center.y + pos->y;
    world.z = center.z + pos->z;

    ViewRect rect;
    float depth = 0.0f;
    if (GetProjectedBoundingBox(AsCamera(Win3DGetCamera()), world, radius, &rect, depth) == 0)
        return false;

    outRect4[0] = (float)rect.Left;
    outRect4[1] = (float)rect.Top;
    outRect4[2] = (float)rect.Right;
    outRect4[3] = (float)rect.Bottom;
    return true;
}

bool CWinButton::HitTest(Vector const* ray)
{
    // FUN_0059f2e0.
    (void)ray;
    float rect[4];
    if (!WinButtonProjectedRect(&m_MeshHolder, rect))
        return false;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    float const y = (float)cursorY;
    float const x = (float)cursorX;
    // Edges included; NaN rejects.
    if (!(x >= rect[0]))
        return false;
    if (!(x <= rect[2]))
        return false;
    if (!(y >= rect[1]))
        return false;
    if (!(y <= rect[3]))
        return false;
    return true;
}

void CWinButton::SetPosition(Vector const* newPosition)
{
    // LAB_004c9320.
    m_Placement.translation = *newPosition;
    m_RestPose.translation = *newPosition;
    m_Placement.rotation = m_RestPose.rotation;
    m_Placement.translation = m_RestPose.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &m_Placement);
}

void CWinButton::SetOrientation(Matrix const* newOrientation)
{
    // LAB_004c92e0: the orientation, then the live orientation and position into the rest pose.
    m_Placement.rotation = *newOrientation;
    m_RestPose.rotation = m_Placement.rotation;
    m_RestPose.translation = m_Placement.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &m_Placement);
}

void CWinButton::SetTransform(Transform const& newTransform)
{
    // FUN_004c92b0.
    m_Placement.rotation = newTransform.rotation;
    m_Placement.translation = newTransform.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &m_Placement);
}

void CWinButton::Update()
{
    // FUN_0059f360.
    double const dt = GetClientFrameTimeCapped();

    // Only a positive speed moves the angle.
    if (m_SpinSpeed > 0.0f)
    {
        double const delta = dt * m_SpinSpeed;
        if (m_Hover != 0)
        {
            m_SpinAngle = (float)(delta + m_SpinAngle);
        }
        else
        {
            // Off the button the angle runs on at twice the speed to the nearer rest: past 180
            // it continues to 359 and snaps to 0, otherwise it winds back below 1 and snaps.
            double const delta2 = delta + delta;
            if (m_SpinAngle > 180.0f)
            {
                double const next = delta2 + m_SpinAngle;
                m_SpinAngle = (float)next;
                if (next > 359.0)
                    m_SpinAngle = 0.0f;
            }
            else
            {
                double const next = m_SpinAngle - delta2;
                m_SpinAngle = (float)next;
                if (next < 1.0)
                    m_SpinAngle = 0.0f;
            }
        }
    }

    // Wrap into (-360, 360); NaN is left alone.
    if (m_SpinAngle >= 360.0f)
        m_SpinAngle = (float)((double)m_SpinAngle - 360.0);
    else if (m_SpinAngle <= -360.0f)
        m_SpinAngle = (float)((double)m_SpinAngle + 360.0);

    // The rest orientation times RotateMatrix((0, angle, 0)), with the rest translation, into
    // the live transform and the instance.
    Vector angles;
    angles = {0.0f, m_SpinAngle, 0.0f};
    Matrix const spin = RotateMatrix(angles);
    // DAT_0067dd10 (g_Win3DObjectMath, shared with FUN_0059efa0), FUN_005b73e0 when null.
    if (g_Win3DObjectMath == nullptr)
        g_Win3DObjectMath = Acquire3DMathEngine();
    Transform live;
    g_Win3DObjectMath->MulMatrix(live.rotation, m_RestPose.rotation,
                                 spin);
    live.translation = m_RestPose.translation;
    m_Placement.rotation = live.rotation;
    m_Placement.translation = live.translation;
    HolderSetMatrixAndUpdate(&m_MeshHolder, &m_Placement);

    // The Win3D child walk (FUN_005a17b0 inlined).
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const nextChild = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = nextChild;
    }
}

void CWinButton::Draw()
{
    // FUN_0059f510: "[INTERFACE]" (option 6) and "NEURONET" (option 9) must both be on.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;

    if (HasFlag(WIN3D_VISIBLE))
    {
        m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
        // With bit 0 of +0xa4 the tinted pass (FUN_00434630).
        if ((m_DrawFlags & 1) != 0)
        {
            SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.GetEngineInstance(), 1,
                                                   m_TintRGBA, 1, 1.0f, 0);
        }
    }

    if (m_ChildHead != nullptr)
        DrawChildren();
}

void CWinButton::MouseOver(Vector const* ray)
{
    // FUN_004c9380.
    m_Hover = HitTest(ray) ? 1 : 0;
}

void CWinButton::MouseLeave(Vector const* ray)
{
    // LAB_004c93a0.
    (void)ray;
    m_Hover = 0;
}

// ============================================================================================
// HUD_Button
// ============================================================================================

CHUD_Button::CHUD_Button(INIReader& reader)
{
    // FUN_004c8d40 after the WinButton part: the HUDItem part at +0xf4 (inlined), the action
    // string at +0x12c emptied, both vptrs, HUDItem's name "Button" (FUN_00420750), the position
    // (0, 0, -5) straight into +0x60, +0x150 = 0, then the ini keys.
    m_Action.Length = 0;
    m_Action.Data[0] = '\0';
    CHUDItem::m_Name = "Button";   // HUDItem's TString, not Win3D's +0x18 name
    m_Placement.translation = {0.0f, 0.0f, -5.0f};
    m_CommandID = 0;

    while (reader.ReadValue())
    {
        if (reader.IsValue("action"))
        {
            char const* const value = reader.GetValueString();
            m_Action = value;
            m_CommandID = 0;
            if (m_Action == "radio")
                m_CommandID = USER_RADIO;
            else if (m_Action == "status")
                m_CommandID = USER_STATUS;
            else if (m_Action == "zoom")
                m_CommandID = USER_RADAR_ZOOM;
            else if (m_Action == "navmap")
                m_CommandID = USER_NAV_MAP;
            else if (m_Action == "toggle_manuevers")
                m_CommandID = USER_MANEUVER_WINDOW;
            else
                DebugPrint("Warning: unknown HUD_Button action %s\n", value);
        }
        else if (reader.IsValue("object"))
        {
            LoadMeshAndCreate(nullptr, reader.GetValueString(), 0);
        }
        else if (reader.IsValue("object_pos"))
        {
            // Values 1, 0, 2 read in that order.
            float const y = reader.GetValueFloat(1);
            float const x = reader.GetValueFloat(0);
            float const z = reader.GetValueFloat(2);
            m_Placement.translation = {x, y, z};
            m_RestPose.translation = {x, y, z};
            SetTransform(m_RestPose);
        }
        else if (reader.IsValue("tool_tip_id"))
        {
            m_ToolTipIDs = (int)reader.GetValueFloat(0);
        }
    }
}

CHUD_Button::~CHUD_Button()
{
    // FUN_004c94b0: WinObject::Destroy inlined (release a bound instance, clear bits 0 and 1,
    // slot 10 on every child, FUN_0059dc00); then ~HUDItem, the holder's destructor and ~Win3D
    // run as the bases unwind.
    CWinObject::Destroy();
}

void CHUD_Button::Update()
{
    // LAB_004c93d0: visible only with DAT_00673560 set and options 6 and 0xa on.
    bool const visible = IsCockpitResourceStringLoading() &&
                          GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
                          GetGameOption(GAME_OPT_HUD) != 0;
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_VISIBLE) | (visible ? WIN3D_VISIBLE : 0));
    if (m_Hover != 0)
        CHUDItem::ShowToolTip(); // FUN_004c81d0 on +0xf4
    CWinButton::Update();        // tail call FUN_0059f360
}

void CHUD_Button::Draw()
{
    // LAB_004c93b0: depth test off, then a tail call of FUN_0059f510.
    Win3DDisable(WIN3D_DEPTH_TEST);
    CWinButton::Draw();
}

bool CHUD_Button::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_004c9430: a click (-1, 2) posts the command record through FUN_0054bcb0.
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    SpaceCommand command;
    memset(&command, 0, sizeof(command));
    command.PostedFlag = 1;
    command.ID = m_CommandID;
    if (m_CommandID == 0)
        return false;
    return SpaceSendCommand(&command);
}

CHUDItem* CHUD_ButtonFactory::Create(INIReader& reader)
{
    // FUN_004c8d40: operator new(0x154), WinObject's ctor FUN_004c9060, the rest inlined.
    CHUD_Button* const button = new CHUD_Button(reader);
    return button;
}

// Variables local to this file.
namespace
{
    // DAT_006733b0 -- XC entry LAB_004c8320: FUN_004c8ca0(this, "Button"); atexit LAB_004c8340.
    CHUD_ButtonFactory g_HUDButtonFactory("Button");
} // namespace
