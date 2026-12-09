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
// +0x8b0 / +0x8b4 are its own (UIListBox allocates 0x8b8; see UIListBox.h).

#include "Common/Fonts/FontString.h"
#include "Interface/Win3D.h"

#include <stddef.h>

// Base of UIListBox (0x005e5cb4).
class CUIListBoxBase : public CWin3D  // retail: ListBox
{
public:
    // FUN_005a2100
    CUIListBoxBase();
    ~CUIListBoxBase() override;

    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseOver(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Replace the text of an existing row.
    bool SetItemText(int index, wchar_t const* text);
    // The data word of a row, 0 when out of range.
    int GetItemData(int index);
    // Append a row; its index, or -1 when full.
    int AddItem(wchar_t const* text, int data);


    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    int HoverIndex;                         // +0x07c -- -1 = none, rebuilt by Update from the cursor
    // +0x080 -- drawn with the pulse colour; ListBox never sets it (NN_LoadSave copies the
    // hovered row into it).
    int HighlightIndex;

    IFont* Font;                            // +0x084 -- "ListText"
    float TextScale;
    int ItemData[0x100];                    // +0x08c -- never initialised by the ctor
    CFontStringChild* Items[0x100];          // +0x48c -- created on demand

    int FirstVisible;

    // The original has two floats here (+0x890, +0x894) that the constructor zeroes, Update()
    // advances by the frame time and MouseOver() sets to 10.0f; nothing else reads them.

    float Width;                            // +0x898 -- world units
    float Height;
    unsigned char DrawFrame;
    unsigned char DrawRowRules;
    unsigned char Selectable;
    int ItemCount;
    int VisibleRows;
    int SelectedIndex;

private:
    // The shared body of SetItemText / AddItem.
    void SetRowText(int index, wchar_t const* text);

    CUIListBoxBase(CUIListBoxBase const&) = delete;
    CUIListBoxBase& operator=(CUIListBoxBase const&) = delete;
};

// DAT_0067dd54 and DAT_0067dd50: the frame's dark and light RGB bytes.
extern unsigned char g_ListBoxShadeRGBA[4];
extern unsigned char g_ListBoxLightRGBA[4];
