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

    // FUN_005987a0 -- the handle's release.
    ~UITableRow()
    {
    }

    unsigned char Hoverable;  // +0x00 -- Update only hovers rows with this set
    unsigned char Selectable; // +0x01 -- MouseEvent selects only rows with this set
    UIFastTableRefPtr Payload; // +0x04
};

class CUITable : public CWin3D
{
public:
    // FUN_00597cd0
    CUITable();
    // FUN_00597ed0 (scalar deleting FUN_00597eb0)
    ~CUITable() override;

    // slot 4 LAB_00599160
    bool HitTest(Vector const* ray) override;
    // slot 5 LAB_00598850
    void SetPosition(Vector const* newPosition) override;
    // slot 8 LAB_005987e0
    void SetTransform(Transform const* newXform) override;
    // slot 9 LAB_00598490 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_005988c0
    void Update() override;
    // slot 13 FUN_00598c40
    void Draw() override;
    // slot 19 LAB_00599090 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // FUN_00597ff0 (RET 8) -- move column edge Index (1..count-1) to X, clamped between its
    // neighbours; false for edge 0 or an index out of range.
    bool SetColumnEdge(unsigned index, float x);
    // FUN_00598100 (RET 8) -- the same for row edge Index and Y.
    bool SetRowEdge(unsigned index, float y);
    // FUN_00598210 (RET 0x10) -- place and size the cells of rows [RowStart, RowStart + RowCount)
    // and columns [ColStart, ColStart + ColCount); a zero count means "to the end".
    void Layout(unsigned rowStart, unsigned rowCount, unsigned colStart, unsigned colCount);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    float m_Width;                          // +0x07c -- payload [0]
    float m_Height;                         // +0x080 -- payload [1]
    std::vector<CBaseRichTextWin*> m_Cells;  // +0x084
    std::vector<float> m_RowEdges;          // +0x094
    std::vector<float> m_ColumnEdges;       // +0x0a4
    std::vector<UITableRow> m_Rows;        // +0x0b4
    // The original has a byte here (+0x0c4) that the constructor sets to 1; nothing reads it.
    unsigned char m_Selected;              // +0x0d0
    unsigned m_SelectedRow;                 // +0x0d4
    unsigned char m_Hovered;               // +0x0d8
    unsigned m_HoveredRow;                  // +0x0dc
    unsigned char m_FrameRGBA[4];           // +0x0e0
    unsigned char m_SelectedRGBA[4];        // +0x0e4
    unsigned char m_HoveredRGBA[4];         // +0x0e8
    float m_GrabDistance;                   // +0x0ec -- 0.004f
    unsigned char m_ColumnsResizable;      // +0x0f0 -- ctor 1, nothing clears it
    unsigned char m_RowsResizable;         // +0x0f1 -- ctor 1, nothing clears it
    Transform m_InverseTransform;           // +0x0f4 -- inverse of the +0x3c transform
    HCURSOR m_RowResizeCursor;              // +0x124 -- IDC_SIZENS
    HCURSOR m_ColumnResizeCursor;           // +0x128 -- IDC_SIZEWE
    HCURSOR m_DefaultCursor;                // +0x12c -- the cursor at construction
    unsigned char m_DragArmed;             // +0x130
    unsigned char m_Dragging;              // +0x131
    unsigned char m_DragColumn;            // +0x132
    unsigned m_DragEdge;                    // +0x134
    float m_DragOffset;                     // +0x138

private:
    // The mouse ray scaled onto the table's z plane, then taken into table space.
    Vector RayToLocal(Vector const* ray) const;
    // Draw's highlight quad for row Row.
    void DrawRowQuad(unsigned char const* rgba, unsigned row) const;

    CUITable(CUITable const&) = delete;
    CUITable& operator=(CUITable const&) = delete;
};
