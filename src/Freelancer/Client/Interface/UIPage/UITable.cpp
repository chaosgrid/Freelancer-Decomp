// UITable: row and column edges, per-cell rich text windows, selection and drawing of the
// PAGE_*.txt grid widget. Declared in UITable.h.
//
// Retail: freelancer.exe, class UITable.

#include "UITable.h"

#include "Interface/Controls/RichDisplay.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"

#include <math.h>

// Helpers local to this file.
namespace
{
    // DAT_0067da38 -- this TU's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_UITableMath = nullptr;

    CI3DMathEngine* UITableMath()
    {
        if (g_UITableMath == nullptr)
            g_UITableMath = Acquire3DMathEngine();
        return g_UITableMath;
    }

    // .data DAT_006156a8 / DAT_006156ac / DAT_006156b0, read only by the constructor and never
    // written. R, G, B, A byte order.
    unsigned char const g_UITableFrameRGBA[4] = {0x00, 0xff, 0x00, 0xff};
    unsigned char const g_UITableSelectedRGBA[4] = {0xa0, 0x00, 0x00, 0xa0};
    unsigned char const g_UITableHoveredRGBA[4] = {0x80, 0x80, 0x80, 0x80};

    // The seven render states both halves of Draw set.
    void UITableSetDrawStates()
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    }

    // The mouse ray scaled onto the table's z plane (the quotient stays double), then taken into
    // table space through the +0xf4 inverse.
    Vector UITableRayToLocal(CUITable const* table, Vector const* ray)
    {
        double const scale = (double)table->GetPosition().z / ray->z;
        Vector scaled;
        scaled.x = (float)(ray->x * scale);
        scaled.y = (float)(ray->y * scale);
        scaled.z = (float)(ray->z * scale);
        Vector local;
        UITableMath()->TransformXform(local, table->m_InverseTransform, scaled);
        return local;
    }

    // Draw's highlight quad for row Row.
    void UITableDrawRowQuad(CUITable const* table, unsigned char const* rgba, unsigned row)
    {
        Win3DColor4Ubv(rgba);
        Win3DBegin(WIN3D_QUADS);
        Win3DVertex3f(table->m_ColumnEdges[0], table->m_RowEdges[row], 0.0f);
        Win3DVertex3f(table->m_Width, table->m_RowEdges[row], 0.0f);
        if (row + 1 < table->m_RowEdges.size())
        {
            Win3DVertex3f(table->m_Width, table->m_RowEdges[row + 1], 0.0f);
            Win3DVertex3f(table->m_ColumnEdges[0], table->m_RowEdges[row + 1], 0.0f);
        }
        else
        {
            Win3DVertex3f(table->m_Width, -table->m_Height, 0.0f);
            Win3DVertex3f(table->m_ColumnEdges[0], -table->m_Height, 0.0f);
        }
        Win3DEnd();
    }
} // namespace

// DAT_0067da00.
CWinfactory<CUITable> g_UITableFactory("UITable");

CUITable::CUITable()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_FieldC4(1)
    , m_Selected(0)
    , m_SelectedRow(0)
    , m_Hovered(0)
    , m_HoveredRow(0)
    , m_GrabDistance(0.004f)
    , m_ColumnsResizable(1)
    , m_RowsResizable(1)
    , m_DragArmed(0)
    , m_Dragging(0)
    , m_DragColumn(0)
    , m_DragEdge(0)
    , m_DragOffset(0.0f)
{
    // FUN_00597cd0.
    TransformSetIdentity(m_InverseTransform);
    for (int i = 0; i < 4; ++i)
    {
        m_FrameRGBA[i] = g_UITableFrameRGBA[i];
        m_HoveredRGBA[i] = g_UITableHoveredRGBA[i];
        m_SelectedRGBA[i] = g_UITableSelectedRGBA[i];
    }
    m_RowResizeCursor = static_cast<HCURSOR>(
        LoadImageA(nullptr, MAKEINTRESOURCEA(32645), IMAGE_CURSOR, 0, 0, LR_SHARED));
    m_ColumnResizeCursor = static_cast<HCURSOR>(
        LoadImageA(nullptr, MAKEINTRESOURCEA(32644), IMAGE_CURSOR, 0, 0, LR_SHARED));
    m_DefaultCursor = GetCursor();
}

