// CUITextEdit: creation of the PAGE_*.txt edit field. Declared in UITextEdit.h.
//
// Retail: freelancer.exe, class UITextEdit.

#include "UITextEdit.h"

#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUITextEdit::CUITextEdit()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
    // The original writes no field of its own here; here both start at zero.
}

// Retail: 0x0059cf50
CUITextEdit::~CUITextEdit()
{
}

// Retail: 0x0059a410
bool CUITextEdit::Create(CWin3D* newParent, void* data)
{
    // CRichTextWin's Create called directly.
    bool const result = CRichTextWin::Create(newParent, nullptr);
    ClearText();
    SetText(L"TextEdit", nullptr);

    if (data != nullptr)
    {
        UIPayloadText const* const payload = static_cast<UIPayloadText const*>(data);
        m_LocalWidth = payload->Right;
        m_NormWidth = payload->Right;
        m_LocalHeight = payload->Bottom;
        m_NormHeight = payload->Bottom;
        // As in the original, the caption pointer is not tested.
        ClearText();
        SetText(payload->CaptionUTF16, nullptr);
    }

    SetEditable(false);
    return result;
}

CWinfactory<CUITextEdit> g_UITextEditFactory("UITextEdit");
