// UITextMsgButton: the PAGE_*.txt text button, a RichTextWin with a caption and mouse
// handling. RTTI .?AUUITextMsgButton@@ : RichTextWin.
//
// Retail: freelancer.exe, class UITextMsgButton.

#pragma once

// WINFACTORY<UITextMsgButton> DAT_0067db44; Create FUN_0059c580 (operator new(0x4c8)).
// vftable 0x005e5af4 (+0x7c face 0x005e5ae4) overrides RichTextWin's slots 0 (FUN_0059cdc0),
// 5, 7, 9, 13, 15 and 19. Fields past RichTextWin's 0x498 as below; size 0x4c8.

#include "Interface/rich_text_win.h"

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

    unsigned char m_Interactive;            // +0x498 -- Create writes 1
    unsigned char Pad499[3];               // +0x499
    float m_LocalWidth;                      // +0x49c
    float m_LocalHeight;                     // +0x4a0
    int m_MessageArg;                        // +0x4a4
    RenderDisplayList m_CaptionBodyList;     // +0x4a8
    RenderDisplayList m_TextBodyList;        // +0x4b4
    TextRenderAttributes m_CaptionAttrs;     // +0x4c0
    unsigned m_Field4c4;                     // +0x4c4 -- the upper half of retail's 8-byte m_CaptionAttrs; never read or
                                           // written

private:
    CUITextMsgButton(CUITextMsgButton const&) = delete;
    CUITextMsgButton& operator=(CUITextMsgButton const&) = delete;
};

static_assert(sizeof(CUITextMsgButton) == 0x4c8, "FUN_0059c580 allocates 0x4c8");
static_assert(offsetof(CUITextMsgButton, m_Interactive) == 0x498, "UITextMsgButton +0x498");
static_assert(offsetof(CUITextMsgButton, m_MessageArg) == 0x4a4, "UITextMsgButton +0x4a4");
static_assert(offsetof(CUITextMsgButton, m_CaptionBodyList) == 0x4a8, "UITextMsgButton +0x4a8");
static_assert(offsetof(CUITextMsgButton, m_TextBodyList) == 0x4b4, "UITextMsgButton +0x4b4");
static_assert(offsetof(CUITextMsgButton, m_CaptionAttrs) == 0x4c0, "UITextMsgButton +0x4c0");