CUITable::~CUITable()
{
    // FUN_00597ed0.
}

bool CUITable::SetColumnEdge(unsigned index, float x)
{
    // FUN_00597ff0
    if (index == 0 || m_ColumnEdges.empty() || index >= m_ColumnEdges.size())
        return false;
    unsigned const prev = index - 1;
    unsigned count = 2;
    if (prev + 2 > m_ColumnEdges.size())
        count = (unsigned)m_ColumnEdges.size() - prev;
    float const gap2 = m_GrabDistance + m_GrabDistance;
    float const lo = gap2 + m_ColumnEdges[prev];
    float const next = index + 1 == m_ColumnEdges.size() ? m_Width : m_ColumnEdges[index + 1];
    float const hi = next - gap2;
    if (x < lo)
        x = lo;
    else if (x > hi)
        x = hi;
    if (x != m_ColumnEdges[index])
    {
        m_ColumnEdges[index] = x;
        Layout(0, 0, prev, count);
    }
    return true;
}

bool CUITable::SetRowEdge(unsigned index, float y)
{
    // FUN_00598100
    if (index == 0 || m_RowEdges.empty() || index >= m_RowEdges.size())
        return false;
    unsigned const prev = index - 1;
    unsigned count = 2;
    if (prev + 2 > m_RowEdges.size())
        count = (unsigned)m_RowEdges.size() - prev;
    float const gap2 = m_GrabDistance + m_GrabDistance;
    float const lo = m_RowEdges[prev] - gap2;
    // x87: the lower limit stays double. Retail bug kept: for the last edge retail adds +Height,
    // not -Height, so the limit is above every edge, the first test always clamps to it and the
    // second clamps to Lo; the last row edge only ever lands on Lo.
    double const hi = (double)(index + 1 == m_RowEdges.size() ? m_Height
                                                                        : m_RowEdges[index + 1])
                      + gap2;
    if (y < hi)
        y = (float)hi;
    else if (y > lo)
        y = lo;
    if (m_RowEdges[index] != y)
    {
        m_RowEdges[index] = y;
        Layout(prev, count, 0, 0);
    }
    return true;
}

void CUITable::Layout(unsigned rowStart, unsigned rowCount, unsigned colStart, unsigned colCount)
{
    // FUN_00598210
    if (m_RowEdges.empty() || rowStart >= m_RowEdges.size())
        return;
    if (m_ColumnEdges.empty() || colStart >= m_ColumnEdges.size())
        return;
    if (rowCount == 0)
        rowCount = (unsigned)m_RowEdges.size() - rowStart;
    if (colCount == 0)
        colCount = (unsigned)m_ColumnEdges.size() - colStart;
    unsigned const rowEnd = rowStart + rowCount;
    unsigned const colEnd = colStart + colCount;
    for (unsigned row = rowStart; row < rowEnd; ++row)
    {
        // Height of the row: to the next edge, the last one to -Height.
        float const rowHeight = row < (unsigned)m_RowEdges.size() - 1
                                    ? m_RowEdges[row] - m_RowEdges[row + 1]
                                    : m_RowEdges[row] + m_Height;
        for (unsigned col = colStart; col < colEnd; ++col)
        {
            // The element address, or 0 when either index or the flat index is out of range.
            // Retail (0059837b `xor esi,esi`, 0059837d `cmp [esi],0`) reads the element through
            // that null address; the port skips the cell, as it skips an empty one.
            CBaseRichTextWin** cell = nullptr;
            if (row < m_RowEdges.size() && col < m_ColumnEdges.size())
            {
                unsigned const flat = (unsigned)m_ColumnEdges.size() * row + col;
                if (flat < m_Cells.size())
                    cell = &m_Cells[flat];
            }
            if (cell == nullptr || *cell == nullptr)
                continue;

            // Cell transform = this transform * (identity, (column edge, row edge, 0)).
            Transform offset;
            Win3DIdentityRotation3X3(&offset.rotation);
            offset.translation = {m_ColumnEdges[col], m_RowEdges[row], 0.0f};
            Transform world;
            UITableMath()->MulTransform(world, m_Placement,
                                        offset);
            Transform const copy = world;
            (*cell)->SetTransform(&copy);

            float const columnWidth = col < (unsigned)m_ColumnEdges.size() - 1
                                          ? m_ColumnEdges[col + 1] - m_ColumnEdges[col]
                                          : m_Width - m_ColumnEdges[col];
            (*cell)->SetNormSize(columnWidth, rowHeight);
            (*cell)->EnsureSurface();
        }
    }
}

