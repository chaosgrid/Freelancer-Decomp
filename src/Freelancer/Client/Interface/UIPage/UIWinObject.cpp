// CUIWinObject: creation, transform and drawing of the PAGE_*.txt mesh widget. Declared in
// UIWinObject.h.
//
// Retail: freelancer.exe, class UIWinObject.

#include "UIWinObject.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

#include "X86Math/X86Math.h"

#include <string.h>

CUIWinObject::CUIWinObject()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_Depth(0.0f)
{
    // m_PageBlock starts as the identity. The original leaves the other members unwritten;
    // here they start at zero.
    TransformSetIdentity(m_PageBlock);

    for (int index = 0; index < 3; ++index)
    {
        m_Origin[index] = 0.0f;
        m_Corner[index] = 0.0f;
    }
}

// Retail: 0x0059cf70
CUIWinObject::~CUIWinObject()
{
}

// Retail: 0x0059ab10
void CUIWinObject::SetPosition(Vector const* newPosition)
{
    CWinObject::SetPosition(newPosition);
    m_MeshHolder.Update();
}

// Retail: 0x0059a900
void CUIWinObject::SetTransform(Transform const* newXform)
{
    Transform const& block = *newXform;

    // Keep the page placement in m_PageBlock.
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

    // Both are virtual calls, so SetPosition is this class's override.
    Matrix identity;
    MatrixSetIdentity(identity);
    SetOrientation(&identity);
    SetPosition(&position);
}

// Retail: 0x0059a760
bool CUIWinObject::Create(CWin3D* newParent, void* payload)
{
    if (payload == nullptr)
        return false;

    UIPayloadWinObject const* objPayload = static_cast<UIPayloadWinObject const*>(payload);
    m_Width = objPayload->Right;
    m_Height = objPayload->Bottom;
    m_Depth = objPayload->ExtraFloat;

    // Retail goes through a std::string copy; the loader always stores a non-null path.
    char const* meshPath = objPayload->ExtraName;

    if (!m_MeshHolder.LoadFromPath(meshPath, 0, false))
        return false;

    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

// Retail: 0x0059ab50
void CUIWinObject::Draw()
{
    // While g_UIPageLayoutFrames is set, the layout frame from the page corners SetTransform
    // keeps, through a model of identity rotation and translation (0, 0, m_Origin[2]); then
    // CWinObject's Draw.
    if (g_UIPageLayoutFrames != 0)
    {
        Transform model;
        MatrixSetIdentity(model.rotation);
        model.translation = {0.0f, 0.0f, m_Origin[2]};
        // x87: (m_Corner[0] - m_Origin[0]) + m_Origin[0] and m_Origin[1] - (m_Origin[1] -
        // m_Corner[1]), each rounded to float once.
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

CWinfactory<CUIWinObject> g_UIWinObjectFactory("UIWinObject");
