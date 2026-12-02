// The static mesh control: Create from the ini properties, update, drawing and property
// handling. See nn_static_control.h.
//
// Retail: freelancer.exe, class StaticControl.

#include "NeuroNet/Controls/nn_static_control.h"
#include "Space/HUD/hud_widescreen.h"   // port-only (widescreen)

#include "Common/Graphics/engine_light.h"         // EngineLightClearRegisteredList (FUN_004101e0)
#include "Core/game_options.h"         // GetGameOption (FUN_005792b0)
#include "Core/globals.h"              // GetClientFrameTimeCapped, g_RenderSurfaceWidth / Height
#include "NeuroNet/Controls/nn_ui_pulse.h"          // g_NNPaletteCyan / _679b94
#include "Interface/tooltip_hover.h"        // ToolTipHoverInfo / NNToolTipFeedHover (FUN_004be370)
#include "Interface/win3d.h"
#include "Interface/win3d_engine_submit.h"  // FUN_0059efa0 / FUN_00434630 / FUN_00434670
#include "Interface/win3d_immediate.h"      // Win3DEnable / Disable, viewport and projection helpers
#include "Interface/win3d_render.h"         // Win3DApplyCamera (FUN_00422950)
#include "Interface/win_factory.h"

#include "common_csys.h"          // Acquire3DMathEngine (FUN_005b73e0)
#include "common_ini.h"           // INI_Reader
#include "x86math.h"

#include "DALib.h"
#include "engine/engbase.h"
#include "render/IRenderPipeline.h"
#include "render/rendcomp.h"
#include "bit_cast.h"

#include <math.h>
#include <string.h>

// Retail DAT_0067c504 -- WINFACTORY<StaticControl> (static init LAB_00587e10: FUN_005899b0
// "StaticControl" + atexit LAB_00587e30 -> FUN_00579380); Create FUN_00589a20.
CWinfactory<CNNStaticControl> g_StaticControlFactory("StaticControl");

namespace
{
    // s_E:\FL\Scratch\Source\Client\Interface\StaticControl.cpp_005e4ec0 (the viewport calls'
    // source-file argument, lines 0x13d and 0x185).
    char const g_StaticControlCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\StaticControl.cpp";

    // DAT_005db098 -- Update's "already at the start angle" threshold.
    float const ANGLE_EPSILON = 9.99999975e-05f;
    // DAT_005c7f68
    float const INV255 = 1.0f / 255.0f;
    // The render-to-window camera's vertical field of view.
    float const WINDOW_FOV_Y = 35.0f;
    // Where a render-to-window instance sits while it is drawn.
    float const WINDOW_DEPTH = -87.0f;

    // DAT_0067c53c -- the 3DMathEngine this class acquires on first use (FUN_005b73e0).
    CI3DMathEngine* g_StaticMathEngine = nullptr;

    CI3DMathEngine* StaticMathEngine()
    {
        if (g_StaticMathEngine == nullptr)
            g_StaticMathEngine = Acquire3DMathEngine();
        return g_StaticMathEngine;
    }

    bool HasInstance(CWinControl const* control)
    {
        return control->m_MeshHolder.m_EngineInstance !=
               INVALID_INSTANCE_INDEX;
    }

    // FUN_004215b0 on a 3x4 local with its position cleared: identity orientation, origin.
    void SetIdentityTransform(float* transform12)
    {
        transform12[0] = 1.0f;
        transform12[1] = 0.0f;
        transform12[2] = 0.0f;
        transform12[3] = 0.0f;
        transform12[4] = 1.0f;
        transform12[5] = 0.0f;
        transform12[6] = 0.0f;
        transform12[7] = 0.0f;
        transform12[8] = 1.0f;
        transform12[9] = 0.0f;
        transform12[10] = 0.0f;
        transform12[11] = 0.0f;
    }

