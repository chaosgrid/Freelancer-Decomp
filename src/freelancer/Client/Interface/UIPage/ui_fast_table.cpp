// UIFastTable and UIScrollTable: cell storage, layout into one rich-text surface, row and
// column edge dragging, selection, hover and tool tips. Declared in ui_fast_table.h.
//
// Retail: freelancer.exe, UIFastTable.cpp.

#include "Interface/UIPage/ui_fast_table.h"

#include "Common/Fonts/font_string.h"
#include "Common/Fonts/ids_rdl.h"
#include "Common/mouse.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Core/reg_key_stack.h"
#include "Space/Environment/star_sphere.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win_factory.h"

#include "DALib.h"
#include "common_csys.h"
#include "dacom.h"
#include "render/IRenderPipeline.h"
#include "x86math.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

namespace
{
    // DAT_0067d95c -- this TU's lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_UIFastTableMath = nullptr;

    CI3DMathEngine* UIFastTableMath()
    {
        if (g_UIFastTableMath == nullptr)
            g_UIFastTableMath = Acquire3DMathEngine();
        return g_UIFastTableMath;
    }

    char const g_UIFastTableSource[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\UIFastTable.cpp";

    // .data DAT_00615550 / DAT_00615554 / DAT_00615558, read only by the constructor.
    unsigned long const UI_FAST_TABLE_FRAME_RGBA = 0xff00ff00;
    unsigned long const UI_FAST_TABLE_SELECTED_RGBA = 0xa00000a0;
    unsigned long const UI_FAST_TABLE_HOVERED_RGBA = 0x80808080;

    // The seven render states both halves of Draw set.
    void UIFastTableSetDrawStates()
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    }

    // The Font::String copy FUN_00590b40 inlines.
    void UIFastTableCopyFontString(FontString* self, FontString const* other)
    {
        self->m_Text = nullptr;
        self->m_Capacity = 0;
        if (other->m_Text != nullptr)
        {
            unsigned const length = (unsigned)wcslen(other->m_Text);
            // FUN_004142a0(Length + 1): the fresh buffer is empty, so malloc, first char 0.
            unsigned const need = length + 1;
            if (need > self->m_Capacity)
            {
                if (self->m_Text != nullptr)
                {
                    self->m_Text = static_cast<wchar_t*>(realloc(self->m_Text, need * sizeof(wchar_t)));
                }
                else
                {
                    self->m_Text = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
                    self->m_Text[0] = L'\0';
                }
                self->m_Capacity = need;
            }
            wcsncpy(self->m_Text, other->m_Text, length);
            self->m_Text[length] = L'\0';
        }
        self->m_MaxLines = other->m_MaxLines;
        // +0x0c is the child vector's allocator byte; +0x0d..+0x0f are not written by retail.
        self->m_ChildAlloc = other->m_ChildAlloc;
        self->Pad0D[0] = 0;
        self->Pad0D[1] = 0;
        self->Pad0D[2] = 0;

        // A zero count still allocates. Each slot copies the pointer and the kind byte and
        // AddRefs a set pointer.
        int count = 0;
        if (other->m_ChildBegin != nullptr)
            count = (int)(other->m_ChildEnd - other->m_ChildBegin);
        if (count < 0)
            count = 0;
        FontStringChildSlot* const buffer = static_cast<FontStringChildSlot*>(
            operator new[]((unsigned)count * sizeof(FontStringChildSlot)));
        for (int index = 0; index < count; ++index)
        {
            FontStringChildSlot const& from = other->m_ChildBegin[index];
            FontStringChildSlot& to = buffer[index];
            to.child = from.child;
            to.kind = from.kind;
            if (to.child != nullptr)
                to.child->AddRef();
        }
        self->m_ChildBegin = buffer;
        self->m_ChildEnd = buffer + count;
        self->m_ChildCap = buffer + count;

        self->m_FontIface = other->m_FontIface;
        self->m_ExtentW = other->m_ExtentW;
        self->m_ExtentH = other->m_ExtentH;
        self->m_LayoutGen = other->m_LayoutGen;
        self->m_ScaleKey = other->m_ScaleKey;
        self->m_MultiLine = other->m_MultiLine;
        self->Pad31[0] = 0;
        self->Pad31[1] = 0;
        self->Pad31[2] = 0;
    }
}

// DAT_0067d924.
CWinfactory<CUIFastTable> g_UIFastTableFactory("UIFastTable");

// DAT_0067d8f8.
CWinfactory<CUIScrollTable> g_UIScrollTableFactory("UIScrollTable");

// ---------------------------------------------------------------------------------------------
// UIFastTable::RefCounter and its handle
// ---------------------------------------------------------------------------------------------

CUIFastTableRefCounter::~CUIFastTableRefCounter()
{
    // FUN_00467ee0.
}

unsigned CUIFastTableRefCounter::Release()
{
    // FUN_00599980
    if (m_RefCount > 0)
        --m_RefCount;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    delete this;
    return 0;
}

UIFastTableRefPtr::UIFastTableRefPtr(UIFastTableRefPtr const& other)
    : m_Object(nullptr)
{
    // FUN_005999d0.
    m_Object = other.m_Object;
    if (m_Object != nullptr)
        m_Object->AddRef();
}

UIFastTableRefPtr::~UIFastTableRefPtr()
{
    Reset();
}

UIFastTableRefPtr& UIFastTableRefPtr::operator=(UIFastTableRefPtr const& other)
{
    // FUN_00590400
    if (m_Object != nullptr)
    {
        m_Object->Release();
        m_Object = nullptr;
    }
    m_Object = other.m_Object;
    if (m_Object != nullptr)
        m_Object->AddRef();
    return *this;
}

CUIFastTableRefCounter* UIFastTableRefPtr::Assign(CUIFastTableRefCounter* raw)
{
    // FUN_00575520 (Release inlined).
    if (m_Object == raw)
        return m_Object;

    if (m_Object != nullptr)
    {
        m_Object->Release();
        m_Object = nullptr;
    }
    m_Object = raw;
    if (raw != nullptr)
        raw->AddRef();
    return m_Object;
}

