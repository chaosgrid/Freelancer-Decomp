// UIStaticText: the PAGE_*.txt caption widget, a TextWin.
//
// Retail: freelancer.exe, class UIStaticText.

#pragma once

// RTTI .?AUUIStaticText@@ : StaticText : TextWin : Win3D. StaticText has no vftable of its own
// (nothing but UIStaticText derives from it), so the port hangs CUIStaticText directly on
// TextWin. vftable 0x005e5a64 overrides TextWin's slots
// 0 (FUN_0059cda0), 8, 9 and 13; slot 13 (0x00599ce0) draws the layout frame while DAT_0067dbc4
// is set (never in retail), then TextWin's Draw.
// Size 0xf4 (WINFACTORY<UIStaticText> Create FUN_0059c3d0). Own fields: +0xec / +0xf0.

#include "Interface/Controls/TextWin.h"

#include <stddef.h>

class CUIStaticText : public CTextWin
{
public:
    CUIStaticText();
    ~CUIStaticText() override;

    // slot 8 (+0x20) -- LAB_00599b70.
    void SetTransform(Transform const* newXform) override;
    // slot 9 (+0x24) -- FUN_00599ac0; args (Parent, UIPayloadText*). Always returns true.
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 13 (+0x34) -- 0x00599ce0.
    void Draw() override;

    float m_LocalWidth;             // +0xec -- payload +0x00
    float m_LocalHeight;              // +0xf0 -- payload +0x04
};

static_assert(sizeof(CUIStaticText) == 0xf4, "retail UIStaticText is 0xf4 bytes");
static_assert(offsetof(CUIStaticText, m_LocalWidth) == 0xec, "UIStaticText +0xec");
static_assert(offsetof(CUIStaticText, m_LocalHeight) == 0xf0, "UIStaticText +0xf0");
