// UIFastTable and UIScrollTable: a grid laid out on one rich-text surface, with draggable row
// and column edges, selectable and hoverable rows, and keyed tool tips; the scroll variant adds
// a scroll bar. RTTI .?AUUIFastTable@@ : BaseRichTextWin and .?AUUIScrollTable@@ : UIFastTable.
//
// Retail: freelancer.exe, Client\Interface\UIFastTable.cpp.

#pragma once

// A UIFastTable is ONE rich-text surface (the BaseRichTextWin image) laid out as a grid: every
// cell keeps a source RenderDisplayList, and Relayout (slot 45) lays each cell's list into the
// cell's pixel rectangle and chains all of them into the base class's m_LayoutList. Row and column
// edges are draggable, rows can be selected / hovered, and tool tips can be keyed per column, row
// or cell. UITable (UITable.h) is the older sibling built from one BaseRichTextWin per cell.
//
// Factories: WINFACTORY<UIFastTable> DAT_0067d924 (static init LAB_0058f940; Create
// FUN_0058fb30, operator new(0x578)) and WINFACTORY<UIScrollTable> DAT_0067d8f8 (static init
// LAB_0058f970; Create FUN_0058fc40, operator new(0x58c)).
//
// vftables: UIFastTable 0x005e511c overrides BaseRichTextWin's with the slots declared below
// (slot 0 FUN_0058c9e0 scalar deleting dtor); UIScrollTable 0x005e524c overrides slots 0
// (FUN_0058f4b0), 9 and 23, every other slot is UIFastTable's. The IDataViewOwner faces are
// UIFastTable 0x005e5110 and UIScrollTable 0x005e5240.
//
// Layout (after BaseRichTextWin's 0x488; the port keeps the members, not the VC6 containers):
//   +0x488 Width, +0x48c Height (payload [0], [1])
//   +0x490 vector<UIFastTableCell> (rows * columns, index columns * row + column)
//   +0x4a0 vector<float> row edges (y, 0 at the top, going negative)
//   +0x4b0 vector<float> column edges (x, 0 at the left)
//   +0x4c0 vector<UIFastTableRow> (one per row)
//   +0x4d0..+0x4d7 not touched by any UIFastTable function
//   +0x4d8 bSelected, +0x4dc selected row, +0x4e0 hovered column, +0x4e4 hovered row (the cell
//          under the mouse, -1 when none), +0x4e8 m_Hovered, +0x4ec hovered (highlighted) row
//   +0x4f0 frame RGBA (DAT_00615550), +0x4f4 selected-row RGBA (DAT_00615554), +0x4f8
//          hovered-row RGBA (DAT_00615558)
//   +0x4fc edge grab distance 0.004f, +0x500 m_ColumnsResizable, +0x501 m_RowsResizable
//   +0x504 inverse of the +0x3c transform (12 floats); +0x534..+0x53f not touched
//   +0x540 m_DragArmed, +0x541 m_Dragging, +0x542 m_DragColumn, +0x544 drag edge, +0x548 offset
//   +0x54c LayoutRichText's bool argument, +0x54d row lines, +0x54e column lines, +0x54f border,
//   +0x550..+0x553 border top / bottom / left / right, +0x554 row highlight quads
//   +0x558 header row count, +0x55c tool tip mode, +0x560 vector<UIFastTableTip>
//   +0x570 horizontal cell margin, +0x574 vertical cell margin (pixels)
//   size 0x578
// UIScrollTable adds +0x578 callback, +0x57c item count, +0x580 fixed rows, +0x584 callback
// context, +0x588 the vertical UIScroll; size 0x58c.

#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"

#include "X86Math/X86Math.h"

#include <vector>

class CUIScroll;

// Retail UIFastTable::RefCounter (RTTI .?AVRefCounter@UIFastTable@@). vftable 0x005cfd94 has one
// slot, the scalar deleting destructor LAB_00467ef0; the destructor body FUN_00467ee0 only
// restores the vftable. The constructor is always inlined.
class CUIFastTableRefCounter
{
public:
    CUIFastTableRefCounter()
        : m_RefCount(1)
    {
    }