void UIFastTableRefPtr::Reset()
{
    // FUN_00599a60
    if (m_Object == nullptr)
        return;
    m_Object->Release();
    m_Object = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Tool-tip records
// ---------------------------------------------------------------------------------------------

UIFastTableTip::UIFastTableTip()
{
    // The caption and the Font::String (FUN_004144b0): ToolTipHoverInfo's own ctor.
    info.Reset(); // FUN_004963a0
    for (int axis = 0; axis < 3; ++axis)
    {
        info.m_WorldPos[axis] = 0.0f;
        info.m_HalfExtents[axis] = 0.0f;
    }
}

UIFastTableTip::UIFastTableTip(UIFastTableTip const& other)
{
    // FUN_00590b40. Info starts empty (ToolTipHoverInfo's ctor: caption null, the
    // Font::String's fields reset); the copy below overwrites every field retail writes.
    info.m_IDs = other.info.m_IDs;
    info.m_IDsAlt = other.info.m_IDsAlt;
    if (other.info.m_CaptionW != nullptr)
    {
        unsigned const length = (unsigned)wcslen(other.info.m_CaptionW);
        unsigned const need = length + 1;
        if (need > info.m_CaptionCapacity)
        {
            if (info.m_CaptionW != nullptr)
            {
                info.m_CaptionW =
                    static_cast<wchar_t*>(realloc(info.m_CaptionW, need * sizeof(wchar_t)));
            }
            else
            {
                info.m_CaptionW = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
                info.m_CaptionW[0] = L'\0';
            }
            info.m_CaptionCapacity = need;
        }
        wcsncpy(info.m_CaptionW, other.info.m_CaptionW, length);
        info.m_CaptionW[length] = L'\0';
    }
    UIFastTableCopyFontString(&info.m_Text, &other.info.m_Text);
    info.m_AuxField = other.info.m_AuxField;
    for (int axis = 0; axis < 3; ++axis)
    {
        info.m_WorldPos[axis] = other.info.m_WorldPos[axis];
        info.m_HalfExtents[axis] = other.info.m_HalfExtents[axis];
    }
    info.m_Live = other.info.m_Live;
}

UIFastTableTip::~UIFastTableTip()
{
    // FUN_00444ee0: the Font::String at +0x10 (FUN_00444e50 inlined), then the caption --
    // ~ToolTipHoverInfo on the Info member.
}

// ---------------------------------------------------------------------------------------------
// UIFastTable
// ---------------------------------------------------------------------------------------------

CUIFastTable::CUIFastTable()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_Selected(0)
    , m_SelectedRow(0)
    , m_HoverColumn(0xffffffff)
    , m_HoverRow(0xffffffff)
    , m_Hovered(0)
    , m_HoveredRow(0)
    , m_FrameRGBA(UI_FAST_TABLE_FRAME_RGBA)
    , m_SelectedRGBA(UI_FAST_TABLE_SELECTED_RGBA)
    , m_HoveredRGBA(UI_FAST_TABLE_HOVERED_RGBA)
    , m_GrabDistance(0.004f)
    , m_ColumnsResizable(1)
    , m_RowsResizable(1)
    , m_DragArmed(0)
    , m_Dragging(0)
    , m_DragColumn(0)
    , m_DragEdge(0)
    , m_DragOffset(0.0f)
    , m_LayoutFlag(0)
    , m_DrawRowLines(1)
    , m_DrawColumnLines(1)
    , m_DrawBorder(1)
    , m_BorderTop(1)
    , m_BorderBottom(1)
    , m_BorderLeft(1)
    , m_BorderRight(1)
    , m_RowHighlights(1)
    , m_HeaderRows(0)
    , m_TipMode(TABLE_TIP_SINGLE)
    , m_CellMarginX(2)
    , m_CellMarginY(2)
{
    // FUN_0058c6e0 after BaseRichTextWin's ctor (FUN_005793e0): empty vectors, +0x504 identity
    // with zero translation, the stores above (+0x548 is written as the integer 0), then an
    // inlined erase of the whole (empty) tip vector -- a no-op -- and +0x570 = +0x574 = 2.
    float* const inverseFloats = &m_InverseTransform.rotation.e[0][0];
    for (int index = 0; index < 12; ++index)
        inverseFloats[index] = 0.0f;
    m_InverseTransform.rotation.e[0][0] = 1.0f;
    m_InverseTransform.rotation.e[1][1] = 1.0f;
    m_InverseTransform.rotation.e[2][2] = 1.0f;
}

CUIFastTable::~CUIFastTable()
{
    // FUN_0058ca00: every tip (FUN_00444ee0) and the tip storage, every row handle
    // (FUN_00599a60) and the row storage, the column then the row edges, every cell
    // (FUN_0058e360) and the cell storage -- the members' own destructors in reverse declaration
    // order -- then BaseRichTextWin's (FUN_00579620).
}

Vector CUIFastTable::RayToLocal(Vector const* ray) const
{
    // Position.z / Ray.z stays on the x87 stack; the three products are stored as floats.
    double const scale = (double)m_Position.z / ray->z;
    Vector scaled;
    scaled.x = (float)(ray->x * scale);
    scaled.y = (float)(ray->y * scale);
    scaled.z = (float)(ray->z * scale);
    Vector local;
    UIFastTableMath()->TransformXform(local, m_InverseTransform, scaled);
    return local;
}

void CUIFastTable::SetDrawColumnLines(bool draw)
{
    // FUN_0058cb70
    m_DrawColumnLines = draw ? 1 : 0;
}

void CUIFastTable::SetBorders(bool left, bool right, bool top, bool bottom)
{
    // FUN_0058cb80
    m_BorderTop = top ? 1 : 0;
    m_BorderBottom = bottom ? 1 : 0;
    m_BorderLeft = left ? 1 : 0;
    m_BorderRight = right ? 1 : 0;
}

void CUIFastTable::SetHeaderRows(unsigned rows)
{
    // FUN_0058cbb0
    if (!m_RowEdges.empty() && rows < m_RowEdges.size())
        m_HeaderRows = rows;
}

void CUIFastTable::SetRowHighlights(bool quads)
{
    // FUN_0058cbe0
    m_RowHighlights = quads ? 1 : 0;
}

bool CUIFastTable::ClearCell(unsigned row, unsigned column)
{
    // FUN_0058cbf0
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return false;
    if (m_ColEdges.empty() || column >= m_ColEdges.size())
        return false;
    unsigned const index = (unsigned)m_ColEdges.size() * row + column;
    if (m_Cells.empty() || index >= m_Cells.size())
        return false;
    RdlClear(m_Cells[index].source);
    MarkDirty(true, true);
    return true;
}

bool CUIFastTable::GetCell(unsigned row, unsigned column, UIFastTableCell** outCell)
{
    // FUN_0058cd00
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return false;
    if (m_ColEdges.empty() || column >= m_ColEdges.size())
        return false;
    unsigned const index = (unsigned)m_ColEdges.size() * row + column;
    if (m_Cells.empty() || index >= m_Cells.size())
        return false;
    *outCell = &m_Cells[index];
    return true;
}

void CUIFastTable::InvalidateCell(unsigned row, unsigned column)
{
    // FUN_0058cdb0 -- no test against the cell count; tail jump into FUN_0057a620(1, 1).
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return;
    if (m_ColEdges.empty() || column >= m_ColEdges.size())
        return;
    MarkDirty(true, true);
}

void CUIFastTable::SetCellSpanToEnd(unsigned row, unsigned column, bool span)
{
    // FUN_0058ce10
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return;
    if (m_ColEdges.empty() || column >= m_ColEdges.size())
        return;
    unsigned const index = (unsigned)m_ColEdges.size() * row + column;
    if (m_Cells.empty() || index >= m_Cells.size())
        return;
    m_Cells[index].spanToEnd = span ? 1 : 0;
}

bool CUIFastTable::SetColumnEdge(unsigned index, float x)
{
    // FUN_0058ceb0. Both limits are rounded to float before the tests.
    if (index == 0 || m_ColEdges.empty() || index >= m_ColEdges.size())
        return false;
    double const gap2 = (double)m_GrabDistance + m_GrabDistance;
    unsigned const prev = index - 1;
    float const lo = (float)(gap2 + m_ColEdges[prev]);
    float const next = index + 1 == m_ColEdges.size() ? m_Width : m_ColEdges[index + 1];
    float const hi = (float)(next - gap2);
    if (x < lo)
        x = lo;
    else if (x > hi)
        x = hi;
    // An unordered X is stored.
    if (x == m_ColEdges[index])
        return true;

    m_ColEdges[index] = x;
    if (!m_RowEdges.empty() && m_RowEdges.size() > 0 && !m_ColEdges.empty()
        && prev < m_ColEdges.size())
    {
        MarkDirty(true, true);
    }
    return true;
}

bool CUIFastTable::SetRowEdge(unsigned index, float y)
{
    // FUN_0058cfb0
    if (index == 0 || m_RowEdges.empty() || index >= m_RowEdges.size())
        return false;
    double const gap2 = (double)m_GrabDistance + m_GrabDistance;
    unsigned const prev = index - 1;
    float const lo = (float)(m_RowEdges[prev] - gap2);
    // The lower limit stays double. Retail bug kept: for the last edge retail adds +Height, not
    // -Height (the same as UITable's FUN_00598100), so the limit is above every edge, the first
    // test always clamps to it and the second clamps to Lo.
    double const hi = (double)(index + 1 == m_RowEdges.size() ? m_Height
                                                                        : m_RowEdges[index + 1])
                      + gap2;
    if (y < hi)
        y = (float)hi;
    else if (y > lo)
        y = lo;
    if (m_RowEdges[index] == y)
        return true;

    m_RowEdges[index] = y;
    if (!m_RowEdges.empty() && prev < m_RowEdges.size() && !m_ColEdges.empty()
        && m_ColEdges.size() > 0)
    {
        MarkDirty(true, true);
    }
    return true;
}

// FUN_0058c370. Each vector is copied into an _alloca buffer first.
bool UIFastTableEdges::SaveToRegistry(RegKeyStack* stack) const
{
    size_t const colBytes = m_Cols.size() * sizeof(float);
    size_t const rowBytes = m_Rows.size() * sizeof(float);
    if (colBytes != 0)
    {
        std::vector<float> buffer(m_Cols);
        RegSetValueExA(stack->Top(), "Columns", 0, REG_BINARY,
                       reinterpret_cast<BYTE const*>(buffer.data()),
                       (DWORD)colBytes);
    }
    if (rowBytes == 0)
        return true;

    std::vector<float> buffer(m_Rows);
    RegSetValueExA(stack->Top(), "Rows", 0, REG_BINARY,
                   reinterpret_cast<BYTE const*>(buffer.data()),
                   (DWORD)rowBytes);
    return true;
}

namespace
{
    // One half of FUN_0058c470 ("Columns", then "Rows"): size query, _alloca((size + 3) & ~3),
    // the read, and -- only when both queries agree -- the vector emptied, resized to size / 4
    // (unsigned) and filled. A failed query or a type other than REG_BINARY counts as size -1;
    // -1 leaves the vector unchanged.
    void LoadEdgeVector(RegKeyStack* stack, char const* name, std::vector<float>& edges)
    {
        DWORD type = 0;
        DWORD size = 0;
        DWORD expected = (DWORD)(-1);
        if (RegQueryValueExA(stack->Top(), name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
            type == REG_BINARY)
            expected = size;

        std::vector<unsigned char> buffer((expected + 3) & ~3u);
        size = expected;
        DWORD actual = (DWORD)(-1);
        if (RegQueryValueExA(stack->Top(), name, nullptr, &type, buffer.data(), &size) ==
                ERROR_SUCCESS &&
            type == REG_BINARY)
            actual = size;
        // Retail (0058c514 `cmp eax,esi; jnz`) only compares the two sizes, so a missing value or
        // one of another type (-1 both times) resizes the vector to 0x3fffffff floats. The port
        // treats -1 as "not saved" and leaves the vector as it is, as for two sizes that differ.
        if (actual != expected || expected == (DWORD)(-1))
            return;

        unsigned const count = expected >> 2;
        edges.clear();
        edges.resize(count, 0.0f);
        float const* const values = reinterpret_cast<float const*>(buffer.data());
        for (int index = 0; index < (int)count; ++index)
            edges[index] = values[index];
    }
}

// FUN_0058c470.
bool UIFastTableEdges::LoadFromRegistry(RegKeyStack* stack)
{
    LoadEdgeVector(stack, "Columns", m_Cols);
    LoadEdgeVector(stack, "Rows", m_Rows);
    return true;
}

UIFastTableRow* CUIFastTable::GetRow(unsigned row)
{
    // FUN_0058d0b0
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return nullptr;
    return &m_Rows[row];
}

void CUIFastTable::GetEdges(UIFastTableEdges* out)
{
    // FUN_0058d0f0: the column vector's assignment inline (skipped for self-assignment), then
    // FUN_005595c0 for the rows.
    out->m_Cols = m_ColEdges;
    out->m_Rows = m_RowEdges;
}

void CUIFastTable::SetEdges(UIFastTableEdges const* in)
{
    // FUN_0058d250
    if (in->m_Cols.size() != m_ColEdges.size() || in->m_Rows.size() != m_RowEdges.size())
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_UIFastTableSource, 0x1c9,
              "Table state does not match table.\n");
        return;
    }
    // Retail compares the first column edges twice, the same way (unordered counts as unequal),
    // and reads both without an emptiness test.
    float const* const inCols = in->m_Cols.data();
    float const* const ownCols = m_ColEdges.data();
    if (inCols[0] != ownCols[0] || inCols[0] != ownCols[0])
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_UIFastTableSource, 0x1d0,
              "Table state does not match table.\n");
        return;
    }
    m_ColEdges = in->m_Cols;
    m_RowEdges = in->m_Rows;
    if (!m_RowEdges.empty() && m_RowEdges.size() > 0 && !m_ColEdges.empty() && m_ColEdges.size() > 0)
        MarkDirty(true, true);
}

