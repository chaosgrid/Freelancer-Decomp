// UIRichTextWin: the PAGE_*.txt rich text widget's destructor and creation. Declared in
// ui_rich_text_win.h.
//
// Retail: freelancer.exe, class UIRichTextWin.

#include "Interface/UIPage/ui_rich_text_win.h"

#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

CUIRichTextWin::CUIRichTextWin()
{
    // Inlined into FUN_0059cbd0.
}

CUIRichTextWin::~CUIRichTextWin()
{
    // FUN_0059bf80.
}

bool CUIRichTextWin::Create(CWin3D* newParent, void* data)
{
    // FUN_0059bfa0 (RET 8): RichTextWin's Create without a payload, then the page payload's
    // size into +0x330 / +0x334.
    bool const created = CRichTextWin::Create(newParent, nullptr);
    if (created && data != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(data);
        m_NormWidth = bounds->right;
        m_NormHeight = bounds->bottom;
    }
    return created;
}

// DAT_0067da68.
CWinfactory<CUIRichTextWin> g_UIRichTextWinFactory("UIRichTextWin");