    // Port-only helper for the placement Init (0x005885a2), Create's "offset" (0x005880fb) and
    // property 0x17 (0x005891b2) inline: identity orientation at offset + position.
    void PlaceInstanceAtOffset(CNNStaticControl* self)
    {
        float transform[12];
        SetIdentityTransform(transform);
        transform[9] = self->m_Offset.x + self->m_Position.x;
        transform[10] = self->m_Offset.y + self->m_Position.y;
        transform[11] = self->m_Offset.z + self->m_Position.z;
        DALib::g_Engine->SetInstanceMatrix(self->m_MeshHolder.m_EngineInstance, (const ::Transform*)transform);
        DALib::g_Engine->UpdateInstance(self->m_MeshHolder.m_EngineInstance, 0, nullptr);
    }

    // One plane rotation of the three rows of a 3x3, as SetOrientation and the angle
    // properties unroll it. SetOrientation and the first turn of each property round C to a
    // float first; the second turn of each property keeps both at full precision.
    void RotateColumns(Matrix* m, int colA, int colB, double c, double s)
    {
        for (int row = 0; row < 3; ++row)
        {
            double const a = m->e[row][colA];
            double const b = m->e[row][colB];
            m->e[row][colA] = (float)(c * a + s * b);
            m->e[row][colB] = (float)(c * b - s * a);
        }
    }

    // The holder tint Draw writes before FUN_0059efa0 (0x00588aab).
    void SetHolderTint(CClientMeshHolder* holder, unsigned char const* rgba)
    {
        holder->m_UserFloats[0] = (float)((double)rgba[0] * INV255);
        holder->m_UserFloats[1] = (float)((double)rgba[1] * INV255);
        holder->m_UserFloats[2] = (float)((double)rgba[2] * INV255);
        holder->m_UserFloats[4] = (float)((double)rgba[3] * INV255);
    }

    // SetProperty 0xd / 0xf / 0x11 (0x00589261, 0x00589379, 0x0058948b): the instance turned
    // back by the old angle, then by the new one.
    void TurnInstanceAngle(CNNStaticControl* self, int colA, int colB, float oldAngle,
                           float newAngle)
    {
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(self->m_MeshHolder.m_EngineInstance);
        double const back = -(double)oldAngle;
        RotateColumns(&xform.rotation, colA, colB, (float)cos(back), sin(back));
        double const forward = (double)newAngle;
        RotateColumns(&xform.rotation, colA, colB, cos(forward), sin(forward));
        DALib::g_Engine->SetInstanceMatrix(self->m_MeshHolder.m_EngineInstance, &xform);
        DALib::g_Engine->UpdateInstance(self->m_MeshHolder.m_EngineInstance, 0, nullptr);
    }

    // The "boolean" INI keys: only a value equal to 0.0 (DAT_005c8ba8) gives 0.
    unsigned char INIFlag(INIReader* ini)
    {
        return (ini->GetValueFloat(0) != 0.0) ? 1 : 0;
    }
}

CNNStaticControl::CNNStaticControl()
    : m_CurRoll(0.0f)
    , m_CurPitch(0.0f)
    , m_CurYaw(0.0f)
    , m_NoMeshRender(0)
    , m_NoWireRender(0)
    , m_NoColoring(0)
    , Field_0x347(0)
    , m_UseColours(0)
    , m_EnableRotation(0)
    , m_NoClearRender(1)
    , m_RenderToWindow(0)
    , m_ZClear(0)
    , m_ForceRadius(0.0f)
    , m_RotationSpeed(0.0f)
{
    // FUN_00587e40 after FUN_0059f860.
    m_Camera.Construct();
    m_StartYpr = {0.0f, 0.0f, 0.0f};
    Pad34d[0] = 0;
    Pad34d[1] = 0;
    Pad34d[2] = 0;
    memset(m_MeshColour, 0, sizeof(m_MeshColour));
    memset(m_WireColour, 0, sizeof(m_WireColour));
}

CNNStaticControl::~CNNStaticControl()
{
    // FUN_00587f60. Nothing to free.
}

