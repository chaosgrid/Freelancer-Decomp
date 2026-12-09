// UIRichTextWin: the PAGE_*.txt rich text widget's destructor and creation. Declared in
// UIRichTextWin.h.
//
// Retail: freelancer.exe, class UIRichTextWin.

#include "UIRichTextWin.h"

#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIRichTextWin::CUIRichTextWin()
{
    // Inlined into FUN_0059cbd0.
}

// Retail: 0x0059bf80
CUIRichTextWin::~CUIRichTextWin()
{
}

bool CUIRichTextWin::Create(CWin3D* newParent, void* data)
{
    // FUN_0059bfa0 (RET 8): RichTextWin's Create without a payload, then the page payload's
    // size into +0x330 / +0x334.
    bool const created = CRichTextWin::Create(newParent, nullptr);
    if (created && data != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(data);
        m_NormWidth = bounds->Right;
        m_NormHeight = bounds->Bottom;
    }
    return created;
}

// DAT_0067da68.
CWinfactory<CUIRichTextWin> g_UIRichTextWinFactory("UIRichTextWin");