    // slot 0 -- LAB_00467ef0 / FUN_00467ee0
    virtual ~CUIFastTableRefCounter();

    // Inlined in every pointer copy.
    void AddRef()
    {
        ++m_RefCount;
    }

    // FUN_00599980 (thiscall): if the count is non-zero decrement it; if it is then zero, set it
    // back to 1 and call vftable slot 0 with 1 (delete this) and return 0, else return the count.
    unsigned Release();

    unsigned m_RefCount; // +0x04

private:
    CUIFastTableRefCounter(CUIFastTableRefCounter const&) = delete;
    CUIFastTableRefCounter& operator=(CUIFastTableRefCounter const&) = delete;
};

// The one-pointer handle rows keep to a RefCounter. Retail has no class name for it in RTTI
// (it is not polymorphic); its members are the functions below.
class UIFastTableRefPtr
{
public:
    UIFastTableRefPtr()
        : m_Object(nullptr)
    {
    }

    // The pointer half of FUN_005999d0 / FUN_00590ab0: zero, then the inlined assignment (the
    // release of the just-zeroed pointer is dead), i.e. copy the pointer and AddRef it.
    UIFastTableRefPtr(UIFastTableRefPtr const& other);

    // FUN_00599a60 / the pointer half of FUN_005987a0 and FUN_0058e430 -- Reset().
    ~UIFastTableRefPtr();

    // FUN_00590400 (RET 4): release the held object first (the Release() body inline, then
    // pointer = 0), then take Other's pointer and AddRef it. No self-assignment test: assigning a
    // pointer to itself while it holds the last reference deletes the object first, as in retail.
    UIFastTableRefPtr& operator=(UIFastTableRefPtr const& other);

    // FUN_00575520 (RET 4) -- nothing when Raw is already held; otherwise the held object
    // released, Raw taken and AddRef'd when not null. Returns the held pointer. Callers: the
    // intro pages.
    CUIFastTableRefCounter* Assign(CUIFastTableRefCounter* raw);

    // FUN_00599a60 (thiscall): held object -> Release(), pointer = 0.
    void Reset();

    CUIFastTableRefCounter* m_Object; // +0x00
};

// One +0x490 element (0x1c bytes). Copy construction is FUN_005909c0 (two list copies and the
// byte), assignment FUN_00591150, destruction FUN_0058e360 (the +0x0c list first, then +0x00):
// exactly the implicit members over these three fields.
struct UIFastTableCell
{
    // Create's prototype cell.
    UIFastTableCell()
        : spanToEnd(0)
    {
    }

    RenderDisplayList source;   // +0x00 -- what the owner puts in the cell (GetCell / ClearCell)
    RenderDisplayList laid;     // +0x0c -- Relayout's output: a ClipNode, then the laid text
    unsigned char spanToEnd;   // +0x18 -- FUN_0058ce10; Relayout clips to the last column edge
};

// One +0x4c0 element (12 bytes).
struct UIFastTableRow
{
    // Create's prototype row.
    UIFastTableRow()
        : hoverable(1)
        , selectable(1)
        , rowLine(1)
        , groupID(0)
    {
    }

    // FUN_00590ab0 (construct-in-place): the three bytes and the handle are copied, GroupId is
    // NOT -- it is written 0. So every row a resize adds, and every row a reallocation moves,
    // starts with GroupId 0.
    UIFastTableRow(UIFastTableRow const& other)
        : hoverable(other.hoverable)
        , selectable(other.selectable)
        , rowLine(other.rowLine)
        , groupID(0)
        , payload(other.payload)
    {
    }

    // FUN_00590d10: the three bytes, GroupId, then the handle (FUN_00590400 inline).
    UIFastTableRow& operator=(UIFastTableRow const& other)
    {
        hoverable = other.hoverable;
        selectable = other.selectable;
        rowLine = other.rowLine;
        groupID = other.groupID;
        payload = other.payload;
        return *this;
    }