void CNNStaticControl::SetPosition(Vector const* newPosition)
{
    // LAB_005896b0 (RET 4).
    m_RequestedPosition = *newPosition;

    Vector placed;
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        Vector attach;
        GetAttachPosition(&attach); // slot 41
        placed.x = attach.x + newPosition->x;
        placed.y = attach.y + newPosition->y;
        placed.z = attach.z + newPosition->z;
    }
    else
    {
        placed = *newPosition;
    }
    m_Position = placed;

    if (HasInstance(this))
    {
        Vector instance;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            instance.x = m_Position.x + m_Offset.x;
            instance.y = m_Position.y + m_Offset.y;
            instance.z = m_Position.z + m_Offset.z;
        }
        else
        {
            instance = m_Position;
        }
        DALib::g_Engine->SetInstancePosition(m_MeshHolder.m_EngineInstance, &instance);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.m_EngineInstance, 0, nullptr);
    }

    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->SetPosition(&m_Position);
}

void CNNStaticControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_00588d00 (RET 4). The instance gets the result turned by pitch, yaw, then roll.
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix result;
    StaticMathEngine()->MulMatrix(result, *newOrientation,
                                  attach);
    m_Orientation = result;
    if (!HasInstance(this))
        return;

    Matrix turned;
    turned = result;
    double const pitch = (double)m_CurPitch;
    RotateColumns(&turned, 1, 2, (float)cos(pitch), sin(pitch));
    double const yaw = (double)m_CurYaw;
    RotateColumns(&turned, 2, 0, (float)cos(yaw), sin(yaw));
    double const roll = (double)m_CurRoll;
    RotateColumns(&turned, 0, 1, (float)cos(roll), sin(roll));
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.m_EngineInstance, &turned); // +0x94
    DALib::g_Engine->UpdateInstance(m_MeshHolder.m_EngineInstance, 0, nullptr);
}

