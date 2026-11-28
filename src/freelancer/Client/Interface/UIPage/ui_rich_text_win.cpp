// UIRichTextWin: the PAGE_*.txt rich text widget's destructor and creation. Declared in
// ui_rich_text_win.h.
//
// Retail: freelancer.exe, class UIRichTextWin.

#include "Interface/UIPage/ui_rich_text_win.h"

#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

UiRichTextWin::UiRichTextWin()
{
    // Inlined into FUN_0059cbd0.
}

UiRichTextWin::~UiRichTextWin()
{
    // FUN_0059bf80.
}

bool UiRichTextWin::Create(Win3D* NewParent, void* Data)
{
    // FUN_0059bfa0 (RET 8): RichTextWin's Create without a payload, then the page payload's
    // size into +0x330 / +0x334.
    bool const bCreated = RichTextWin::Create(NewParent, nullptr);
    if (bCreated && Data != nullptr)
    {
        FUiPayloadBounds const* const Bounds = static_cast<FUiPayloadBounds const*>(Data);
        NormWidth = Bounds->Right;
        NormHeight = Bounds->Bottom;
    }
    return bCreated;
}

// DAT_0067da68.
WINFACTORY<UiRichTextWin> G_UIRichTextWinFactory("UIRichTextWin");
