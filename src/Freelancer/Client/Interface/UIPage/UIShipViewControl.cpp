// CUIShipViewControl: creation and transform of the PAGE_*.page ship preview widget. Declared
// in UIShipViewControl.h.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#include "UIShipViewControl.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

#include "X86Math/X86Math.h"

// Constants local to this file.
namespace
{
    // The rect and wire RGBA Create sets; both tables hold the same four floats and nothing
    // writes them.
    float const g_UIShipViewRectColor[4] = {0.529411972f, 0.764706016f, 0.874509990f, 0.486274987f};
    float const g_UIShipViewWireColor[4] = {0.529411972f, 0.764706016f, 0.874509990f, 0.486274987f};
} // namespace

CUIShipViewControl::CUIShipViewControl()
{
    // The original leaves m_HalfExtent unset until Create; here it starts at 0.
    m_HalfExtent = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0059bff0
CUIShipViewControl::~CUIShipViewControl()
{
}

// Retail: 0x0059c010
bool CUIShipViewControl::Create(CWin3D* newParent, void* payload)
{
    // CShipViewControl's Create with no INI reader.
    bool const created = CShipViewControl::Create(newParent, nullptr);
    if (!created)
        return created;

    if (payload != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(payload);
        m_HalfExtent.z = 0.0f;
        m_HalfExtent.x = bounds->Right * 0.5f;
        m_HalfExtent.y = bounds->Bottom * -0.5f;
    }

    Vector vector;
    vector = {0.0f, 0.0f, 30.0f};
    SetRotSpeed(&vector);
    vector = {0.0f, 270.0f, 0.0f};
    SetObjectYpr(&vector);
    vector = {0.0f, 0.0f, 0.0f};
    SetAttachPosition(&vector);
    SetShowRect(false);
    SetShowWireframe(true);
    SetRectColor(g_UIShipViewRectColor);
    SetWireColor(g_UIShipViewWireColor);
    return created;
}

// Retail: 0x0059c100
void CUIShipViewControl::SetTransform(Transform const* newXform)
{
    // The half extent turned by the rotation is the view size; that plus
    // the translation (each sum rounded to float) is the box's corner, the position.
    Transform const block = *newXform;
    float const translation[3] = {newXform->translation.x, newXform->translation.y,
                                  newXform->translation.z};

    Vector turned;
    Vector source;
    source = m_HalfExtent;
    UIWidgetMathEngine()->TransformMatrix(turned, newXform->rotation, source);

    Vector corner;
    corner.x = turned.x + translation[0];
    corner.y = turned.y + translation[1];
    corner.z = turned.z + translation[2];
    float const viewExtent[3] = {turned.x, turned.y, turned.z};

    SetOrientation(&block.rotation);
    SetPosition(&corner);
    SetViewSize(viewExtent);
}

CWinfactory<CUIShipViewControl> g_UIShipViewControlFactory("UIShipViewControl");