bool CNNStaticControl::Create(CWin3D* newParent, void* data)
{
    // LAB_00587fc0 (RET 8).
    Win3DReparent(this, newParent); // FUN_0059dd00
    Win3DRegister(this);            // FUN_0059dbf0
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr)
    {
        while (ini->ReadValue())
        {
            if (ini->IsValue("mesh")) // DAT_005dba88
            {
                SetMesh(ini->GetValueString(), 0); // slot 38
                continue;
            }
            if (ini->IsValue("mouse_size"))
            {
                float const y = (float)ini->GetValueFloat(1);
                float const x = (float)ini->GetValueFloat(0);
                float const z = (float)ini->GetValueFloat(2);
                m_HalfExtents = {x, y, z};
                continue;
            }
            if (ini->IsValue("offset"))
            {
                float const y = (float)ini->GetValueFloat(1);
                float const x = (float)ini->GetValueFloat(0);
                float const z = (float)ini->GetValueFloat(2);
                m_Offset = {x, y, z};
                if (HasInstance(this))
                    PlaceInstanceAtOffset(this);
                continue;
            }
            if (ini->IsValue("hardpoint"))
            {
                // Filled from the NEW parent's hardpoint of that name (slot 36); the answer is
                // +0x328.
                strcpy(m_HardpointName, ini->GetValueString());
                MatrixSetIdentity(m_AttachOrientation);
                m_AttachPosition = {0.0f, 0.0f, 0.0f};
                if (newParent == nullptr)
                    continue;
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl == nullptr)
                    continue;
                m_Attached = parentControl->GetHardpointTransform(ini->GetValueString(),
                                                                 &m_AttachXform)
                                ? 1
                                : 0;
                continue;
            }
            if (ini->IsValue("no_z_enable"))
            {
                m_NoZEnable = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("zclear"))
            {
                m_ZClear = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_mesh_render"))
            {
                m_NoMeshRender = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_wire_render"))
            {
                m_NoWireRender = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_coloring"))
            {
                m_NoColoring = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("render_to_window"))
            {
                m_RenderToWindow = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("no_clear_render"))
            {
                m_NoClearRender = INIFlag(ini);
                continue;
            }
            if (ini->IsValue("force_radius"))
            {
                m_ForceRadius = (float)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("rotation_speed"))
            {
                m_RotationSpeed = (float)ini->GetValueFloat(0);
                continue;
            }
            if (ini->IsValue("enable_rotation"))
            {
                m_EnableRotation = INIFlag(ini);
                continue;
            }
            if (!ini->IsValue("starting_yaw_pitch_roll"))
                continue;

            float const pitch = (float)ini->GetValueFloat(1);
            float const yaw = (float)ini->GetValueFloat(0);
            float const roll = (float)ini->GetValueFloat(2);
            m_StartYpr = {yaw, pitch, roll};
            m_CurYaw = m_StartYpr.x;
            m_CurPitch = m_StartYpr.y;
            m_CurRoll = m_StartYpr.z;
        }
    }

    // The parent is re-placed at its own position, which positions this control with it.
    if (parent != nullptr)
        parent->SetPosition(&parent->m_Position);
    return true;
}

void CNNStaticControl::Update()
{
    // LAB_00588e80: Win3D's child walk (FUN_005a17b0) at the head and again on every way out.
    CWin3D::Update();
    if (!HasInstance(this) || m_RotationSpeed == 0.0f)
    {
        CWin3D::Update();
        return;
    }

    Matrix const identity = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    if (m_EnableRotation != 0)
    {
        m_CurYaw = (float)(GetClientFrameTimeCapped() *
                                        (double)m_RotationSpeed +
                                    (double)m_CurYaw); // FUN_0042d680
        SetOrientation(&identity); // slot 7
        CWin3D::Update();
        return;
    }

    // Rotation off: if any angle is more than sqrt(1e-4) away from its start (or unordered),
    // all three snap back.
    float const pitch = m_CurPitch;
    float const roll = m_CurRoll;
    double const dYaw = (double)m_StartYpr.x - (double)m_CurYaw;
    double const dPitch = (double)m_StartYpr.y - (double)pitch;
    double const dRoll = (double)m_StartYpr.z - (double)roll;
    double const eps = (double)ANGLE_EPSILON;
    if (!(dYaw * dYaw <= eps) || !(dPitch * dPitch <= eps) || !(dRoll * dRoll <= eps))
    {
        m_CurPitch = m_StartYpr.y;
        m_CurYaw = m_StartYpr.x;
        m_CurRoll = m_StartYpr.z;
        SetOrientation(&identity); // slot 7
    }
    CWin3D::Update();
}

void CNNStaticControl::Draw()
{
    // Port-only: owners that walk their children themselves (CHUDTargetBase, NN_MainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    // LAB_00588770.
    CWin3D::Draw(); // FUN_0059e5c0
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_STATIC_CONTROLS) == 0)
        return;
    EngineLightClearRegisteredList(); // FUN_004101e0
    if (!HasInstance(this))
    {
        PostDraw(); // slot 39 (+0x9c), 0x00588ce2
        return;
    }

    // The mesh and wire colours: the pair from property 0x18, else the idle cyan for both; an
    // inactive control's wire goes grey, "no_coloring" whitens the mesh.
    unsigned char mesh[4];
    unsigned char wire[4];
    if (m_UseColours != 0)
    {
        memcpy(mesh, m_MeshColour, sizeof(mesh));
        memcpy(wire, m_WireColour, sizeof(wire));
    }
    else
    {
        memcpy(mesh, &g_NNPaletteCyan, sizeof(mesh));
        memcpy(wire, &g_NNPaletteCyan, sizeof(wire));
    }
    if ((m_Flags & WIN3D_ACTIVE) == 0)
        memcpy(wire, &g_NNPaletteGrey, sizeof(wire));
    if (m_NoColoring != 0)
    {
        mesh[0] = 0xff;
        mesh[1] = 0xff;
        mesh[2] = 0xff;
        mesh[3] = 0xff;
    }

    // The draw scale: "force_radius" over the instance's radius (Engine +0x88); 0 keeps 1.0.
    float radius = 0.0f;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(m_MeshHolder.m_EngineInstance, 0, &radius, &centre);
    float scale = 1.0f;
    if (m_ForceRadius != 0.0f)
        scale = m_ForceRadius / radius;

    CSpaceCamera* viewCamera = Win3DGetCamera(); // DAT_0067dbf8
    int savedViewport[4];
    Vector placed;
    if (m_RenderToWindow != 0)
    {
        // The instance's box projected by the Win3D camera, truncated, shrunk by two pixels and
        // flipped in y; off-screen or clipped boxes draw nothing.
        Win3DGetViewport(0xba2, savedViewport); // FUN_00422390
        float const* const at = (const float*)m_MeshHolder.GetPosition(); // FUN_00420fb0
        placed = {at[0], at[1], at[2]};
        ICamera* const winCamera = AsCamera(Win3DGetCamera());
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        Vector corner;
        corner.x = placed.x - m_HalfExtents.x;
        corner.y = placed.y - m_HalfExtents.y;
        corner.z = placed.z - m_HalfExtents.z;
        winCamera->Project(&x, &y, &z, &corner); // camera slot 13 (+0x34)
        int left = (int)x;
        int bottom = (int)y;
        corner.x = placed.x + m_HalfExtents.x;
        corner.y = placed.y + m_HalfExtents.y;
        corner.z = placed.z + m_HalfExtents.z;
        winCamera->Project(&x, &y, &z, &corner);
        int right = (int)x;
        int top = (int)y;
        if (left < 0 || top < 0 || right < 0 || bottom < 0)
        {
            bottom = 0;
            right = 0;
            top = 0;
            left = 0;
        }
        int rect[4];
        rect[0] = left + 2;
        rect[1] = top + 2;
        rect[2] = right - 2;
        rect[3] = bottom - 2;
        int const height = (int)g_RenderSurfaceHeight; // DAT_00610854
        if (rect[1] >= height || rect[3] >= height)
            return;
        int const width = (int)g_RenderSurfaceWidth; // DAT_00610850
        if (rect[0] >= width || rect[2] >= width)
            return;
        if (rect[0] < 0 || rect[2] < 0 || rect[1] < 0 || rect[3] < 0)
            return;

        // The instance moved in front of the window camera, fitted to the rect with the Win3D
        // camera's near / far (FUN_0040fb60).
        Vector const behind = {0.0f, 0.0f, WINDOW_DEPTH};
        m_MeshHolder.SetPosition(&behind); // FUN_00420fd0
        DALib::g_Engine->UpdateInstance(m_MeshHolder.m_EngineInstance, 0, nullptr);
        m_Camera.SetViewportEx(rect, 1); // FUN_0040fb80
        CSpaceCamera const* const sceneCamera = Win3DGetCamera();
        m_Camera.m_ZNear = sceneCamera->m_ZNear; // DAT_0067dc9c
        m_Camera.m_ZFar = sceneCamera->m_ZFar;   // DAT_0067dca0
        m_Camera.SetFovY(WINDOW_FOV_Y);                  // FUN_0040fa10
        Win3DSetViewport(AsCamera(&m_Camera), g_StaticControlCpp, 0x13d); // FUN_00422610
        Win3DApplyCameraPerspective(AsCamera(&m_Camera));             // FUN_00422910
        viewCamera = &m_Camera;
    }

    // The mesh pass.
    if (m_NoMeshRender == 0)
    {
        SetHolderTint(&m_MeshHolder, mesh);
        if (m_NoZEnable != 0)
        {
            Win3DEnable(0xb71); // FUN_00421dd0
            if (m_ZClear != 0)
            {
                // Drawn straight through IRenderer2 +0x1c with a scaled identity (flags 0x30).
                IRenderPipeline* const pipe = DALib::g_Pipeline;
                pipe->SetRenderState(D3DRS_ZFUNC, 8);
                pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
                float scaled[12];
                SetIdentityTransform(scaled);
                StaticMathEngine()->Scale(*reinterpret_cast<Matrix*>(scaled),
                                          *reinterpret_cast<Matrix const*>(scaled), scale);
                DALib::g_Renderer->RenderInstance(viewCamera, m_MeshHolder.m_EngineInstance, 1.0f, DRAW_ROTATE_OFFSET | DRAW_CONJUGATE,
                                       reinterpret_cast<Transform const*>(scaled), nullptr);
            }
            else
            {
                m_MeshHolder.SubmitWin3DEngineInstance(viewCamera, 1, scale, 0); // FUN_0059efa0
            }
        }
        else
        {
            Win3DDisable(0xb71); // FUN_00421ed0
            m_MeshHolder.SubmitWin3DEngineInstance(viewCamera, 0, scale, 0);
        }
    }

    // The wire pass.
    Win3DDisable(0xb71);
    if (m_NoWireRender == 0)
    {
        if (m_NoZEnable != 0)
        {
            SubmitWin3DTintedEngineInstanceWrapped(viewCamera, m_MeshHolder.m_EngineInstance, 1, wire,
                                                   0, scale, 0); // FUN_00434630
        }
        else
        {
            SubmitWin3DOutlinedEngineInstance(viewCamera, m_MeshHolder.m_EngineInstance, 1, wire,
                                              scale, 0); // FUN_00434670
        }
    }

    // The Win3D camera, the saved viewport and the instance's place restored.
    if (m_RenderToWindow != 0)
    {
        Win3DApplyCamera(AsCamera(Win3DGetCamera())); // FUN_00422950(&DAT_0067dbf8)
        Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2],
                             savedViewport[3], g_StaticControlCpp, 0x185); // FUN_00421620
        m_MeshHolder.SetPosition(&placed);
    }
    Win3DDisable(0xb71);
    PostDraw();
}