    // FUN_0058e430 -- the handle's release (Release() inline, pointer = 0).
    ~UIFastTableRow()
    {
    }

    unsigned char hoverable;  // +0x00 -- Update hovers only rows with this set
    unsigned char selectable; // +0x01 -- selection needs this and +0x00
    unsigned char rowLine;    // +0x02 -- Draw's row separator above this row (+0x54d)
    unsigned groupID;          // +0x04 -- Draw outlines the hovered row's run of equal ids
    UIFastTableRefPtr payload; // +0x08
};

// Retail FTableEdges: what GetEdges (FUN_0058d0f0) fills and SetEdges (FUN_0058d250) reads --
// the row edges at +0x00 and the column edges at +0x10 (two VC6 vector<float>).
struct RegKeyStack;

struct UIFastTableEdges
{
    // FUN_0058c370 (RET 4) -- the column edges as REG_BINARY "Columns" and the row edges as
    // "Rows" under Stack's top key (either skipped when its vector is empty). Always true.
    // Callers: PageCharacterSelect, PageServerSelect.
    bool SaveToRegistry(RegKeyStack* stack) const;
    // FUN_0058c470 (RET 4) -- read both values back when the second query returns the size the
    // first one reported (a failed query counts as size -1 both times); each vector is emptied,
    // resized to size / 4 and filled; size -1 leaves that vector unchanged (retail resizes it to
    // 0x3fffffff floats). Always true.
    bool LoadFromRegistry(RegKeyStack* stack);

    std::vector<float> m_Rows;    // +0x00
    std::vector<float> m_Cols;    // +0x10
};

// One +0x560 element: a ToolTip hover record (0x64 bytes, ToolTipHoverInfo.h) with the copy and
// teardown the vector instantiation gives it.
struct UIFastTableTip
{
    // SetTipMode's prototype (three copies): then ToolTipHoverInfo::Reset. Retail leaves +0x48..+0x5f
    // (WorldPos, m_HalfExtents) as stack garbage and every copy inherits it; the port zeroes them.
    UIFastTableTip();

    // FUN_00590b40 (construct-in-place): a deep copy of the caption, the Font::String copied
    // member by member (text deep-copied, child slots copied with an AddRef each), then the rest.
    UIFastTableTip(UIFastTableTip const& other);

    // FUN_00444ee0.
    ~UIFastTableTip();

    ToolTipHoverInfo info;

private:
    // Retail's assignment only runs when elements shift inside the vector; UIFastTable only ever
    // erases the whole vector and grows it from empty (SetTipMode), so no shift happens.
    UIFastTableTip& operator=(UIFastTableTip const&) = delete;
};

// CUIFastTable::m_TipMode (SetTipMode): what one tooltip record belongs to.
enum UITableTipMode
{
    TABLE_TIP_SINGLE = 0,   // the one m_HoverInfo of the control
    TABLE_TIP_COLUMN = 1,   // one record per column
    TABLE_TIP_ROW = 2,      // one per row
    TABLE_TIP_CELL = 3      // one per cell
};

class CUIFastTable : public CBaseRichTextWin
{
public:
    // FUN_0058c6e0
    CUIFastTable();
    // FUN_0058ca00 (scalar deleting FUN_0058c9e0)
    ~CUIFastTable() override;

    // slot 4 LAB_0058f3e0 (RET 4)
    bool HitTest(Vector const* ray) override;
    // slot 5 LAB_0058e510 (RET 4)
    void SetPosition(Vector const* newPosition) override;
    // slot 8 LAB_0058e470 (RET 4)
    void SetTransform(Transform const* newXform) override;
    // slot 9 FUN_0058e000 (RET 8); Data = UIPayloadTable {Width, Height, rows, columns}.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0058e5a0
    void Update() override;
    // slot 13 LAB_0058eb30
    void Draw() override;
    // slot 16 LAB_0058f210 (RET 4)
    void MouseLeave(Vector const* ray) override;
    // slot 19 LAB_0058f230 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 45 FUN_0058d9d0
    bool Relayout() override;
    // slot 46 LAB_0058d8f0 -- &+0x40c in tip mode 0, else null.
    ToolTipHoverInfo* GetToolTipHoverInfo() override;

