// CUIListBox: the PAGE_*.txt list widget's creation, transform and drawing. Declared in
// UIListBox.h.
//
// Retail: freelancer.exe, class UIListBox.

#include "UIListBox.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIListBox::CUIListBox()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
    // The original leaves m_LocalWidth and m_LocalHeight unset; here they start at zero.
}

// Retail: 0x0059ce00
CUIListBox::~CUIListBox()
{
}

// Retail: 0x0059a490
bool CUIListBox::Create(CWin3D* newParent, void* payload)
{
    // CUIListBoxBase's Create steps, then the payload's width / height into both the
    // unprojected and the projected extent.
    SelectedIndex = -1;
    HoverIndex = -1;
    HighlightIndex = -1;
    ItemCount = 0;
    VisibleRows = 0x10;
    FirstVisible = 0;
    DrawFrame = 1;
    DrawRowRules = 0;
    Selectable = 1;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    if (payload == nullptr)
        return true;

    UIPayloadBounds const* desc = static_cast<UIPayloadBounds const*>(payload);
    m_LocalWidth = desc->Right;
    Width = desc->Right;
    m_LocalHeight = desc->Bottom;
    Height = desc->Bottom;
    return true;
}

// Retail: 0x0059a530
void CUIListBox::SetTransform(Transform const* newXform)
{
    // Then the shared extent projection with the new z.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&Placement.rotation, newXform->translation.z, m_LocalWidth, m_LocalHeight, &Width,
                          &Height);
}

// Retail: 0x0059a6a0
void CUIListBox::Draw()
{
    // The layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // g_UIPageLayoutFrames is set, then CUIListBoxBase's Draw.
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CUIListBoxBase::Draw();
}

CWinfactory<CUIListBox> g_UIListBoxFactory("UIListBox");