bool CUITable::Create(CWin3D* newParent, void* data)
{
    // LAB_00598490
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    if (data != nullptr)
    {
        // UIPayloadTable: {Right, Bottom, rows, columns}.
        float const* const size = static_cast<float const*>(data);
        int const* const counts = static_cast<int const*>(data);
        m_Width = size[0];
        m_Height = size[1];
        m_RowEdges.resize((unsigned)counts[2], 0.0f);
        m_ColumnEdges.resize((unsigned)counts[3], 0.0f);
        m_Cells.resize((unsigned)counts[3] * (unsigned)counts[2],
                     nullptr);
        UITableRow const prototype(1, 1);
        m_Rows.resize((unsigned)counts[2], prototype);
    }

    // Evenly spaced edges: rows going down from 0, columns going right from 0. No Layout here.
    if (m_ColumnEdges.size() <= 0 || m_RowEdges.empty() || m_RowEdges.size() <= 0)
        return true;

    float const rowStep = (float)(
        m_Height / (double)(unsigned)m_RowEdges.size());
    float const columnStep = (float)(
        m_Width / (double)(unsigned)m_ColumnEdges.size());
    for (unsigned i = 0; !m_RowEdges.empty() && i < m_RowEdges.size(); ++i)
        m_RowEdges[i] = (float)(-((double)i * rowStep));
    for (unsigned i = 0; !m_ColumnEdges.empty() && i < m_ColumnEdges.size(); ++i)
        m_ColumnEdges[i] = (float)((double)i * columnStep);
    return true;
}

void CUITable::SetTransform(Transform const* newXform)
{
    // LAB_005987e0: both setters are virtual calls; then the inverse and a full Layout.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    float w = 0.0f;
    Transform inverse;
    UITableMath()->GeneralInverse(inverse, w, m_Placement);
    m_InverseTransform = inverse;
    Layout(0, 0, 0, 0);
}

void CUITable::SetPosition(Vector const* newPosition)
{
    // LAB_00598850.
    m_Position = *newPosition;
    float w = 0.0f;
    Transform inverse;
    UITableMath()->GeneralInverse(inverse, w, m_Placement);
    m_InverseTransform = inverse;
    Layout(0, 0, 0, 0);
}

void CUITable::Update()
{
    // LAB_005988c0.
    CWin3D::Update();

    if (Win3DGetCapture() == this && m_Dragging != 0)
    {
        // Dragging an edge: follow the mouse with the grab offset kept.
        Vector ray;
        Win3DGetMouseRay(&ray);
        Vector const local = UITableRayToLocal(this, &ray);
        if (m_DragColumn != 0)
        {
            SetColumnEdge(m_DragEdge, local.x + m_DragOffset);
            SetCursor(m_ColumnResizeCursor);
        }
        else
        {
            SetRowEdge(m_DragEdge, local.y + m_DragOffset);
            SetCursor(m_RowResizeCursor);
        }
        return;
    }
    if (Win3DGetCapture() != nullptr)
        return;

    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = UITableRayToLocal(this, &ray);
    m_Hovered = 0;
    m_DragArmed = 0;
    m_Dragging = 0;
    // Outside the table: nothing more, no SetCursor either.
    if (!(local.x >= 0.0f))
        return;
    if (!(local.x < m_Width))
        return;
    if (!(local.y <= 0.0f))
        return;
    float const bottom = -m_Height;
    if (!(local.y > bottom))
        return;

    if (m_ColumnsResizable != 0)
    {
        for (unsigned i = 1; !m_ColumnEdges.empty() && i < m_ColumnEdges.size(); ++i)
        {
            float const edge = m_ColumnEdges[i];
            if (!(m_GrabDistance > fabs((double)local.x - edge)))
                continue;

            SetCursor(m_ColumnResizeCursor);
            m_DragEdge = i;
            m_DragArmed = 1;
            m_DragOffset = edge - local.x;
            m_DragColumn = 1;
            return;
        }
    }

    unsigned i = 0;
    while (!m_RowEdges.empty() && i < m_RowEdges.size())
    {
        float const edge = m_RowEdges[i];
        float const next = i + 1 < m_RowEdges.size() ? m_RowEdges[i + 1] : bottom;
        if (m_RowsResizable != 0 && i > 0
            && m_GrabDistance > fabs((double)local.y - edge))
        {
            SetCursor(m_RowResizeCursor);
            m_DragEdge = i;
            m_DragColumn = 0;
            m_DragOffset = edge - local.y;
            m_DragArmed = 1;
            return;
        }
        // Above this edge, at or below the next one, or unordered: next row.
        if (!(local.y <= edge) || !(local.y > next))
        {
            ++i;
            continue;
        }
        if (!m_RowEdges.empty() && i < m_RowEdges.size() && m_Rows[i].hoverable != 0)
        {
            m_HoveredRow = i;
            m_Hovered = 1;
        }
        break;
    }
    SetCursor(m_DefaultCursor);
}

