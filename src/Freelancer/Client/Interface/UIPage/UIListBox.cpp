// UIListBox: the PAGE_*.txt list widget's creation, transform and drawing. Declared in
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
    // Inlined into FUN_0059c810. +0x8b0 / +0x8b4 are left unset by retail; the port zeroes them.
}

// Retail: 0x0059ce00
CUIListBox::~CUIListBox()
{
}

bool CUIListBox::Create(CWin3D* newParent, void* payload)
{
    // FUN_0059a490 (RET 8): ListBox's Create inlined, then the payload's width / height into
    // both the unprojected and the projected extent.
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

void CUIListBox::SetTransform(Transform const* newXform)
{
    // LAB_0059a530 (RET 4): then the shared extent projection (DAT_0067dbc0) with the new Z.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&Placement.rotation, newXform->translation.z, m_LocalWidth, m_LocalHeight, &Width,
                          &Height);
}

void CUIListBox::Draw()
{
    // 0x0059a6a0: the layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // DAT_0067dbc4 is set, then ListBox's Draw (a tail jump to 0x005a2360).
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CUIListBoxBase::Draw();
}

// DAT_0067daec.
CWinfactory<CUIListBox> g_UIListBoxFactory("UIListBox");