bool CNNStaticControl::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_00588fe0 (RET 4): a left-button event is taken; the parent (as a WinControl) hears
    // 0x1b for a double click, 0x1a otherwise (release included).
    if (event->button != WIN3D_MOUSE_LEFT)
        return false;
    if (parent == nullptr)
        return true;
    CWinControl* const parentControl = parent->AsWinControl();
    if (parentControl == nullptr)
        return true;
    int const msg = (event->action == WIN3D_MOUSE_DOUBLE_CLICK) ? 0x1b : 0x1a;
    parentControl->SetProperty(msg, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    return true;
}

void CNNStaticControl::ShowToolTip()
{
    // FUN_005897d0: ButtonControl's FUN_0055bde0 without the command, then FUN_004be370.
    ToolTipHoverInfo info;
    info.m_IDsAlt = 0;
    info.m_IDs = -1;
    info.m_AuxField = 0;
    info.m_Live = 0;
    info.m_IDs = m_ToolTipIDs;
    info.m_IDsAlt = m_ToolTipIDs;
    if (HasInstance(this))
    {
        Transform xform;
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.m_EngineInstance);
        info.m_WorldPos[0] = xform.translation.x;
        info.m_WorldPos[1] = xform.translation.y;
        info.m_WorldPos[2] = xform.translation.z;
    }
    else
    {
        info.m_WorldPos[0] = m_Position.x + m_Offset.x;
        info.m_WorldPos[1] = m_Offset.y + m_Position.y;
        info.m_WorldPos[2] = m_Offset.z + m_Position.z;
    }
    info.m_HalfExtents[0] = m_HalfExtents.x;
    info.m_HalfExtents[1] = m_HalfExtents.y;
    info.m_HalfExtents[2] = m_HalfExtents.z;
    info.m_Live = 1;
    NNToolTipFeedHover(&info);
}