void CUIFastTable::ClearSelection()
{
    // FUN_0058d4a0
    m_Selected = 0;
}

bool CUIFastTable::SelectRow(unsigned row)
{
    // FUN_0058d4b0
    if (m_RowEdges.empty() || row >= m_RowEdges.size())
        return false;
    UIFastTableRow const& state = m_Rows[row];
    if (state.selectable == 0 || state.hoverable == 0)
        return false;
    bool const changed = !(m_Selected != 0 && m_SelectedRow == row);
    m_SelectedRow = row;
    m_Selected = 1;
    if (parent != nullptr && changed)
        parent->ProcessMessage(WIN_MSG_SELECTION_CHANGED, (unsigned)reinterpret_cast<uintptr_t>(this), row);
    return true;
}

bool CUIFastTable::GetSelectedRow(unsigned* outRow)
{
    // FUN_0058d540
    if (m_Selected == 0)
        return false;
    *outRow = m_SelectedRow;
    return true;
}

void CUIFastTable::SetFrameColor(unsigned long const* rgba)
{
    // FUN_0058d560
    m_FrameRGBA = *rgba;
}

void CUIFastTable::SetGrabDistance(float distance)
{
    // FUN_0058d570: the store is skipped while the CURRENT distance is below zero (or unordered).
    if (m_GrabDistance >= 0.0f)
        m_GrabDistance = distance;
}