void CUITable::Draw()
{
    // FUN_00598c40
    Win3DBindModelview(nullptr, &m_Placement);
    UITableSetDrawStates();
    if (m_Selected != 0)
        UITableDrawRowQuad(this, m_SelectedRGBA, m_SelectedRow);
    if (m_Hovered != 0)
        UITableDrawRowQuad(this, m_HoveredRGBA, m_HoveredRow);

    DrawChildren();

    Win3DBindModelview(nullptr, &m_Placement);
    UITableSetDrawStates();
    Win3DColor4Ubv(m_FrameRGBA);
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(0.0f, 0.0f, 0.0f);
    Win3DVertex3f(m_Width, 0.0f, 0.0f);
    Win3DVertex3f(m_Width, -m_Height, 0.0f);
    Win3DVertex3f(0.0f, -m_Height, 0.0f);
    Win3DEnd();
    Win3DBegin(WIN3D_LINES);
    for (unsigned i = 0; !m_RowEdges.empty() && i < m_RowEdges.size(); ++i)
    {
        Win3DVertex3f(0.0f, m_RowEdges[i], 0.0f);
        Win3DVertex3f(m_Width, m_RowEdges[i], 0.0f);
    }
    for (unsigned i = 0; !m_ColumnEdges.empty() && i < m_ColumnEdges.size(); ++i)
    {
        Win3DVertex3f(m_ColumnEdges[i], 0.0f, 0.0f);
        Win3DVertex3f(m_ColumnEdges[i], -m_Height, 0.0f);
    }
    Win3DEnd();
}

bool CUITable::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00599090
    if (event->button == WIN3D_MOUSE_LEFT)
    {
        if (event->action == WIN3D_MOUSE_PRESS)
        {
            if (m_Hovered != 0)
            {
                // Press on the hovered row: select it when it is both selectable and hoverable.
                unsigned const row = m_HoveredRow;
                if (!m_RowEdges.empty() && row < m_RowEdges.size() && m_Rows[row].selectable != 0
                    && m_Rows[row].hoverable != 0)
                {
                    m_SelectedRow = row;
                    m_Selected = 1;
                }
                return true;
            }
            if (m_DragArmed != 0)
            {
                // Press on an edge: take the capture and start dragging.
                CWin3D::PushCapture(this);
                m_Dragging = 1;
                return true;
            }
        }
        else if (Win3DGetCapture() == this && m_Dragging != 0)
        {
            m_Dragging = 0;
            CWin3D::RemoveCapture(this);
            return true;
        }
    }
    // Bubble to the parent, false at the root.
    if (m_Parent != nullptr)
        return m_Parent->MouseEvent(event);
    return false;
}

bool CUITable::HitTest(Vector const* ray)
{
    // LAB_00599160: the given ray on the table plane, in table space, inside
    // [0, Width) x (-Height, 0].
    Vector const local = UITableRayToLocal(this, ray);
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
