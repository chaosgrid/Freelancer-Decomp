// CUITable: the PAGE_*.txt grid widget. Row and column edges the mouse can drag, one optional
// CBaseRichTextWin per cell, a selectable row highlight and a line frame. The older sibling of
// CUIFastTable.
//
// Retail: freelancer.exe, class UITable.

#pragma once

#include "UIFastTable.h"
#include "Interface/Win3D.h"

#include <windows.h>

#include <vector>

class CBaseRichTextWin;

// One element of CUITable::m_Rows. As in the original, the copy constructor copies Selectable
// and the handle but not Hoverable, so an element built by copy (every element vector::resize
// adds, and every element moved by a reallocation) keeps whatever Hoverable byte the allocator
// returned.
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

    unsigned char Hoverable;  // Update only hovers rows with this set
    unsigned char Selectable; // MouseEvent selects only rows with this set
    UIFastTableRefPtr Payload;
};

// Cells are rows * columns, index columns * row + column; row edges are y, 0 at the top going
// negative; column edges x, 0 at the left.
class CUITable : public CWin3D
{
public:
    CUITable();
    ~CUITable() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Move column edge index (1..count-1) to x, clamped between its
    // neighbours; false for edge 0 or an index out of range.
    bool SetColumnEdge(unsigned index, float x);
    // The same for row edge index and y.
    bool SetRowEdge(unsigned index, float y);
    // Place and size the cells of rows [rowStart, rowStart + rowCount)
    // and columns [colStart, colStart + colCount); a zero count means "to the end".
    void Layout(unsigned rowStart, unsigned rowCount, unsigned colStart, unsigned colCount);

private:
    float m_Width;                          // the payload's Right
    float m_Height;                         // the payload's Bottom
    std::vector<CBaseRichTextWin*> m_Cells;
    std::vector<float> m_RowEdges;
    std::vector<float> m_ColumnEdges;
    std::vector<UITableRow> m_Rows;
    // The original has a byte here that the constructor sets to 1; nothing reads it.
    unsigned char m_Selected;
    unsigned m_SelectedRow;
    unsigned char m_Hovered;
    unsigned m_HoveredRow;
    unsigned char m_FrameRGBA[4];
    unsigned char m_SelectedRGBA[4];
    unsigned char m_HoveredRGBA[4];
    float m_GrabDistance;
    unsigned char m_ColumnsResizable;      // ctor 1, nothing clears it
    unsigned char m_RowsResizable;         // ctor 1, nothing clears it
    Transform m_InverseTransform;           // inverse of Placement
    HCURSOR m_RowResizeCursor;              // IDC_SIZENS
    HCURSOR m_ColumnResizeCursor;           // IDC_SIZEWE
    HCURSOR m_DefaultCursor;                // the cursor at construction
    unsigned char m_DragArmed;
    unsigned char m_Dragging;
    unsigned char m_DragColumn;
    unsigned m_DragEdge;
    float m_DragOffset;

private:
    // The mouse ray scaled onto the table's z plane, then taken into table space.
    Vector RayToLocal(Vector const* ray) const;
    // Draw's highlight quad for the given row.
    void DrawRowQuad(unsigned char const* rgba, unsigned row) const;

    CUITable(CUITable const&) = delete;
    CUITable& operator=(CUITable const&) = delete;
};
