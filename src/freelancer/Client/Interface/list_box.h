// ListBox: a Win3D drawing up to 0x100 single-line Font::String rows with a bevelled frame and
// optional row rules. Base of UIListBox; also embedded twice in NN_LoadSave.
// RTTI .?AUListBox@@ : Win3D.
//
// Retail: freelancer.exe, class ListBox.

#pragma once

// vftable 0x005e5f9c (28 slots): Win3D's with the overrides below; slot 0 is FUN_005a20e0
// (scalar deleting dtor).
//
// Size 0x8b0, settled by NN_LoadSave: its two ListBoxes sit at +0x5dc and +0xe98 with a Vector
// written between them at +0xe8c (0x5dc + 0x8b0 = 0xe8c). The two floats UIListBox keeps at
// +0x8b0 / +0x8b4 are its own (UIListBox allocates 0x8b8; see ui_list_box.h).

#include "Common/Fonts/font_string.h"
#include "Interface/win3d.h"

#include <stddef.h>

// Base of UIListBox (0x005e5cb4).
class CUIListBoxBase : public CWin3D  // retail: ListBox
{
public:
    // FUN_005a2100
    CUIListBoxBase();
    // FUN_005a1fe0
    ~CUIListBoxBase() override;

    // slot 4 FUN_005a26a0
    bool HitTest(Vector const* ray) override;
    // slot 9 LAB_005a2070
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_005a2230
    void Update() override;
    // slot 13 LAB_005a2360
    void Draw() override;
    // slot 14 LAB_0059c8b0
    void MouseOver(Vector const* ray) override;
    // slot 19 FUN_005a2710
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // FUN_005a1eb0 (thiscall, RET 8) -- replace the text of an existing row.
    bool SetItemText(int index, wchar_t const* text);
    // FUN_005a1f20 (thiscall, RET 4) -- the data word of a row, 0 when out of range.
    int GetItemData(int index);
    // FUN_005a1f50 (thiscall, RET 8) -- append a row; its index, or -1 when full.
    int AddItem(wchar_t const* text, int data);

    int m_HoverIndex;                         // +0x07c -- -1 = none, rebuilt by Update from the cursor
    // +0x080 -- drawn with the pulse colour; ListBox never sets it (NN_LoadSave copies the
    // hovered row into it).
    int m_HighlightIndex;
    IFont* m_Font;                            // +0x084 -- "ListText"
    float m_TextScale;                        // +0x088 -- 0.002f
    int m_ItemData[0x100];                    // +0x08c -- never initialised by the ctor
    CFontStringChild* m_Items[0x100];          // +0x48c -- created on demand
    int m_FirstVisible;                       // +0x88c
    float m_Timer890;                         // +0x890 -- Update adds the frame time; MouseOver
    float m_Timer894;                         // +0x894 -- sets both to 10.0f; no reader seen
    float m_Width;                            // +0x898 -- world units
    float m_Height;                           // +0x89c
    unsigned char m_DrawFrame;               // +0x8a0
    unsigned char m_DrawRowRules;            // +0x8a1
    unsigned char m_Selectable;              // +0x8a2
    unsigned char Pad8a3;                   // +0x8a3
    int m_ItemCount;                          // +0x8a4
    int m_VisibleRows;                        // +0x8a8
    int m_SelectedIndex;                      // +0x8ac

private:
    // The shared body of SetItemText / AddItem.
    void SetRowText(int index, wchar_t const* text);

    CUIListBoxBase(CUIListBoxBase const&) = delete;
    CUIListBoxBase& operator=(CUIListBoxBase const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CUIListBoxBase) == 0x8b0,
              "NN_LoadSave embeds ListBoxes at +0x5dc and +0xe98 with a Vector at +0xe8c");
static_assert(offsetof(CUIListBoxBase, m_HoverIndex) == 0x7c, "CUIListBoxBase +0x7c");
static_assert(offsetof(CUIListBoxBase, m_Font) == 0x84, "CUIListBoxBase +0x84 font");
static_assert(offsetof(CUIListBoxBase, m_ItemData) == 0x8c, "CUIListBoxBase +0x8c item data");
static_assert(offsetof(CUIListBoxBase, m_Items) == 0x48c, "CUIListBoxBase +0x48c rows");
static_assert(offsetof(CUIListBoxBase, m_FirstVisible) == 0x88c, "CUIListBoxBase +0x88c");
static_assert(offsetof(CUIListBoxBase, m_Width) == 0x898, "CUIListBoxBase +0x898");
static_assert(offsetof(CUIListBoxBase, m_DrawFrame) == 0x8a0, "CUIListBoxBase +0x8a0");
static_assert(offsetof(CUIListBoxBase, m_ItemCount) == 0x8a4, "CUIListBoxBase +0x8a4");
static_assert(offsetof(CUIListBoxBase, m_SelectedIndex) == 0x8ac, "CUIListBoxBase +0x8ac");

// DAT_0067dd54 and DAT_0067dd50: the frame's dark and light RGB bytes.
extern unsigned char g_ListBoxShadeRGBA[4];
extern unsigned char g_ListBoxLightRGBA[4];
