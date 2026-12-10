// CUIListBoxBase: a CWin3D drawing up to 0x100 single-line FontString rows with a bevelled frame
// and optional row rules. Base of CUIListBox; also embedded twice in CNNLoadSave.
//
// Retail: freelancer.exe, class ListBox.

#pragma once

#include "Common/Fonts/FontString.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CUIListBoxBase : public CWin3D  // retail: ListBox
{
public:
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


    int HoverIndex;                         // -1 = none, rebuilt by Update from the cursor
    // Drawn with the pulse colour; this class never sets it (CNNLoadSave copies the hovered row
    // into it).
    int HighlightIndex;

    IFont* Font;                            // "ListText"
    float TextScale;
    int ItemData[0x100];                    // never initialised by the constructor
    CFontStringChild* Items[0x100];          // created on demand

    int FirstVisible;

    // The original has two floats here that the constructor zeroes, Update() advances by the
    // frame time and MouseOver() sets to 10.0f; nothing else reads them.

    float Width;                            // world units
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

// The frame's dark and light RGB bytes.
extern unsigned char g_ListBoxShadeRGBA[4];
extern unsigned char g_ListBoxLightRGBA[4];