void CUIFastTable::SetResizable(bool rows, bool columns)
{
    // FUN_0058d590
    m_RowsResizable = rows ? 1 : 0;
    m_ColumnsResizable = columns ? 1 : 0;
}

void CUIFastTable::SetCellMargins(int x, int y)
{
    // FUN_0058d5b0
    m_CellMarginX = x;
    m_CellMarginY = y;
}

void CUIFastTable::SetLayoutFlag(bool flag)
{
    // FUN_0058d5d0
    m_LayoutFlag = flag ? 1 : 0;
}

void CUIFastTable::SetTipMode(int mode)
{
    // FUN_0058d5e0
    if (mode == m_TipMode)
        return;
    m_TipMode = mode;
    m_Tips.clear();

    unsigned count = 0;
    bool resize = true;
    switch (m_TipMode)
    {
    case TABLE_TIP_COLUMN:
        count = (unsigned)m_ColEdges.size();
        break;
    case TABLE_TIP_ROW:
        count = (unsigned)m_RowEdges.size();
        break;
    case TABLE_TIP_CELL:
        count = (unsigned)m_Cells.size();
        break;
    default:
        resize = false;
        break;
    }
    if (resize)
    {
        // The vector is empty here, so resize only inserts.
        UIFastTableTip const prototype;
        m_Tips.resize(count, prototype);
    }

    // Every record reset, keyed this + 1 + index.
    int key = (int)reinterpret_cast<intptr_t>(this) + 1;
    for (std::vector<UIFastTableTip>::iterator it = m_Tips.begin(); it != m_Tips.end(); ++it)
    {
        it->info.Reset();
        it->info.m_IDs = key;
        it->info.m_IDsAlt = 0;
        ++key;
    }
}

ToolTipHoverInfo* CUIFastTable::GetToolTipHoverInfo()
{
    // LAB_0058d8f0
    if (m_TipMode == TABLE_TIP_SINGLE)
        return &m_HoverInfo;
    return nullptr;
}

ToolTipHoverInfo* CUIFastTable::GetRowTip(unsigned row)
{
    // FUN_0058d910
    if (m_TipMode != TABLE_TIP_ROW || m_Tips.empty() || row >= m_Tips.size())
        return nullptr;
    return &m_Tips[row].info;
}

ToolTipHoverInfo* CUIFastTable::GetCellTip(unsigned row, unsigned column)
{
    // FUN_0058d960
    if (m_TipMode != TABLE_TIP_CELL)
        return nullptr;
    unsigned const index = (unsigned)m_ColEdges.size() * row + column;
    if (m_Tips.empty() || index >= m_Tips.size())
        return nullptr;
    return &m_Tips[index].info;
}

