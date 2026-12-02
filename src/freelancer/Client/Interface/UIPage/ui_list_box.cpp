// UIListBox: the PAGE_*.txt list widget's creation, transform and drawing. Declared in
// ui_list_box.h.
//
// Retail: freelancer.exe, class UIListBox.

#include "Interface/UIPage/ui_list_box.h"

#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

CUIListBox::CUIListBox()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
    // Inlined into FUN_0059c810. +0x8b0 / +0x8b4 are left unset by retail; the port zeroes them.
}

CUIListBox::~CUIListBox()
{
    // FUN_0059ce00.
}

bool CUIListBox::Create(CWin3D* newParent, void* payload)
{
    // FUN_0059a490 (RET 8): ListBox's Create inlined, then the payload's width / height into
    // both the unprojected and the projected extent.
    m_SelectedIndex = -1;
    m_HoverIndex = -1;
    m_HighlightIndex = -1;
    m_ItemCount = 0;
    m_VisibleRows = 0x10;
    m_FirstVisible = 0;
    m_DrawFrame = 1;
    m_DrawRowRules = 0;
    m_Selectable = 1;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    if (payload == nullptr)
        return true;

    UIPayloadBounds const* desc = static_cast<UIPayloadBounds const*>(payload);
    m_LocalWidth = desc->right;
    m_Width = desc->right;
    m_LocalHeight = desc->bottom;
    m_Height = desc->bottom;
    return true;
}

void CUIListBox::SetTransform(Transform const* newXform)
{
    // LAB_0059a530 (RET 4): then the shared extent projection (DAT_0067dbc0) with the new Z.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&m_Orientation, newXform->translation.z, m_LocalWidth, m_LocalHeight, &m_Width,
                          &m_Height);
}

void CUIListBox::Draw()
{
    // 0x0059a6a0: the layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // DAT_0067dbc4 is set, then ListBox's Draw (a tail jump to 0x005a2360).
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&m_Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CUIListBoxBase::Draw();
}

// DAT_0067daec.
CWinfactory<CUIListBox> g_UIListBoxFactory("UIListBox");
