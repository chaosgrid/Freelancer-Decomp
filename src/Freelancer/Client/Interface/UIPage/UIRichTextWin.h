// UIRichTextWin: the PAGE_*.txt rich text widget, a RichTextWin with no fields of its own.
//
// Retail: freelancer.exe, class UIRichTextWin.

#pragma once

// RTTI .?AUUIRichTextWin@@ : RichTextWin : BaseRichTextWin : WinControl : Win3D.
// vftable 0x005e58d4 (48 slots) + IDataViewOwner face 0x005e58c8 at +0x7c.
// Overrides RichTextWin's slots 0 (FUN_0059bf60) and 9. WINFACTORY<UIRichTextWin> DAT_0067da68,
// Create FUN_0059cbd0 (operator new(0x498)). No fields of its own.

#include "Interface/Controls/RichDisplay.h"

class CUIRichTextWin : public CRichTextWin
{
public:
    CUIRichTextWin();
    // FUN_0059bf80
    ~CUIRichTextWin() override;

    // slot 9 (+0x24) -- FUN_0059bfa0 (RET 8); Data is an UIPayloadBounds*.
    bool Create(CWin3D* newParent, void* data) override;
};

static_assert(sizeof(CUIRichTextWin) == 0x498, "FUN_0059cbd0 allocates 0x498");
