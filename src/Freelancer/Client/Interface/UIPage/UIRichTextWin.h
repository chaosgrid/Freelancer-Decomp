// CUIRichTextWin: the PAGE_*.txt rich text widget, a CRichTextWin with no fields of its own.
//
// Retail: freelancer.exe, class UIRichTextWin.

#pragma once

#include "Interface/Controls/RichDisplay.h"

class CUIRichTextWin : public CRichTextWin
{
public:
    CUIRichTextWin();
    ~CUIRichTextWin() override;

    // data is a UIPayloadBounds*.
    bool Create(CWin3D* newParent, void* data) override;
};
