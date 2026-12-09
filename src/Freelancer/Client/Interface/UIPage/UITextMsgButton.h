// UITextMsgButton: the PAGE_*.txt text button, a RichTextWin with a caption and mouse
// handling. RTTI .?AUUITextMsgButton@@ : RichTextWin.
//
// Retail: freelancer.exe, class UITextMsgButton.

#pragma once

// WINFACTORY<UITextMsgButton> DAT_0067db44; Create FUN_0059c580 (operator new(0x4c8)).
// vftable 0x005e5af4 (+0x7c face 0x005e5ae4) overrides RichTextWin's slots 0 (FUN_0059cdc0),
// 5, 7, 9, 13, 15 and 19. Fields past RichTextWin's 0x498 as below; size 0x4c8.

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
    // Data is an UIPayloadTextMsgButton*.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    // An interactive button plays the rollover sound.
    void MouseEnter(Vector const* ray) override;
    // A click sends 0x3004 (m_MessageArg) to the parent.
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Rebuild the content from the caption and text lists.
    void ApplyCaptionLayout();

    void SetInteractive(unsigned char value) { m_Interactive = value; }
    RenderDisplayList const& GetTextBodyList() const { return m_TextBodyList; }
    RenderDisplayList& GetTextBodyList() { return m_TextBodyList; }

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned char m_Interactive;            // +0x498 -- Create writes 1
    float m_LocalWidth;
    float m_LocalHeight;
    int m_MessageArg;
    RenderDisplayList m_CaptionBodyList;
    RenderDisplayList m_TextBodyList;
    TextRenderAttributes m_CaptionAttrs;
    // The original has a dword here (+0x4c4), the upper half of an 8-byte caption attribute
    // record; nothing writes or reads it.

private:
    CUITextMsgButton(CUITextMsgButton const&) = delete;
    CUITextMsgButton& operator=(CUITextMsgButton const&) = delete;
};