bool CUIFastTable::Relayout()
{
    // FUN_0058d9d0. Called by RebuildLayoutIfDirty right after it emptied m_LayoutList.
    int const colCount = (int)m_ColEdges.size();
    int const rowCount = (int)m_RowEdges.size();
    // Two _alloca arrays in retail: rows + 1 then columns + 1 ints.
    std::vector<int> pixRows((unsigned)(rowCount + 1));
    std::vector<int> pixCols((unsigned)(colCount + 1));

    float m[16];
    DALib::g_Pipeline->GetProjection(m);
    int viewX = 0;
    int viewY = 0;
    int viewW = 0;
    int viewH = 0;
    DALib::g_Pipeline->GetViewportRect(&viewX, &viewY, &viewW, &viewH);

    Transform const& xform = m_Placement;

    // Column edges: (edge, 0, 0) into world space, then the projection's x and w rows.
    for (int index = 0; index < colCount; ++index)
    {
        Vector local;
        local = {m_ColEdges[(unsigned)index], 0.0f, 0.0f};
        Vector world;
        UIFastTableMath()->TransformXform(world, xform, local);
        // w = (M12 x + M14 z) + M13 y + M15, rounded to float.
        float const w = (float)(
            ((double)m[12] * world.x + (double)m[14] * world.z)
            + (double)m[13] * world.y + m[15]);
        // x = (M2 z + M1 y) + M0 x + M3, kept double.
        double const clipX =
            ((double)m[2] * world.z + (double)m[1] * world.y)
            + (double)m[0] * world.x + m[3];
        if (w == 0.0f)
        {
            pixCols[(unsigned)index] =
                index > 0 ? pixCols[(unsigned)(index - 1)] : 0;
            continue;
        }
        // Minus the first column's pixel for every later column; truncated.
        double const ndc = clipX * (1.0 / w);
        double pixel = (1.0 - ndc) * viewW * 0.5 + viewX;
        if (index > 0)
            pixel -= pixCols[0];
        pixCols[(unsigned)index] = (int)pixel;
    }
    pixCols[(unsigned)colCount] = m_PixelWidth;
    pixCols[0] = 0;

    // Row edges: (0, edge, 0), the projection's y and w rows.
    for (int index = 0; index < rowCount; ++index)
    {
        Vector local;
        local = {0.0f, m_RowEdges[(unsigned)index], 0.0f};
        Vector world;
        UIFastTableMath()->TransformXform(world, xform, local);
        // w = (M12 x + M13 y) + M14 z + M15, rounded to float (a different order from x's).
        float const w = (float)(
            ((double)m[12] * world.x + (double)m[13] * world.y)
            + (double)m[14] * world.z + m[15]);
        // y = (M4 x + M5 y) + M6 z + M7.
        double const clipY =
            ((double)m[4] * world.x + (double)m[5] * world.y)
            + (double)m[6] * world.z + m[7];
        if (w == 0.0f)
        {
            pixRows[(unsigned)index] =
                index > 0 ? pixRows[(unsigned)(index - 1)] : 0;
            continue;
        }
        // Minus the first row's pixel for every later row; truncated.
        double const ndc = clipY * (1.0 / w);
        double pixel = (ndc + 1.0) * viewH * 0.5 + viewY;
        if (index > 0)
            pixel -= pixRows[0];
        pixRows[(unsigned)index] = (int)pixel;
    }
    pixRows[(unsigned)rowCount] = m_PixelHeight;
    pixRows[0] = 0;

    // Every cell: its laid list emptied, a ClipNode for the cell rectangle inside the margins,
    // the source laid out after it, and a reference to the laid list appended to m_LayoutList.
    // The cell is addressed straight from the vector's storage, without a range test.
    UIFastTableCell* const cellData = m_Cells.data();
    for (int row = 0; row < rowCount; ++row)
    {
        for (int column = 0; column < colCount; ++column)
        {
            UIFastTableCell& cell = cellData[row * colCount + column];
            RdlClear(cell.laid);

            tagRECT rect;
            rect.top = pixRows[(unsigned)row] + m_CellMarginY;
            rect.bottom = pixRows[(unsigned)(row + 1)] - m_CellMarginY;
            rect.left = pixCols[(unsigned)column] + m_CellMarginX;
            if (cell.spanToEnd != 0)
                rect.right = pixCols[(unsigned)colCount] - m_CellMarginX;
            else
                rect.right = pixCols[(unsigned)(column + 1)] - m_CellMarginX;

            {
                CClipNode clip(rect);
                RdlAppendNode(cell.laid, clip.Clone());
            }
            LayoutRichText(m_Trc, cell.source, rect.right - rect.left, cell.laid, rect.left,
                           rect.top, m_LayoutFlag != 0, nullptr, true);
            {
                CRDLRefNode ref(cell.laid);
                RdlAppendNode(m_LayoutList, ref.Clone());
            }
        }
    }
    return true;
}

bool CUIFastTable::Create(CWin3D* newParent, void* data)
{
    // FUN_0058e000 -- BaseRichTextWin's Create with NO payload.
    bool const result = CBaseRichTextWin::Create(newParent, nullptr);
    if (data != nullptr)
    {
        // UIPayloadTable (ui_page_desc.h): {Width, Height, rows, columns}.
        float const* const size = static_cast<float const*>(data);
        unsigned const* const counts = static_cast<unsigned const*>(data);
        m_Width = size[0];
        m_Height = size[1];
        m_RowEdges.resize(counts[2], 0.0f);
        m_ColEdges.resize(counts[3], 0.0f);
        UIFastTableCell const cellPrototype;
        m_Cells.resize(counts[2] * counts[3], cellPrototype);
        UIFastTableRow const rowPrototype;
        m_Rows.resize(counts[2], rowPrototype);
    }

    // Evenly spaced edges: rows going down from 0, columns going right from 0.
    if (m_ColEdges.size() > 0 && !m_RowEdges.empty() && m_RowEdges.size() > 0)
    {
        float const rowStep = (float)(
            m_Height / (double)(unsigned)m_RowEdges.size());
        float const columnStep = (float)(
            m_Width / (double)(unsigned)m_ColEdges.size());
        for (unsigned index = 0; !m_RowEdges.empty() && index < m_RowEdges.size(); ++index)
            m_RowEdges[index] = (float)(-((double)index * rowStep));
        for (unsigned index = 0; !m_ColEdges.empty() && index < m_ColEdges.size(); ++index)
            m_ColEdges[index] = (float)((double)index * columnStep);
    }
    SetNormSize(m_Width, m_Height);   // FUN_00579cc0
    return result;
}

