// UITextEdit: creation of the PAGE_*.txt edit field. Declared in ui_text_edit.h.
//
// Retail: freelancer.exe, class UITextEdit.

#include "Interface/UIPage/ui_text_edit.h"

#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

CUITextEdit::CUITextEdit()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
    // Inlined into FUN_0059c6f0; retail writes no field of its own here.
}

CUITextEdit::~CUITextEdit()
{
    // FUN_0059cf50.
}

bool CUITextEdit::Create(CWin3D* newParent, void* data)
{
    // FUN_0059a410 (RET 8): RichTextWin's Create called directly.
    bool const result = CRichTextWin::Create(newParent, nullptr);
    ClearText();
    SetText(L"TextEdit", nullptr);

    if (data != nullptr)
    {
        UIPayloadText const* const payload = static_cast<UIPayloadText const*>(data);
        m_LocalWidth = payload->right;
        m_NormWidth = payload->right;
        m_LocalHeight = payload->bottom;
        m_NormHeight = payload->bottom;
        // Retail does not test the caption pointer.
        ClearText();
        SetText(payload->captionUTF16, nullptr);
    }

    SetEditable(false);
    return result;
}

// DAT_0067db18.
CWinfactory<CUITextEdit> g_UITextEditFactory("UITextEdit");
