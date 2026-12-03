// UIListBox: the PAGE_*.txt list widget. RTTI .?AUUIListBox@@ : ListBox : Win3D.
//
// Retail: freelancer.exe, class UIListBox.

#pragma once

// WINFACTORY<UIListBox> DAT_0067daec (static init LAB_0059c270); Create FUN_0059c810
// (operator new(0x8b8)). UIListBox has no constructor body of its own. ListBox is 0x8b0 bytes
// (UIListBoxBase.h), so the two floats at +0x8b0 / +0x8b4 -- written only by Create and read only by
// SetTransform -- are UIListBox's; retail's ctor leaves them unset.
//
// vftable 0x005e5cb4 overrides ListBox's slots 0 (FUN_0059ce00), 8, 9 and 13. Slot 13
// (0x0059a6a0) draws the layout frame while DAT_0067dbc4 is set (never in retail), then
// ListBox::Draw.

#include "Interface/Controls/UIListBoxBase.h"

class CUIListBox : public CUIListBoxBase
{
public:
    CUIListBox();
    ~CUIListBox() override;

    // slot 8 (+0x20) -- LAB_0059a530.
    void SetTransform(Transform const* newXform) override;
    // slot 9 (+0x24) -- FUN_0059a490.
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 13 (+0x34) -- 0x0059a6a0.
    void Draw() override;

    float GetWidth() const { return m_Width; }
    float GetHeight() const { return m_Height; }

    float m_LocalWidth;                       // +0x8b0 -- unprojected width (slot 9 payload)
    float m_LocalHeight;                      // +0x8b4 -- unprojected height (slot 9 payload)

private:
    CUIListBox(CUIListBox const&) = delete;
    CUIListBox& operator=(CUIListBox const&) = delete;
};

static_assert(sizeof(CUIListBox) == 0x8b8, "FUN_0059c810 allocates 0x8b8");
static_assert(offsetof(CUIListBox, m_LocalWidth) == 0x8b0, "UIListBox +0x8b0");
