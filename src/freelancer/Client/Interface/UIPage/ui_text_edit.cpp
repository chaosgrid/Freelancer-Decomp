// UITextEdit: creation of the PAGE_*.txt edit field. Declared in ui_text_edit.h.
//
// Retail: freelancer.exe, class UITextEdit.

#include "Interface/UIPage/ui_text_edit.h"

#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

UiTextEdit::UiTextEdit()
    : LocalWidth(0.0f)
    , LocalHeight(0.0f)
{
    // Inlined into FUN_0059c6f0; retail writes no field of its own here.
}

UiTextEdit::~UiTextEdit()
{
    // FUN_0059cf50.
}

bool UiTextEdit::Create(Win3D* NewParent, void* Data)
{
    // FUN_0059a410 (RET 8): RichTextWin's Create called directly.
    bool const bResult = RichTextWin::Create(NewParent, nullptr);
    ClearText();
    SetText(L"TextEdit", nullptr);

    if (Data != nullptr)
    {
        FUiPayloadText const* const Payload = static_cast<FUiPayloadText const*>(Data);
        LocalWidth = Payload->Right;
        NormWidth = Payload->Right;
        LocalHeight = Payload->Bottom;
        NormHeight = Payload->Bottom;
        // Retail does not test the caption pointer.
        ClearText();
        SetText(Payload->CaptionUtf16, nullptr);
    }

    SetEditable(false);
    return bResult;
}

// DAT_0067db18.
WINFACTORY<UiTextEdit> G_UITextEditFactory("UITextEdit");