void CUIFastTable::SetTransform(Transform const* newXform)
{
    // LAB_0058e470: slot 7 and slot 5 (both virtual), +0x504 = GeneralInverse(+0x3c) (the W
    // out-parameter lands in the argument slot), then the layout dirtied when the grid is not
    // empty.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    float w = 0.0f;
    Transform inverse;
    UIFastTableMath()->GeneralInverse(inverse, w,
                                      m_Placement);
    m_InverseTransform = inverse;
    if (!m_RowEdges.empty() && m_RowEdges.size() > 0 && !m_ColEdges.empty() && m_ColEdges.size() > 0)
        MarkDirty(true, true);
}

void CUIFastTable::SetPosition(Vector const* newPosition)
{
    // LAB_0058e510: BaseRichTextWin's SetPosition (FUN_0057b0a0), then the same inverse and dirty
    // test as SetTransform.
    CBaseRichTextWin::SetPosition(newPosition);
    float w = 0.0f;
    Transform inverse;
    UIFastTableMath()->GeneralInverse(inverse, w,
                                      m_Placement);
    m_InverseTransform = inverse;
    if (!m_RowEdges.empty() && m_RowEdges.size() > 0 && !m_ColEdges.empty() && m_ColEdges.size() > 0)
        MarkDirty(true, true);
}

void CUIFastTable::Update()
{
    // FUN_0058e5a0. The cursor-shape calls sit where retail makes them.
    CBaseRichTextWin::Update();

    if (Win3DGetCapture() == this && m_Dragging != 0)
    {
        // Dragging an edge: follow the mouse with the grab offset kept.
        Vector ray;
        Win3DGetMouseRay(&ray);
        Vector const local = RayToLocal(&ray);
        if (m_DragColumn != 0)
        {
            SetColumnEdge(m_DragEdge, (float)((double)local.x + m_DragOffset));
            MouseSetCursor("Stretch", false);
        }
        else
        {
            SetRowEdge(m_DragEdge, (float)((double)local.y + m_DragOffset));
            MouseSetCursor("Arrow", false);
        }
        return;
    }
    if (Win3DGetCapture() != nullptr)
        return;

    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocal(&ray);
    m_HoverColumn = 0xffffffff;
    m_HoverRow = 0xffffffff;
    m_Hovered = 0;
    m_DragArmed = 0;
    m_Dragging = 0;
    if (!(local.x >= 0.0f))
        return;
    if (!(local.x < m_Width))
        return;
    if (!(local.y <= 0.0f))
        return;
    float const bottom = -m_Height;
    if (!(local.y > bottom))
        return;

    // The column under x. The first edge is read without an emptiness test; the count is taken
    // once. Unordered moves on.
    float const* const colData = m_ColEdges.data();
    float colPrev = colData[0];
    float colNext = 0.0f;
    unsigned const colCount = (unsigned)m_ColEdges.size();
    for (unsigned index = 0; index < colCount; ++index)
    {
        colNext = index + 1 < colCount ? colData[index + 1] : m_Width;
        if (local.x >= colPrev && local.x < colNext)
        {
            m_HoverColumn = index;
            break;
        }
        colPrev = colNext;
    }

    // The row under y, the same way (edges go down).
    float const* const rowData = m_RowEdges.data();
    float rowPrev = rowData[0];
    float rowNext = 0.0f;
    unsigned const rowCount = (unsigned)m_RowEdges.size();
    for (unsigned index = 0; index < rowCount; ++index)
    {
        rowNext = index + 1 < rowCount ? rowData[index + 1] : bottom;
        if (local.y <= rowPrev && local.y > rowNext)
        {
            m_HoverRow = index;
            break;
        }
        rowPrev = rowNext;
    }

    // The ToolTip record for what is under the mouse.
    if (m_ToolTipEnabled != 0)
    {
        ToolTipHoverInfo* info = nullptr;
        unsigned index = 0;
        bool fromTips = true;
        switch (m_TipMode)
        {
        case TABLE_TIP_COLUMN:
            index = m_HoverColumn;
            break;
        case TABLE_TIP_ROW:
            index = m_HoverRow;
            break;
        case TABLE_TIP_CELL:
            index = m_HoverRow * (unsigned)m_ColEdges.size() + m_HoverColumn;
            break;
        default:
            info = GetToolTipHoverInfo();
            fromTips = false;
            break;
        }
        if (fromTips)
        {
            if (!m_Tips.empty() && index < m_Tips.size())
                info = &m_Tips[index].info;
            else
                info = nullptr;
        }
        // Retail (0058e8fc `cmp [ecx+4],ebx` with ecx = 0) reads through null when the index is
        // outside the tip list (no row or column under the mouse); the port feeds no tooltip
        // then, as for a record without text.
        if (info != nullptr && info->m_IDsAlt != 0)
            NNToolTipFeedHover(info);
    }

    // Column edges: only in rows at or below the header rows.
    if (m_ColumnsResizable != 0 && m_HoverRow >= m_HeaderRows)
    {
        unsigned const column = m_HoverColumn;
        if (column > 0 && (double)local.x - colPrev < m_GrabDistance)
        {
            // The column's left edge.
            MouseSetCursor("Stretch", false);
            m_DragOffset = (float)((double)colPrev - local.x);
            m_DragArmed = 1;
            m_DragEdge = column;
            m_DragColumn = 1;
            return;
        }
        if (m_DragArmed == 0)
        {
            unsigned const count = (unsigned)m_ColEdges.size();
            if (column < count - 2)
            {
                // The column's right edge; the offset keeps the distance rounded to float.
                double const distance = (double)colNext - local.x;
                if (distance < m_GrabDistance)
                {
                    MouseSetCursor("Stretch", false);
                    m_DragArmed = 1;
                    m_DragEdge = column + 1;
                    m_DragOffset = (float)distance;
                    m_DragColumn = 1;
                    return;
                }
            }
        }
    }

    if (m_RowsResizable != 0)
    {
        unsigned const row = m_HoverRow;
        if (row > 0)
        {
            // The row's top edge.
            double const distance = (double)rowPrev - local.y;
            if (distance < m_GrabDistance)
            {
                MouseSetCursor("Stretch", false);
                m_DragColumn = 0;
                m_DragArmed = 1;
                m_DragEdge = row;
                m_DragOffset = (float)distance;
                return;
            }
        }
        if (m_DragArmed == 0)
        {
            unsigned const count = (unsigned)m_RowEdges.size();
            if (row < count - 2)
            {
                // The row's bottom edge. Retail bug kept: the offset is y - edge, the opposite
                // sign of the three other cases, so a drag of this edge starts twice the grab
                // distance away from it.
                double const distance = (double)local.y - rowNext;
                if (distance < m_GrabDistance)
                {
                    MouseSetCursor("Stretch", false);
                    m_DragColumn = 0;
                    m_DragArmed = 1;
                    m_DragEdge = row + 1;
                    m_DragOffset = (float)distance;
                    return;
                }
            }
        }
    }

    unsigned const row = m_HoverRow;
    if (!m_RowEdges.empty() && row < m_RowEdges.size() && m_Rows[row].hoverable != 0)
    {
        m_HoveredRow = row;
        m_Hovered = 1;
    }
    MouseSetCursor("Arrow", false);
}

