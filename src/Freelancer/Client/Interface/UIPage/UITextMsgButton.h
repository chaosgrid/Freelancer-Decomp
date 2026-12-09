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
    // FUN_0059ce50
    ~CUITextMsgButton() override;

    // slot 5 LAB_00599eb0 (RET 4) -- places the style mesh, then the base SetPosition.
    void SetPosition(Vector const* newPosition) override;
    // slot 7 LAB_00599e00 (RET 4) -- keeps the style mesh upright.
    void SetOrientation(Matrix const* newOrientation) override;
    // slot 9 FUN_00599f60 (RET 8); Data is an UIPayloadTextMsgButton*.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 LAB_0059a260
    void Draw() override;
    // slot 15 LAB_0059a240 (RET 4) -- an interactive button plays the rollover sound.
    void MouseEnter(Vector const* ray) override;
    // slot 19 LAB_0059a3d0 (RET 4) -- a click sends 0x3004 (m_MessageArg) to the parent.
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // FUN_0059a110 -- rebuild the content from the caption and text lists.
    void ApplyCaptionLayout();

    void SetInteractive(unsigned char value) { m_Interactive = value; }
    RenderDisplayList const& GetTextBodyList() const { return m_TextBodyList; }
    RenderDisplayList& GetTextBodyList() { return m_TextBodyList; }

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned char m_Interactive;            // +0x498 -- Create writes 1
    float m_LocalWidth;                      // +0x49c
    float m_LocalHeight;                     // +0x4a0
    int m_MessageArg;                        // +0x4a4
    RenderDisplayList m_CaptionBodyList;     // +0x4a8
    RenderDisplayList m_TextBodyList;        // +0x4b4
    TextRenderAttributes m_CaptionAttrs;     // +0x4c0
    // The original has a dword here (+0x4c4), the upper half of an 8-byte caption attribute
    // record; nothing writes or reads it.

private:
    CUITextMsgButton(CUITextMsgButton const&) = delete;
    CUITextMsgButton& operator=(CUITextMsgButton const&) = delete;
};