intptr_t CNNStaticControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00589050 (RET 0xc).
    switch (msg)
    {
    case WIN_PROP_LIT:
        Field_0x347 = (a != 0) ? 1 : 0;
        return 0;
    case STATIC_PROP_SET_ROLL:
        // Roll (+0x32c): the instance turned back and forth on columns 0/1; the new angle is
        // also the start roll (+0x340).
        if (HasInstance(this))
            TurnInstanceAngle(this, 0, 1, m_CurRoll, BitCast<float>(a));
        m_CurRoll = BitCast<float>(a);
        m_StartYpr.z = BitCast<float>(a);
        return 0;
    case STATIC_PROP_GET_ROLL:
        return BitCast<intptr_t>(m_CurRoll);
    case STATIC_PROP_SET_PITCH:
        // Pitch (+0x330) on columns 1/2; also the start pitch (+0x33c).
        if (HasInstance(this))
            TurnInstanceAngle(this, 1, 2, m_CurPitch, BitCast<float>(a));
        m_CurPitch = BitCast<float>(a);
        m_StartYpr.y = BitCast<float>(a);
        return 0;
    case STATIC_PROP_GET_PITCH:
        return BitCast<intptr_t>(m_CurPitch);
    case STATIC_PROP_SET_YAW:
        // Yaw (+0x334) on columns 2/0; also the start yaw (+0x338).
        if (HasInstance(this))
            TurnInstanceAngle(this, 2, 0, m_CurYaw, BitCast<float>(a));
        m_CurYaw = BitCast<float>(a);
        m_StartYpr.x = BitCast<float>(a);
        return 0;
    case STATIC_PROP_GET_YAW:
        return BitCast<intptr_t>(m_CurYaw);
    case STATIC_PROP_SET_INSTANCE:
    {
        // A new engine instance handed in.
        m_MeshHolder.ReleaseWithAnim();
        m_MeshHolder.m_EngineInstance = a;
        m_StartYpr = {0.0f, 0.0f, 0.0f};
        m_CurRoll = 0.0f;
        m_CurPitch = 0.0f;
        m_CurYaw = 0.0f;
        if (HasInstance(this))
            PlaceInstanceAtOffset(this);
        return 0;
    }
    case STATIC_PROP_COLOURS:
        m_UseColours = 1;
        memcpy(m_MeshColour, reinterpret_cast<void const*>(a), sizeof(m_MeshColour));
        memcpy(m_WireColour, reinterpret_cast<void const*>(b), sizeof(m_WireColour));
        return 0;
    case WIN_PROP_RENDER_FLAGS:
        // Two flags per word: A = (no_mesh_render, no_wire_render), B = (no_z_enable,
        // no_coloring), low word first.
        m_NoMeshRender = ((a & 0xffff) != 0) ? 1 : 0;
        m_NoWireRender = ((a >> 16) != 0) ? 1 : 0;
        m_NoZEnable = ((b & 0xffff) != 0) ? 1 : 0;
        m_NoColoring = ((b >> 16) != 0) ? 1 : 0;
        return 0;
    case STATIC_PROP_ENABLE_ROTATION:
    {
        m_EnableRotation = (a == 1) ? 1 : 0;
        if (m_EnableRotation != 0)
            return 0;
        Matrix const identity = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        SetOrientation(&identity); // slot 7
        return 0;
    }
    case STATIC_PROP_FORCE_RADIUS:
        // A widened as unsigned.
        m_ForceRadius = (float)(unsigned long long)(unsigned)a;
        return 0;
    default:
        return CWinControl::SetProperty(msg, a, b); // FUN_005a13c0
    }
}

