// UIWinDeform: building, posing, camera and drawing of the PAGE_*.page character preview.
// Declared in UIWinDeform.h.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#include "UIWinDeform.h"
#include "Render/IRenderPipeline.h"

#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Space/SceneObjDraw.h"
#include "UIPage.h"
#include "UIPageDesc.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Reputation.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <stdio.h>
#include <string.h>

// Constants local to this file.
namespace
{
// .rdata 0x005e5874.
char const g_UIWinCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\UIWin.cpp";
} // namespace

CUIWinDeform::CUIWinDeform()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_PoseZ(-5.0f)
    , m_PoseHeight(-1.0f)
{
    // FUN_0059aca0.
    m_Camera.Construct();

    // The preview camera takes the Win3D scene camera's viewport, near / far and half
    // horizontal fov.
    CSpaceCamera* const scene = Win3DGetCamera();
    m_Camera.SetViewport(scene->GetStoredViewport());
    m_Camera.SetNearFar(scene->GetStoredZNear(), scene->GetStoredZFar());
    m_Camera.SetHalfFovX(scene->GetStoredHalfFovXDeg());
}

CUIWinDeform::~CUIWinDeform()
{
    // FUN_0059ae60.
    if (m_Body.GetDeformable() != nullptr)
        m_Body.Reset();
}

void CUIWinDeform::SetPosition(Vector const* newPosition)
{
    // LAB_0059bb40 (RET 4).
    m_Placement.translation = *newPosition;

    if (m_Body.GetDeformable() == nullptr)
        return;
    PoseBody();
}

void CUIWinDeform::SetTransform(Transform const* newXform)
{
    // LAB_0059b8f0 (RET 4).
    Transform local;
    local = *newXform;

    // The widget's centre offset, turned by the incoming rotation.
    Vector halfExtent;
    halfExtent.x = m_Width * 0.5f;
    halfExtent.y = m_Height * -0.5f;
    halfExtent.z = 0.0f;

    Vector rotated;
    UIWidgetMathEngine()->TransformMatrix(rotated,
                                          newXform->rotation,
                                          halfExtent);

    local.translation.x = rotated.x + newXform->translation.x;
    local.translation.y = rotated.y + newXform->translation.y;
    local.translation.z = rotated.z + newXform->translation.z;

    // Virtual calls, so this class's SetPosition poses the body.
    SetOrientation(&local.rotation);
    SetPosition(&local.translation);

    // The top-left and bottom-right corners through the new orientation + position (+0x3c).
    Transform const& xform = m_Placement;
    Vector corner;
    corner.x = m_Width * -0.5f;
    corner.y = m_Height * 0.5f;
    corner.z = 0.0f;
    Vector topLeft;
    UIWidgetMathEngine()->TransformXform(topLeft, xform, corner);

    corner.x = m_Width * 0.5f;
    corner.y = m_Height * -0.5f;
    corner.z = 0.0f;
    Vector bottomRight;
    UIWidgetMathEngine()->TransformXform(bottomRight, xform, corner);

    // Both corners projected by the Win3D scene camera; the results are not tested.
    ICamera* const scene = AsCamera(Win3DGetCamera());
    float x1;
    float y1;
    float z1;
    scene->Project(&x1, &y1, &z1, &topLeft);
    float x2;
    float y2;
    float z2;
    scene->Project(&x2, &y2, &z2, &bottomRight);

    // Truncated into {left, top, right, bottom}: the preview camera's viewport.
    int rect[4];
    rect[0] = (int)x1;
    rect[1] = (int)y1;
    rect[2] = (int)x2;
    rect[3] = (int)y2;
    m_Camera.SetViewportEx(rect, 1);
}

bool CUIWinDeform::Create(CWin3D* newParent, void* payload)
{
    // LAB_0059b8a0 (RET 8). Win3D's Create inlined.
    CWin3D::Create(newParent, payload);

    if (payload != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(payload);
        m_Width = bounds->Right;
        m_Height = bounds->Bottom;
    }
    return true;
}

