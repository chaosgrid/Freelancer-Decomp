// CUITextMsgButton: the PAGE_*.txt text button, a CRichTextWin with a caption and mouse
// handling.
//
// Retail: freelancer.exe, class UITextMsgButton.

#pragma once

#include "Interface/Controls/RichDisplay.h"

#include <stddef.h>

class CUITextMsgButton : public CRichTextWin
{
public:
    CUITextMsgButton();
    ~CUITextMsgButton() override;

    // Places the style mesh, then the base SetPosition.
    void SetPosition(Vector const* newPosition) override;
    // Keeps the style mesh upright.
    void SetOrientation(Matrix const* newOrientation) override;
    // data is a UIPayloadTextMsgButton*.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    // An interactive button plays the rollover sound.
    void MouseEnter(Vector const* ray) override;
    // A click sends WIN_MSG_COMMAND (m_MessageArg) to the parent.
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Rebuild the content from the caption and text lists.
    void ApplyCaptionLayout();

    void SetInteractive(unsigned char value) { m_Interactive = value; }
    RenderDisplayList const& GetTextBodyList() const { return m_TextBodyList; }
    RenderDisplayList& GetTextBodyList() { return m_TextBodyList; }

private:
    unsigned char m_Interactive;            // Create writes 1
    float m_LocalWidth;
    float m_LocalHeight;
    int m_MessageArg;
    RenderDisplayList m_CaptionBodyList;
    RenderDisplayList m_TextBodyList;
    TextRenderAttributes m_CaptionAttrs;
    // The original has a dword here, the upper half of an 8-byte caption attribute
    // record; nothing writes or reads it.

private:
    CUITextMsgButton(CUITextMsgButton const&) = delete;
    CUITextMsgButton& operator=(CUITextMsgButton const&) = delete;
};
