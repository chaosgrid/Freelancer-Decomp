// UIStaticText: creation, transform and drawing of the PAGE_*.txt caption widget. Declared in
// ui_static_text.h.
//
// Retail: freelancer.exe, class UIStaticText.

#include "Interface/UIPage/ui_static_text.h"

#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

CUIStaticText::CUIStaticText()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
    // Inlined into FUN_0059c3d0. Retail leaves +0xec / +0xf0 to Create.
}

CUIStaticText::~CUIStaticText()
{
    // FUN_0059cda0.
}

bool CUIStaticText::Create(CWin3D* newParent, void* payload)
{
    // FUN_00599ac0 (RET 8).
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    InitTextDefaults();

    m_Flags = (unsigned char)(m_Flags & ~WIN3D_ACTIVE);
    m_Width = 0.1f;
    m_Height = 0.1f;
    m_DrawBackground = 0;
    SetText(L"StaticText");

    if (payload == nullptr)
        return true;

    UIPayloadText const* textPayload = static_cast<UIPayloadText const*>(payload);
    m_LocalWidth = textPayload->right;
    m_Width = textPayload->right;
    m_LocalHeight = textPayload->bottom;
    m_Height = textPayload->bottom;
    SetText(textPayload->captionUTF16);
    m_BackgroundColor = 0xff000000;
    return true;
}

void CUIStaticText::SetTransform(Transform const* newXform)
{
    // LAB_00599b70 (RET 4). Unlike the other UI* widgets, the projection's matrix is the
    // argument block itself, not this+0x3c.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&newXform->rotation, newXform->translation.z, m_LocalWidth, m_LocalHeight,
                          &m_Width, &m_Height);
}

void CUIStaticText::Draw()
{
    // 0x00599ce0: the layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // DAT_0067dbc4 is set, then TextWin's Draw (a tail jump to 0x005a1d40).
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&m_Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CTextWin::Draw();
}

// DAT_0067db70.
CWinfactory<CUIStaticText> g_UIStaticTextFactory("UIStaticText");
