// UIWinObject: creation, transform and drawing of the PAGE_*.txt mesh widget. Declared in
// ui_win_object.h.
//
// Retail: freelancer.exe, class UIWinObject.

#include "Interface/UIPage/ui_win_object.h"

#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

#include "X86Math/X86Math.h"

#include <string.h>

CUIWinObject::CUIWinObject()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_Depth(0.0f)
{
    // Inlined into FUN_0059c940: +0xb8 an identity transform. Retail leaves +0xac..+0xb4 and
    // +0xe8..+0xfc unwritten.
    TransformSetIdentity(m_PageBlock);

    for (int index = 0; index < 3; ++index)
    {
        m_Origin[index] = 0.0f;
        m_Corner[index] = 0.0f;
    }
}

CUIWinObject::~CUIWinObject()
{
    // FUN_0059cf70.
}

void CUIWinObject::SetPosition(Vector const* newPosition)
{
    // LAB_0059ab10 (RET 4).
    CWinObject::SetPosition(newPosition);
    m_MeshHolder.Update();
}

void CUIWinObject::SetTransform(Transform const* newXform)
{
    // LAB_0059a900 (RET 4).
    Transform const& block = *newXform;

    // Keep the page placement at +0xb8.
    m_PageBlock = *newXform;

    Vector const translation = block.translation;

    // The half extent rotated by the block, plus the block translation.
    Vector halfExtent;
    halfExtent.x = m_Width * 0.5f;
    halfExtent.y = m_Height * -0.5f;
    halfExtent.z = 0.0f;
    Vector rotated;
    UIWidgetMathEngine()->TransformMatrix(rotated, block.rotation, halfExtent);
    Vector center;
    center.x = rotated.x + translation.x;
    center.y = rotated.y + translation.y;
    center.z = rotated.z + translation.z;

    // x87: the quotient stays double for both products.
    double const scale = (double)m_Depth / (double)translation.z;
    Vector position;
    position.x = (float)((double)center.x * scale);
    position.y = (float)((double)center.y * scale);
    position.z = m_Depth;

    Vector zero;
    zero = {0.0f, 0.0f, 0.0f};
    Vector originOut;
    UIWidgetMathEngine()->TransformXform(originOut, block, zero);
    m_Origin[0] = originOut.x;
    m_Origin[1] = originOut.y;
    m_Origin[2] = originOut.z;

    Vector cornerIn;
    cornerIn = {m_Width, -m_Height, 0.0f};
    Vector cornerOut;
    UIWidgetMathEngine()->TransformXform(cornerOut, block, cornerIn);
    m_Corner[0] = cornerOut.x;
    m_Corner[1] = cornerOut.y;
    m_Corner[2] = cornerOut.z;

    // Both through the vftable, so SetPosition is this class's override.
    Matrix identity;
    MatrixSetIdentity(identity);
    SetOrientation(&identity);
    SetPosition(&position);
}

bool CUIWinObject::Create(CWin3D* newParent, void* payload)
{
    // FUN_0059a760 (RET 8).
    if (payload == nullptr)
        return false;

    UIPayloadWinObject const* objPayload = static_cast<UIPayloadWinObject const*>(payload);
    m_Width = objPayload->right;
    m_Height = objPayload->bottom;
    m_Depth = objPayload->extraFloat;

    // Retail goes through a std::string copy; the loader always stores a non-null path.
    char const* meshPath = objPayload->extraName;

    if (!m_MeshHolder.LoadFromPath(meshPath, 0, false))
        return false;

    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

void CUIWinObject::Draw()
{
    // 0x0059ab50: while DAT_0067dbc4 is set, the layout frame from the page corners SetTransform
    // keeps, through a model of identity rotation and translation (0, 0, Origin_[2]); then
    // WinObject's Draw (0x0059f120). Retail fills the model before its gate test.
    if (g_UIPageLayoutFrames != 0)
    {
        Transform model;
        MatrixSetIdentity(model.rotation);
        model.translation = {0.0f, 0.0f, m_Origin[2]};
        // x87: (Corner.x - Origin.x) + Origin.x and Origin.y - (Origin.y - Corner.y), each
        // stored once as a float (0x0059abd9..0x0059ac0a).
        float const right = (float)(
            ((double)m_Corner[0] - (double)m_Origin[0]) +
            (double)m_Origin[0]);
        float const bottom = (float)(
            (double)m_Origin[1] -
            ((double)m_Origin[1] - (double)m_Corner[1]));
        UIPageDrawLayoutFrame(&model, m_Origin[0], m_Origin[1], right, bottom);
    }
    CWinObject::Draw();
}

// DAT_0067dac0.
CWinfactory<CUIWinObject> g_UIWinObjectFactory("UIWinObject");
