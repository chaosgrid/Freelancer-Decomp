// CUIRichTextWin: the PAGE_*.txt rich text widget's destructor and creation. Declared in
// UIRichTextWin.h.
//
// Retail: freelancer.exe, class UIRichTextWin.

#include "UIRichTextWin.h"

#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIRichTextWin::CUIRichTextWin()
{
}

// Retail: 0x0059bf80
CUIRichTextWin::~CUIRichTextWin()
{
}

// Retail: 0x0059bfa0
bool CUIRichTextWin::Create(CWin3D* newParent, void* data)
{
    // CRichTextWin's Create without a payload, then the page payload's size into m_NormWidth /
    // m_NormHeight.
    bool const created = CRichTextWin::Create(newParent, nullptr);
    if (created && data != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(data);
        m_NormWidth = bounds->Right;
        m_NormHeight = bounds->Bottom;
    }
    return created;
}

CWinfactory<CUIRichTextWin> g_UIRichTextWinFactory("UIRichTextWin");