void CUIFastTable::DrawRowQuad(unsigned long const* rgba, unsigned row) const
{
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(rgba));
    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f(m_ColEdges[0], m_RowEdges[row], 0.0f);
    Win3DVertex3f(m_Width, m_RowEdges[row], 0.0f);
    if (row + 1 < m_RowEdges.size())
    {
        Win3DVertex3f(m_Width, m_RowEdges[row + 1], 0.0f);
        Win3DVertex3f(m_ColEdges[0], m_RowEdges[row + 1], 0.0f);
    }
    else
    {
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
        Win3DVertex3f(m_ColEdges[0], -m_Height, 0.0f);
    }
    Win3DEnd();
}

void CUIFastTable::Draw()
{
    // LAB_0058eb30
    Win3DBindModelview(nullptr, &m_Placement);   // FUN_00422690(0, this + 0x3c)
    UIFastTableSetDrawStates();
    if (m_RowHighlights != 0)
    {
        if (m_Selected != 0)
            DrawRowQuad(&m_SelectedRGBA, m_SelectedRow);
        if (m_Hovered != 0)
            DrawRowQuad(&m_HoveredRGBA, m_HoveredRow);
    }

    CBaseRichTextWin::Draw();   // FUN_0057ab10

    Win3DBindModelview(nullptr, &m_Placement);
    UIFastTableSetDrawStates();
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_FrameRGBA));
    if (m_DrawBorder != 0)
    {
        Win3DBegin(WIN3D_LINES);
        if (m_BorderTop != 0)
        {
            Win3DVertex3f(0.0f, 0.0f, 0.0f);
            Win3DVertex3f(m_Width, 0.0f, 0.0f);
        }
        if (m_BorderBottom != 0)
        {
            Win3DVertex3f(0.0f, -m_Height, 0.0f);
            Win3DVertex3f(m_Width, -m_Height, 0.0f);
        }
        if (m_BorderLeft != 0)
        {
            Win3DVertex3f(0.0f, 0.0f, 0.0f);
            Win3DVertex3f(0.0f, -m_Height, 0.0f);
        }
        if (m_BorderRight != 0)
        {
            Win3DVertex3f(m_Width, 0.0f, 0.0f);
            Win3DVertex3f(m_Width, -m_Height, 0.0f);
        }
        Win3DEnd();
    }

    Win3DBegin(WIN3D_LINES);
    if (m_DrawRowLines != 0)
    {
        for (unsigned index = 1; !m_RowEdges.empty() && index < m_RowEdges.size(); ++index)
        {
            if (m_Rows[index].rowLine == 0)
                continue;
            Win3DVertex3f(0.0f, m_RowEdges[index], 0.0f);
            Win3DVertex3f(m_Width, m_RowEdges[index], 0.0f);
        }
    }
    if (m_DrawColumnLines != 0)
    {
        // Column lines start below the header rows (no range test).
        float top = 0.0f;
        if (m_HeaderRows > 0)
            top = m_RowEdges[m_HeaderRows];
        for (unsigned index = 1; !m_ColEdges.empty() && index < m_ColEdges.size(); ++index)
        {
            Win3DVertex3f(m_ColEdges[index], top, 0.0f);
            Win3DVertex3f(m_ColEdges[index], -m_Height, 0.0f);
        }
    }
    Win3DEnd();

    if (m_RowHighlights != 0 || m_Hovered == 0)
        return;

    // Without quads the hovered row is outlined -- together with the neighbouring rows of the
    // same non-zero group -- in the pulsing amber.
    unsigned first = m_HoveredRow;
    unsigned last = m_HoveredRow;
    unsigned const group = m_Rows[m_HoveredRow].groupID;
    if (group != 0)
    {
        while (first > 0 && m_Rows[first - 1].groupID == group)
            --first;
        while (!m_RowEdges.empty() && last + 1 < m_RowEdges.size() && m_Rows[last + 1].groupID == group)
            ++last;
    }
    unsigned long color = 0;
    NNUIPulseBlendFromARGB(&color, g_NNPaletteAmber);
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&color));
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(m_ColEdges[0], m_RowEdges[first], 0.0f);
    Win3DVertex3f(m_Width, m_RowEdges[first], 0.0f);
    if (last + 1 < m_RowEdges.size())
    {
        Win3DVertex3f(m_Width, m_RowEdges[last + 1], 0.0f);
        Win3DVertex3f(m_ColEdges[0], m_RowEdges[last + 1], 0.0f);
    }
    else
    {
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
        Win3DVertex3f(m_ColEdges[0], -m_Height, 0.0f);
    }
    Win3DEnd();
}

void CUIFastTable::MouseLeave(Vector const* /*Ray*/)
{
    // LAB_0058f210 (RET 4).
    MouseSetCursor("Arrow", false);
}

