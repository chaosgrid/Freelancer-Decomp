// CUITextEdit: the PAGE_*.txt edit field, a CRichTextEditWin.
//
// Retail: freelancer.exe, class UITextEdit.

#pragma once

#include "Interface/Controls/RichDisplay.h"

class CUITextEdit : public CRichTextEditWin
{
public:
    CUITextEdit();
    ~CUITextEdit() override;

    // data is a UIPayloadText*.
    bool Create(CWin3D* newParent, void* data) override;

private:
    float m_LocalWidth;      // the payload's Right (also in m_NormWidth)
    float m_LocalHeight;     // the payload's Bottom (also in m_NormHeight)
};