void CUIWinDeform::Update()
{
    // LAB_0059bc30. Win3D's Update inlined.
    CWin3D::Update();

    if (m_Body.GetDeformable() == nullptr)
        return;

    // The frame time is kept as a float; the test is on the double (unordered -> out).
    double const frameTime = GetClientFrameTimeCapped();
    float remaining = (float)frameTime;
    if (!(frameTime > 0.0))
        return;

    for (;;)
    {
        // The step is 0.2f when Remaining >= 0.2f or unordered.
        float const step = (remaining < 0.2f) ? remaining : 0.2f;

        // FUN_004cba60 inlined.
        m_Body.Advance(step);

        // Loop while the unrounded difference is > 0.
        double const left = (double)remaining - (double)step;
        remaining = (float)left;
        if (!(left > 0.0))
            break;
    }
}

void CUIWinDeform::Draw()
{
    // LAB_0059bda0. While DAT_0067dbc4 is set, the layout frame centred on the placement,
    // (-Width / 2, Height / 2)..(Width / 2, -Height / 2).
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&m_Placement, m_Width * -0.5f, m_Height * 0.5f, m_Width * 0.5f,
                              m_Height * -0.5f);

    if (m_Body.GetDeformable() != nullptr)
    {
        int zeros[4] = {0, 0, 0, 0};
        // Retail does not initialize Draw's out-parameter.
        int outLOD = 0;

        Win3DApplyCamera(AsCamera(&m_Camera));
        Win3DSetViewport(AsCamera(&m_Camera), g_UIWinCpp, 0x29f);

        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        DALib::g_Deform->SetLOD(m_Body.GetDeformable(), 0.0f, zeros);
        DALib::g_Deform->Draw(m_Body.GetDeformable(), &m_Camera, zeros, nullptr, &outLOD, 0);

        // The scene camera back.
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
        Win3DSetViewport(AsCamera(Win3DGetCamera()), g_UIWinCpp, 0x2ad);
    }

    CWin3D::Draw();
}

void CUIWinDeform::SetCostume(char const* name)
{
    // FUN_0059b020 (thiscall, RET 4).
    if (m_Body.GetDeformable() != nullptr)
        m_Body.Reset();

    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    if (descs == nullptr)
        return;
    CostumeEntry const* const found = descs->FindCostume(name);
    if (found == nullptr || found->ID == 0)
        return;

    Costume local;
    local.PartIDs[0] = 0;
    local.PartIDs[1] = 0;
    local.PartIDs[2] = 0;
    local.PartIDs[3] = 0;
    local.AccessoryCount = 0;
    descs->GetCostume((int)found->ID, local);

    if (!m_Body.Build(local))
    {
        char message[0x2000];
        _snprintf(message, sizeof(message), "Failed to create costume \"%s\".\n", name);
        message[sizeof(message) - 1] = '\0';
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_UIWinCpp, 0x210, message);
        return;
    }

    if (m_Body.GetDeformable() == nullptr)
        return;
    PoseBody();
}

void CUIWinDeform::PoseBody()
{
    Matrix rotation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    HUDMatrixRotationY(&rotation, 3.14159274f);
    HUDMatrixRotateRows12(&rotation, 0.0f);
    HUDMatrixRotateRows01(&rotation, 0.0f);

    if (m_Body.GetDeformable() != nullptr)
        DALib::g_Deform->SetHeight(m_Body.GetDeformable(), m_PoseHeight);

    Vector pose = {0.0f, 0.0f, m_PoseZ};
    DALib::g_Deform->SetPosePos(m_Body.GetDeformable(), &pose);

    DALib::g_Deform->SetPoseOri(m_Body.GetDeformable(), &rotation);
}

// DAT_0067da94.
CWinfactory<CUIWinDeform> g_UIWinDeformFactory("UIWinDeform");