bool CUIFastTable::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_0058f230
    if (event->button != WIN3D_MOUSE_LEFT)
        return CWinControl::MouseEvent(event);

    if (event->action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        // Double click on a selectable, hoverable hovered row: select it (0x300d to the parent
        // on a change) and always send 0xf002. Consumed either way.
        if (m_Hovered == 0)
            return true;

        unsigned const row = m_HoveredRow;
        if (row >= m_RowEdges.size() || m_Rows[row].selectable == 0 || m_Rows[row].hoverable == 0)
            return true;

        bool const changed = !(m_Selected != 0 && m_SelectedRow == row);
        m_SelectedRow = row;
        m_Selected = 1;
        unsigned const self = (unsigned)reinterpret_cast<uintptr_t>(this);
        if (parent != nullptr && changed)
            parent->ProcessMessage(WIN_MSG_SELECTION_CHANGED, self, row);
        if (parent != nullptr)
            parent->ProcessMessage(WIN_MSG_DOUBLE_CLICK, self, row);
        return true;
    }

    if (event->action == WIN3D_MOUSE_PRESS)
    {
        unsigned const self = (unsigned)reinterpret_cast<uintptr_t>(this);
        if (m_Hovered != 0)
        {
            unsigned const row = m_HoveredRow;
            if (row < m_RowEdges.size() && m_Rows[row].selectable != 0 && m_Rows[row].hoverable != 0)
            {
                bool const changed = !(m_Selected != 0 && m_SelectedRow == row);
                m_SelectedRow = row;
                m_Selected = 1;
                if (parent != nullptr && changed)
                    parent->ProcessMessage(WIN_MSG_SELECTION_CHANGED, self, row);
                return true;
            }
        }
        else if (m_DragArmed != 0)
        {
            Win3DPushCapture(this);
            m_Dragging = 1;
            return true;
        }
        // The press lands on a cell that is not selected: (row << 16) | column to the parent,
        // which is read without a null test.
        parent->ProcessMessage(WIN_MSG_PRESS, self, (m_HoverRow << 16) | m_HoverColumn);
        return true;
    }

    if (Win3DGetCapture() == this && m_Dragging != 0)
    {
        m_Dragging = 0;
        Win3DRemoveCapture(this);
        return true;
    }
    return CWinControl::MouseEvent(event);
}

bool CUIFastTable::HitTest(Vector const* ray)
{
    // LAB_0058f3e0: the given ray on the table plane, in table space, inside
    // [0, Width) x (-Height, 0].
    Vector const local = RayToLocal(ray);
    if (!(local.x >= 0.0f))
        return false;
    if (!(local.x < m_Width))
        return false;
    if (!(local.y <= 0.0f))
        return false;
    if (!(-m_Height < local.y))
        return false;
    return true;
}

// ---------------------------------------------------------------------------------------------
// UIScrollTable
// ---------------------------------------------------------------------------------------------

CUIScrollTable::CUIScrollTable()
    : m_Callback(nullptr)
    , m_ItemCount(0)
    , m_FixedRows(0)
    , m_CallbackContext(nullptr)
    , m_ScrollBar(nullptr)
{
}

CUIScrollTable::~CUIScrollTable()
{
    // FUN_0058f4d0.
}

bool CUIScrollTable::Create(CWin3D* newParent, void* data)
{
    // FUN_0058f7a0
    if (!CUIFastTable::Create(newParent, data))
        return false;
    m_ScrollBar = CreateScrollBarV();
    SetItemCount((unsigned)m_RowEdges.size(), 0);
    m_ScrollBar->SetValue(0.0f);
    return true;
}

void CUIScrollTable::SetItemCount(unsigned newItemCount, unsigned newFixedRows)
{
    // FUN_0058f640
    m_ItemCount = newItemCount;
    m_FixedRows = newFixedRows;
    unsigned const visible = (unsigned)m_RowEdges.size() - newFixedRows;
    if (newItemCount <= visible)
    {
        // Everything fits: value 0 and the bar hidden.
        m_ScrollBar->SetValue(0.0f);
        m_ScrollBar->m_Flags =
            (unsigned char)(m_ScrollBar->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        MarkDirty(true, true);
        return;
    }
    m_ScrollBar->m_Flags = (unsigned char)(m_ScrollBar->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    // The range converts as signed, the page as unsigned.
    m_ScrollBar->SetRange(0.0f, (float)(int)newItemCount);
    m_ScrollBar->SetPage((float)(
        (unsigned)m_RowEdges.size() - m_FixedRows));
    m_ScrollBar->SetStep(1.0f);
    MarkDirty(true, true);
}

int CUIScrollTable::GetFirstItem()
{
    // FUN_0058f730
    return (int)m_ScrollBar->GetValue();
}

void CUIScrollTable::SetCallback(UIScrollTableCallback newCallback, void* context)
{
    // FUN_0058f740
    m_Callback = newCallback;
    m_CallbackContext = context;
    if (newCallback == nullptr)
        return;
    int const first = (int)m_ScrollBar->GetValue();
    newCallback(m_CallbackContext, first, (unsigned)m_RowEdges.size() - m_FixedRows);
}

void CUIScrollTable::SetScrollBarGap(float gap)
{
    // FUN_0058f810.
    m_ScrollBarGap = gap;
    if (m_ScrollBar == nullptr)
        return;
    Vector local;
    local.x = (float)((double)gap + m_NormWidth);
    local.y = 0.0f;
    local.z = 0.0f;
    Vector offset;
    UIFastTableMath()->TransformMatrix(offset, m_Orientation,
                                       local);
    m_ScrollBar->SetOffset(offset.x, offset.y, offset.z);
    m_ScrollBar->SetTransform(&m_Placement);
}

bool CUIScrollTable::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_0058f8b0: the own scrollbar's value change goes to the callback; the base class's
    // horizontal bar (+0x3f4) is swallowed; anything else is BaseRichTextWin's.
    if (msg == WIN_MSG_SCROLL)
    {
        if (a == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBar))
        {
            if (m_Callback != nullptr)
            {
                int const first = (int)m_ScrollBar->GetValue();
                m_Callback(m_CallbackContext, first,
                         (unsigned)m_RowEdges.size() - m_FixedRows);
            }
            return true;
        }
        if (a == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarH))
            return true;
    }
    return CBaseRichTextWin::ProcessMessage(msg, a, b);
}