    // FUN_0058cb70 (RET 4) -- +0x54e.
    void SetDrawColumnLines(bool draw);
    // FUN_0058cb80 (RET 0x10) -- +0x552 = Left, +0x553 = Right, +0x550 = Top, +0x551 = Bottom.
    void SetBorders(bool left, bool right, bool top, bool bottom);
    // FUN_0058cbb0 (RET 4) -- +0x558 = Rows when Rows < row count.
    void SetHeaderRows(unsigned rows);
    // FUN_0058cbe0 (RET 4) -- +0x554.
    void SetRowHighlights(bool quads);
    // FUN_0058cbf0 (RET 8) -- empty the cell's source list and dirty the layout.
    bool ClearCell(unsigned row, unsigned column);
    // FUN_0058cd00 (RET 0xc)
    bool GetCell(unsigned row, unsigned column, UIFastTableCell** outCell);
    // FUN_0058cdb0 (RET 8) -- dirty the layout when (Row, Column) is inside the grid.
    void InvalidateCell(unsigned row, unsigned column);
    // FUN_0058ce10 (RET 0xc) -- +0x18 of the cell.
    void SetCellSpanToEnd(unsigned row, unsigned column, bool span);
    // FUN_0058ceb0 (RET 8) -- move column edge Index (1..count-1) to X, clamped between its
    // neighbours; false for edge 0 or an index out of range.
    bool SetColumnEdge(unsigned index, float x);
    // FUN_0058cfb0 (RET 8) -- the same for row edge Index and Y.
    bool SetRowEdge(unsigned index, float y);
    // FUN_0058d0b0 (RET 4) -- &Rows[Row], or null out of range.
    UIFastTableRow* GetRow(unsigned row);
    // FUN_0058d0f0 (RET 4)
    void GetEdges(UIFastTableEdges* out);
    // FUN_0058d250 (RET 4) -- FDUMP notice and no change when the shape or the first column
    // edge differs.
    void SetEdges(UIFastTableEdges const* in);
    // FUN_0058d4a0
    void ClearSelection();
    // FUN_0058d4b0 (RET 4)
    bool SelectRow(unsigned row);
    // FUN_0058d540 (RET 4)
    bool GetSelectedRow(unsigned* outRow);
    // FUN_0058d560 (RET 4) -- +0x4f0.
    void SetFrameColor(unsigned long const* rgba);
    // FUN_0058d570 (RET 4) -- only while the current distance is not negative.
    void SetGrabDistance(float distance);
    // FUN_0058d590 (RET 8) -- +0x501 = bRows, +0x500 = bColumns.
    void SetResizable(bool rows, bool columns);
    // FUN_0058d5b0 (RET 8) -- +0x570 = X, +0x574 = Y.
    void SetCellMargins(int x, int y);
    // FUN_0058d5d0 (RET 4) -- +0x54c.
    void SetLayoutFlag(bool flag);
    // FUN_0058d5e0 (RET 4) -- 0 none (the base record), 1 per column, 2 per row, 3 per cell.
    void SetTipMode(int mode);
    // FUN_0058d910 (RET 4) -- mode 2 only.
    ToolTipHoverInfo* GetRowTip(unsigned row);
    // FUN_0058d960 (RET 8) -- mode 3 only.
    ToolTipHoverInfo* GetCellTip(unsigned row, unsigned column);

