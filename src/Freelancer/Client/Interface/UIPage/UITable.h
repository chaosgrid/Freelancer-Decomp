// UITable: the PAGE_*.txt grid widget. Row and column edges the mouse can drag, one optional
// BaseRichTextWin per cell, a selectable row highlight and a line frame. The older sibling of
// UIFastTable. RTTI .?AUUITable@@ : Win3D.
//
// Retail: freelancer.exe, class UITable.

#pragma once

// WINFACTORY<UITable> DAT_0067da00, Create FUN_005992c0 (operator new(0x13c)). vftable
// 0x005e5744 overrides Win3D's slots 0 (FUN_00597eb0), 4, 5, 8, 9, 11, 13 and 19.
//
// Retail layout is 0x13c; the port keeps the members (offsets below), not the VC6 vector
// layout. Cells are Rows * Columns, index Columns * Row + Col; row edges are y, 0 at the top
// going negative; column edges x, 0 at the left. +0x0c8 / +0x0cc are never written.

#include "UIFastTable.h"
#include "Interface/Win3D.h"

#include <windows.h>

#include <vector>

class CBaseRichTextWin;

// One +0x0b4 element (8 bytes). Retail quirk kept: the copy constructor (FUN_005999d0) copies
// byte 1 and the handle but NOT byte 0, so an element built by copy (every element
// vector::resize adds, and every element moved by a reallocation) keeps whatever byte 0 the
// allocator returned.
struct UITableRow
{
    // Create's prototype row: {1, 1, null}.
    UITableRow(unsigned char inHoverable, unsigned char inSelectable)
        : Hoverable(inHoverable)
        , Selectable(inSelectable)
    {
    }

    UITableRow(UITableRow const& other)
        : Selectable(other.Selectable)
        , Payload(other.Payload)
    {
        }

    // The handle's release.
    ~UITableRow()
    {
    }

    unsigned char Hoverable;  // +0x00 -- Update only hovers rows with this set
    unsigned char Selectable; // +0x01 -- MouseEvent selects only rows with this set
    UIFastTableRefPtr Payload;
};

class CUITable : public CWin3D
{
public:
    // FUN_00597cd0
    CUITable();
    // FUN_00597ed0 (scalar deleting FUN_00597eb0)
    ~CUITable() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Move column edge Index (1..count-1) to X, clamped between its
    // neighbours; false for edge 0 or an index out of range.
    bool SetColumnEdge(unsigned index, float x);
    // The same for row edge Index and Y.
    bool SetRowEdge(unsigned index, float y);
    // Place and size the cells of rows [RowStart, RowStart + RowCount)
    // and columns [ColStart, ColStart + ColCount); a zero count means "to the end".
    void Layout(unsigned rowStart, unsigned rowCount, unsigned colStart, unsigned colCount);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    float m_Width;                          // +0x07c -- payload [0]
    float m_Height;                         // +0x080 -- payload [1]
    std::vector<CBaseRichTextWin*> m_Cells;
    std::vector<float> m_RowEdges;
    std::vector<float> m_ColumnEdges;
    std::vector<UITableRow> m_Rows;
    // The original has a byte here (+0x0c4) that the constructor sets to 1; nothing reads it.
    unsigned char m_Selected;
    unsigned m_SelectedRow;
    unsigned char m_Hovered;
    unsigned m_HoveredRow;
    unsigned char m_FrameRGBA[4];
    unsigned char m_SelectedRGBA[4];
    unsigned char m_HoveredRGBA[4];
    float m_GrabDistance;
    unsigned char m_ColumnsResizable;      // +0x0f0 -- ctor 1, nothing clears it
    unsigned char m_RowsResizable;         // +0x0f1 -- ctor 1, nothing clears it
    Transform m_InverseTransform;           // +0x0f4 -- inverse of the +0x3c transform
    HCURSOR m_RowResizeCursor;              // +0x124 -- IDC_SIZENS
    HCURSOR m_ColumnResizeCursor;           // +0x128 -- IDC_SIZEWE
    HCURSOR m_DefaultCursor;                // +0x12c -- the cursor at construction
    unsigned char m_DragArmed;
    unsigned char m_Dragging;
    unsigned char m_DragColumn;
    unsigned m_DragEdge;
    float m_DragOffset;

private:
    // The mouse ray scaled onto the table's z plane, then taken into table space.
    Vector RayToLocal(Vector const* ray) const;
    // Draw's highlight quad for row Row.
    void DrawRowQuad(unsigned char const* rgba, unsigned row) const;

    CUITable(CUITable const&) = delete;
    CUITable& operator=(CUITable const&) = delete;
};