void CNNStaticControl::Init(char const* newMeshPath, Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, unsigned char newNoZEnable,
                           unsigned char newZClear, unsigned char newNoMeshRender,
                           unsigned char newNoWireRender, unsigned char newNoColoring,
                           unsigned char newRenderToWindow, unsigned char newNoClearRender,
                           int newForceRadius, int newRotationSpeed,
                           unsigned char newEnableRotation, Vector const* newStartYpr)
{
    // FUN_00588540 (RET 0x3c).
    if (newMeshPath != nullptr)
        SetMesh(newMeshPath, 0); // slot 38
    m_HalfExtents = *newHalfExtents;
    m_Offset = *newOffset;
    if (HasInstance(this))
        PlaceInstanceAtOffset(this);

    if (hardpoint != nullptr)
    {
        // Filled from this control's parent's hardpoint; the answer is +0x328.
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(m_AttachOrientation);
        m_AttachPosition = {0.0f, 0.0f, 0.0f};
        if (parent != nullptr)
        {
            CWinControl* const parentControl = parent->AsWinControl();
            if (parentControl != nullptr)
                m_Attached = parentControl->GetHardpointTransform(hardpoint, &m_AttachXform) ? 1
                                                                                               : 0;
        }
    }

    m_NoZEnable = newNoZEnable;
    m_ForceRadius = (float)newForceRadius;
    m_ZClear = newZClear;
    m_NoMeshRender = newNoMeshRender;
    m_RotationSpeed = (float)newRotationSpeed;
    m_NoWireRender = newNoWireRender;
    m_NoColoring = newNoColoring;
    m_RenderToWindow = newRenderToWindow;
    m_NoClearRender = newNoClearRender;
    m_EnableRotation = newEnableRotation;
    m_StartYpr = *newStartYpr;
    m_CurYaw = m_StartYpr.x;
    m_CurPitch = m_StartYpr.y;
    m_CurRoll = m_StartYpr.z;
}