    std::vector<float> const& GetRowEdges() const { return m_RowEdges; }
    std::vector<float> const& GetColEdges() const { return m_ColEdges; }

private:
    float m_Width;                            // +0x488
    float m_Height;                           // +0x48c
    std::vector<UIFastTableCell> m_Cells;    // +0x490

protected:
    std::vector<float> m_RowEdges;            // +0x4a0

private:
    std::vector<float> m_ColEdges;            // +0x4b0
    std::vector<UIFastTableRow> m_Rows;      // +0x4c0
    unsigned char m_Selected;                // +0x4d8
    unsigned m_SelectedRow;                   // +0x4dc
    unsigned m_HoverColumn;                   // +0x4e0
    unsigned m_HoverRow;                      // +0x4e4
    unsigned char m_Hovered;                 // +0x4e8
    unsigned m_HoveredRow;                    // +0x4ec
    unsigned long m_FrameRGBA;                // +0x4f0
    unsigned long m_SelectedRGBA;             // +0x4f4
    unsigned long m_HoveredRGBA;              // +0x4f8
    float m_GrabDistance;                     // +0x4fc
    unsigned char m_ColumnsResizable;        // +0x500
    unsigned char m_RowsResizable;           // +0x501
    Transform m_InverseTransform;             // +0x504
    unsigned char m_DragArmed;               // +0x540
    unsigned char m_Dragging;                // +0x541
    unsigned char m_DragColumn;              // +0x542
    unsigned m_DragEdge;                      // +0x544
    float m_DragOffset;                       // +0x548
    unsigned char m_LayoutFlag;              // +0x54c
    unsigned char m_DrawRowLines;            // +0x54d
    unsigned char m_DrawColumnLines;         // +0x54e
    unsigned char m_DrawBorder;              // +0x54f
    unsigned char m_BorderTop;               // +0x550
    unsigned char m_BorderBottom;            // +0x551
    unsigned char m_BorderLeft;              // +0x552
    unsigned char m_BorderRight;             // +0x553
    unsigned char m_RowHighlights;           // +0x554
    unsigned m_HeaderRows;                    // +0x558
    int m_TipMode;                            // +0x55c
    std::vector<UIFastTableTip> m_Tips;      // +0x560
    int m_CellMarginX;                        // +0x570
    int m_CellMarginY;                        // +0x574

protected:
    // The mouse ray scaled onto the table's z plane, then into table space through +0x504
    // (inlined three times in retail).
    Vector RayToLocal(Vector const* ray) const;
    // Draw's row highlight quad (inlined twice in retail).
    void DrawRowQuad(unsigned long const* rgba, unsigned row) const;

private:
    CUIFastTable(CUIFastTable const&) = delete;
    CUIFastTable& operator=(CUIFastTable const&) = delete;
};

// +0x578: called (cdecl) with the context, ftol(scrollbar value) and the visible row count
// (rows - fixed rows) whenever the scrollbar moves and once when it is installed. The return
// value is not read.
typedef void (*UIScrollTableCallback)(void* context, int firstItem, unsigned visibleRows);

class CUIScrollTable : public CUIFastTable
{
public:
    // Inlined into FUN_0058fc40.
    CUIScrollTable();
    // FUN_0058f4d0 -- nothing of its own.
    ~CUIScrollTable() override;

    // slot 9 FUN_0058f7a0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 23 LAB_0058f8b0 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // FUN_0058f640 (RET 8) -- the scrollbar's range for ItemCount items with FixedRows rows
    // not scrolled; hidden (value 0) when everything fits.
    void SetItemCount(unsigned itemCount, unsigned fixedRows);
    // FUN_0058f730 -- ftol(scrollbar value).
    int GetFirstItem();
    // FUN_0058f740 (RET 8) -- install the callback and call it once when it is not null.
    void SetCallback(UIScrollTableCallback callback, void* context);
    // FUN_0058f810 (RET 4) -- +0x3fc, then re-place the scrollbar beside the table.
    void SetScrollBarGap(float gap);

private:
    UIScrollTableCallback m_Callback;    // +0x578
    unsigned m_ItemCount;                 // +0x57c
    unsigned m_FixedRows;                 // +0x580
    void* m_CallbackContext;              // +0x584
    CUIScroll* m_ScrollBar;                // +0x588

private:
    CUIScrollTable(CUIScrollTable const&) = delete;
    CUIScrollTable& operator=(CUIScrollTable const&) = delete;
};
