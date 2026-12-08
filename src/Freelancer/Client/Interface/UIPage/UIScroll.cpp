// UIScroll and UICycle: drawing, mouse handling and value changes of the PAGE_*.txt scrollbar
// and cycle widgets. Declared in UIScroll.h.
//
// Retail: freelancer.exe, classes UIScroll and UICycle.

#include "UIScroll.h"

#include "Common/Csys.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Interface/Controls/UIPulse.h"
#include "Common/Graphics/ShapeDB.h"
#include "UIPage.h"
#include "UIPageDesc.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // DAT_0067d9fc -- UIScroll's own lazily acquired 3DMathEngine, not the UI_PAGE widgets'
    // DAT_0067dbc0.
    CI3DMathEngine* g_UIScrollMath = nullptr;

    CI3DMathEngine* UIScrollMath()
    {
        if (g_UIScrollMath == nullptr)
            g_UIScrollMath = Acquire3DMathEngine();
        return g_UIScrollMath;
    }

    // DAT_0067d9e0 — the one-time UITextures.ini load latch in the ctor.
    bool g_ScrollShapesLoaded = false;
    // DAT_0067d9e4 / DAT_0067d9e8 / DAT_0067d9ec.
    TexShape const* g_ScrollArrowShape = nullptr;
    TexShape const* g_ScrollTopBottomShape = nullptr;
    TexShape const* g_ScrollMidShape = nullptr;

    // FUN_00595730 — ShapeDB::Find on DAT_0067d9c8: the named shape, or a warning and null.
    TexShape const* ScrollShapeFind(char const* name)
    {
        return g_UIShapeDB.Find(name, g_ShapeDBHeaderLower);
    }

    // The thumb placement Relayout shares between both orientations. x87: Track is a float,
    // Pos stays double.
    void ScrollThumbSpan(float track, float rangeMin, float rangeMax, float value, float page,
                         bool stepMode, double* outPos, float* outThumb)
    {
        // Equal: thumb = whole track, position 0.
        if (rangeMax == rangeMin)
        {
            *outPos = 0.0;
            *outThumb = track;
            return;
        }
        float const range = (float)((double)rangeMax - rangeMin);
        double pos = ((double)value - rangeMin) * track / range;
        float thumb = (float)((double)track * page / range);
        if (thumb < 0.01f)
            thumb = 0.01f;
        if (stepMode)
            thumb = 0.0f;
        // Pos is kept when Thumb + Pos <= Track (or unordered).
        if ((double)thumb + pos > (double)track)
            pos = (double)track - thumb;
        *outPos = pos;
        *outThumb = thumb;
    }

    // DAT_005d3e94 -- the thumb's end-cap length along the track.
    float const SCROLL_THUMB_CAP = 0.002f;
    // The auto-repeat delay both MouseEvents arm after an arrow press.
    float const SCROLL_REPEAT_DELAY = 0.3f;
    // UICycle's auto-repeat interval.
    float const CYCLE_REPEAT_INTERVAL = 0.1f;
    // DAT_005d3ee0 -- the step-mode track click moves a tenth of the range.
    float const SCROLL_TRACK_STEP_FRACTION = 0.1f;

    // A point inside a part rect: x0 <= X <= x1 and y1 <= Y <= y0, false when unordered.
    bool ScrollRectContains(ScrollHitRect const& rect, float x, float y)
    {
        return x >= rect.x0 && x <= rect.x1 && y <= rect.y0 && y >= rect.y1;
    }

    // The control's own box: 0 <= X < Width and -Height < Y <= 0.
    bool ScrollInsideBox(float x, float y, float width, float height)
    {
        if (!(x >= 0.0f))
            return false;
        if (!(x < width))
            return false;
        if (!(y <= 0.0f))
            return false;
        return -height < y;
    }
} // namespace

// FUN_00595400 -- called at WinMain shutdown. The latch itself is left set, as in retail.
void UIScrollClearShapes()
{
    if (g_ScrollShapesLoaded)
        g_UIShapeDB.Clear();
}

CUIScroll::CUIScroll()
    : m_Active(true)
    , m_CustomColorFlag(false)
    , m_Width(0.0f)
    , m_Height(0.0f)
    , m_ArrowSize(0.0f)
    , m_StepMode(false)
    , m_DragPart(-1)
    , m_RepeatTimer(0.0f)
    , m_RangeMin(0.0f)
    , m_RangeMax(0.0f)
    , m_Value(0.0f)
    , m_Page(0.0f)
    , m_Step(0.0f)
    , m_Dragging(false)
    , m_DragOffset(0.0f)
    , m_DefaultPage(0.0f)
    , m_Horizontal(false)
{
    // FUN_00595420.
    memcpy(m_CustomColor, &g_NNPaletteGrey, sizeof(m_CustomColor));
    ScrollHitRect* const rects[5] = { &m_TopArrow, &m_BottomArrow, &m_TrackBefore, &m_TrackAfter,
                                       &m_Thumb };
    for (int index = 0; index < 5; ++index)
    {
        rects[index]->x0 = 0.0f;
        rects[index]->y0 = 0.0f;
        rects[index]->x1 = 0.0f;
        rects[index]->y1 = 0.0f;
        rects[index]->Hot = false;
    }
    for (int index = 0; index < 12; ++index)
        (&m_InverseLayout.rotation.e[0][0])[index] = 0.0f;
    m_InverseLayout.rotation.e[0][0] = 1.0f;
    m_InverseLayout.rotation.e[1][1] = 1.0f;
    m_InverseLayout.rotation.e[2][2] = 1.0f;
    m_ScrollOffset = {0.0f, 0.0f, 0.0f};
    m_DefaultPage = m_Page;

    if (!g_ScrollShapesLoaded)
    {
        g_ScrollShapesLoaded = true;
        g_UIShapeDB.Load("Interface\\UI\\UITextures.ini", DALib::g_Data);
        g_ScrollArrowShape = ScrollShapeFind("HUD_sliderarrow");
        g_ScrollTopBottomShape = ScrollShapeFind("HUD_slidertextopbottom");
        g_ScrollMidShape = ScrollShapeFind("HUD_slidertexmid");
    }

    unsigned long const idleColor = g_NNPaletteCyan;
    m_ArrowIdleColor = idleColor;
    m_ArrowHotColor = idleColor;
    m_BarIdleColor = idleColor;
    m_BarHotColor = idleColor;

    m_HitRects.reserve(5);
    m_HitRects.push_back(&m_TopArrow);
    m_HitRects.insert(m_HitRects.end(), 1, &m_BottomArrow);
    m_HitRects.insert(m_HitRects.end(), 1, &m_Thumb);
}

CUIScroll::~CUIScroll()
{
    // FUN_00595800.
}

void CUIScroll::SetPosition(Vector const* newPosition)
{
    // LAB_00595f90 (RET 4): NewPosition + (offset + scroll offset), then the inverse into
    // +0x3dc. x87: the X and Y sums stay double; Z's sum is rounded to float first.
    double const sumX = (double)m_Offset.x + m_ScrollOffset.x;
    double const sumY = (double)m_Offset.y + m_ScrollOffset.y;
    float const sumZ = (float)((double)m_Offset.z + m_ScrollOffset.z);
    Vector local;
    local.x = (float)(sumX + newPosition->x);
    local.y = (float)((double)newPosition->y + sumY);
    local.z = (float)((double)newPosition->z + sumZ);
    CWinControl::SetPosition(&local);

    Transform inverse;
    float scratch = 0.0f;
    UIScrollMath()->GeneralInverse(inverse, scratch,
                                   m_Placement);
    m_InverseLayout = inverse;
}

bool CUIScroll::Create(CWin3D* newParent, void* payload)
{
    // FUN_00595e90 (RET 8).
    bool const result = CWin3D::Create(newParent, nullptr);
    if (payload != nullptr)
    {
        UIPayloadScrollCycle const* desc = static_cast<UIPayloadScrollCycle const*>(payload);
        m_Width = desc->Right;
        m_Height = desc->Bottom;
        m_RangeMin = desc->RangeMin;
        m_RangeMax = desc->RangeMax;
        m_Page = desc->Page;
        m_Step = desc->Step;
        m_Horizontal = desc->Flag != 0;
        m_DefaultPage = desc->Page;
    }

    // Height when Height <= Width (or unordered), else Width; times 0.2 in double.
    float const shorter = (m_Height > m_Width) ? m_Width : m_Height;
    m_ArrowSize = (float)((double)shorter * 0.2);
    Relayout();
    return result;
}

void CUIScroll::Relayout()
{
    // FUN_00595840. Step mode shrinks the range by one while the thumb is placed and restores
    // it at the end.
    bool const step = m_StepMode;
    if (m_Horizontal)
    {
        // Arrows at both ends along X.
        float const lead = static_cast<float>(static_cast<double>(m_Height) + m_ArrowSize);
        double const tail = static_cast<double>(m_Width) - m_Height - m_ArrowSize;
        double arrows;
        if (step)
        {
            m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) - 1.0);
            arrows = static_cast<double>(m_Height) * 4.0;
        }
        else
        {
            arrows = static_cast<double>(m_Height) + m_Height;
        }
        float const track = static_cast<float>((m_Width - arrows) -
                                               (static_cast<double>(m_ArrowSize) + m_ArrowSize));
        double pos = 0.0;
        float thumb = 0.0f;
        ScrollThumbSpan(track, m_RangeMin, m_RangeMax, m_Value, m_Page, step, &pos, &thumb);

        if (step)
        {
            m_Thumb.x1 = static_cast<float>(static_cast<double>(m_Height) + m_Height + pos + lead);
            m_Thumb.x0 = static_cast<float>(pos + lead);
        }
        else
        {
            m_Thumb.x0 = static_cast<float>(lead + pos);
            m_Thumb.x1 = static_cast<float>(thumb + pos + lead);
        }
        m_Thumb.y0 = 0.0f;
        m_Thumb.y1 = -m_Height;

        m_TopArrow.x0 = 0.0f;
        m_TopArrow.x1 = m_Height;
        m_TopArrow.y0 = 0.0f;
        m_TopArrow.y1 = -m_Height;

        m_BottomArrow.y0 = 0.0f;
        m_BottomArrow.x0 = static_cast<float>(static_cast<double>(m_Width) - m_Height);
        m_BottomArrow.x1 = m_Width;
        m_BottomArrow.y1 = -m_Height;

        m_TrackBefore.x0 = lead;
        m_TrackBefore.x1 = m_Thumb.x0;
        m_TrackBefore.y0 = 0.0f;
        m_TrackBefore.y1 = -m_Height;

        m_TrackAfter.y0 = 0.0f;
        m_TrackAfter.x0 = m_Thumb.x1;
        m_TrackAfter.x1 = static_cast<float>(tail);
        m_TrackAfter.y1 = -m_Height;
    }
    else
    {
        // Arrows at both ends along -Y.
        float const lead = static_cast<float>(static_cast<double>(m_Width) + m_ArrowSize);
        double const tail = static_cast<double>(m_Height) - m_Width - m_ArrowSize;
        double arrows;
        if (step)
        {
            m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) - 1.0);
            arrows = static_cast<double>(m_Width) * 4.0;
        }
        else
        {
            arrows = static_cast<double>(m_Width) + m_Width;
        }
        float const track = static_cast<float>((m_Height - arrows) -
                                               (static_cast<double>(m_ArrowSize) + m_ArrowSize));
        double pos = 0.0;
        float thumb = 0.0f;
        ScrollThumbSpan(track, m_RangeMin, m_RangeMax, m_Value, m_Page, step, &pos, &thumb);

        if (step)
        {
            m_Thumb.x1 = m_Width;
            m_Thumb.y1 = static_cast<float>(-(static_cast<double>(m_Width) + m_Width + pos + lead));
            m_Thumb.y0 = static_cast<float>(-(pos + lead));
        }
        else
        {
            m_Thumb.y0 = static_cast<float>(-(pos + lead));
            m_Thumb.x1 = m_Width;
            m_Thumb.y1 = static_cast<float>(-(thumb + pos + lead));
        }
        m_Thumb.x0 = 0.0f;

        m_TopArrow.x0 = 0.0f;
        m_TopArrow.x1 = m_Width;
        m_TopArrow.y0 = 0.0f;
        m_TopArrow.y1 = -m_Width;

        m_BottomArrow.x0 = 0.0f;
        m_BottomArrow.y0 = static_cast<float>(-(static_cast<double>(m_Height) - m_Width));
        m_BottomArrow.x1 = m_Width;
        m_BottomArrow.y1 = -m_Height;

        m_TrackBefore.x0 = 0.0f;
        m_TrackBefore.y0 = -lead;
        m_TrackBefore.x1 = m_Width;
        m_TrackBefore.y1 = m_Thumb.y0;

        m_TrackAfter.x0 = 0.0f;
        m_TrackAfter.y0 = m_Thumb.y1;
        m_TrackAfter.x1 = m_Width;
        m_TrackAfter.y1 = static_cast<float>(-tail);
    }

    if (m_StepMode)
        m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) + 1.0);
}

void CUIScroll::ClampValues()
{
    // FUN_00595ca0.
    if (m_RangeMin > m_RangeMax)
        m_RangeMin = m_RangeMax;
    double const span = static_cast<double>(m_RangeMax) - m_RangeMin;
    if (span < m_Page)
    {
        if (m_StepMode)
            m_Page = 1.0f;
        else
            m_Page = static_cast<float>(span);
    }
    if (m_Page < 0.0f)
        m_Page = 0.0f;
    if (m_Value < m_RangeMin)
        m_Value = m_RangeMin;
    double const last = static_cast<double>(m_RangeMax) - m_Page;
    if (last < m_Value)
        m_Value = static_cast<float>(last);
}

void CUIScroll::SetRange(float minimum, float maximum)
{
    // FUN_00595d60.
    m_RangeMin = minimum;
    m_RangeMax = maximum;
    ClampValues();
    Relayout();
}

void CUIScroll::GetRange(float* outMin, float* outMax) const
{
    // FUN_00595d90.
    *outMin = m_RangeMin;
    *outMax = m_RangeMax;
}

bool CUIScroll::SetValue(float value)
{
    // FUN_00595db0.
    m_Value = value;
    ClampValues();
    Relayout();
    return true;
}

bool CUIScroll::SetPage(float page)
{
    // FUN_00595de0.
    m_Page = page;
    m_DefaultPage = page;
    ClampValues();
    Relayout();
    return true;
}

bool CUIScroll::SetStep(float step)
{
    // FUN_00595e10.
    m_Step = step;
    ClampValues();
    Relayout();
    return true;
}

void CUIScroll::SetSize(float width, float height)
{
    // FUN_00595e30.
    m_Width = width;
    m_Height = height;
    if (height > width)
        m_ArrowSize = static_cast<float>(static_cast<double>(width) * 0.2);
    else
        m_ArrowSize = static_cast<float>(static_cast<double>(height) * 0.2);
    Relayout();
}

void CUIScroll::SetArrowColors(unsigned long const* idle, unsigned long const* hot)
{
    // FUN_00595f30.
    m_ArrowIdleColor = *idle;
    m_ArrowHotColor = *hot;
}

void CUIScroll::SetBarColors(unsigned long const* idle, unsigned long const* hot)
{
    // FUN_00595f50.
    m_BarIdleColor = *idle;
    m_BarHotColor = *hot;
}

void CUIScroll::SetScrollOffset(Vector const* offset)
{
    // FUN_005972d0: old position - old offset + new offset, handed to WinControl::SetPosition
    // directly (not through the vftable). x87: Z's difference is rounded to float first; X and
    // Y stay double.
    float const oldX = m_ScrollOffset.x;
    float const oldY = m_ScrollOffset.y;
    float const oldZ = m_ScrollOffset.z;
    m_ScrollOffset = *offset;
    float const deltaZ = (float)((double)m_Placement.translation.z - oldZ);
    Vector moved;
    moved.x = (float)((double)m_Placement.translation.x - oldX + m_ScrollOffset.x);
    moved.y = (float)((double)m_Placement.translation.y - oldY + m_ScrollOffset.y);
    moved.z = (float)((double)deltaZ + m_ScrollOffset.z);
    CWinControl::SetPosition(&moved);
}

Vector CUIScroll::RayToLocal(Vector const* ray) const
{
    // The ray scaled onto the z = Position.z plane (the quotient stays double), then through the
    // +0x3dc inverse.
    double const scale = (double)m_Placement.translation.z / ray->z;
    Vector scaled;
    scaled.x = (float)(ray->x * scale);
    scaled.y = (float)(ray->y * scale);
    scaled.z = (float)(ray->z * scale);
    Vector local;
    UIScrollMath()->TransformXform(local, m_InverseLayout, scaled);
    return local;
}

Vector CUIScroll::RayToLocalViaHUD(Vector const* ray) const
{
    // As RayToLocal, but the transform goes through HUD_Target_Base's math engine
    // (DAT_00674b1c), not DAT_0067d9fc.
    double const scale = (double)m_Placement.translation.z / ray->z;
    Vector scaled;
    scaled.x = (float)(ray->x * scale);
    scaled.y = (float)(ray->y * scale);
    scaled.z = (float)(ray->z * scale);
    Vector local;
    HUDTransformPoint(&m_InverseLayout, &local, &scaled);
    return local;
}

void CUIScroll::NotifyParent()
{
    // Inlined at every site in retail.
    if (m_Parent == nullptr)
        return;
    m_Parent->ProcessMessage(WIN_MSG_SCROLL, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
    CWinControl* const owner = m_Parent->AsWinControl();
    if (owner == nullptr)
        return;
    owner->SetProperty(WIN_NOTIFY_SCROLL_VALUE, reinterpret_cast<uintptr_t>(this),
                       (uintptr_t)static_cast<int>(m_Value));
}

bool CUIScroll::HitTest(Vector const* ray)
{
    // LAB_005971e0 (RET 4).
    Vector const local = RayToLocal(ray);
    if (!ScrollInsideBox(local.x, local.y, m_Width, m_Height))
        return false;
    if (m_Parent != nullptr)
    {
        CWinControl* const owner = m_Parent->AsWinControl();
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_HOVER, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }
    return true;
}

void CUIScroll::Update()
{
    // LAB_00596050. A dragged thumb stays hot.
    CWin3D::Update();
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocal(&ray);
    for (size_t index = 0; index < m_HitRects.size(); ++index)
    {
        ScrollHitRect* const rect = m_HitRects[index];
        rect->Hot = ScrollRectContains(*rect, local.x, local.y);
    }
    if (m_Dragging)
        m_Thumb.Hot = true;
}

void CUIScroll::BeginDraw()
{
    Win3DBindModelview(nullptr, &m_Placement);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
}

void CUIScroll::DrawArrowVertical(ScrollHitRect const* rect, bool draw, bool up)
{
    // FUN_00596140 (RET 0xc).
    Win3DBindTexture(g_ScrollArrowShape->GetGPUHandle(0));
    if (draw)
    {
        if (rect->Hot)
        {
            unsigned long pulse = m_BarHotColor;
            NNUIPulseBlendFromARGB(&pulse, pulse);
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
        }
        else
        {
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
        }
        Win3DBegin(WIN3D_TRIANGLES);
        float const midX = (float)(((double)rect->x1 + rect->x0) * 0.5);
        if (up)
        {
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y1, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y1, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(midX, rect->y0, 0.0f);
        }
        else
        {
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x1, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(midX, rect->y1, 0.0f);
        }
        Win3DEnd();
    }
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(rect->Hot ? &m_BarIdleColor
                                                                     : &m_ArrowIdleColor));
}

void CUIScroll::DrawArrowHorizontal(ScrollHitRect const* rect, bool draw, bool left)
{
    // FUN_005962c0 (RET 0xc).
    Win3DBindTexture(g_ScrollArrowShape->GetGPUHandle(0));
    if (draw)
    {
        if (rect->Hot)
        {
            unsigned long pulse = m_BarHotColor;
            NNUIPulseBlendFromARGB(&pulse, pulse);
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
        }
        else
        {
            Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
        }
        Win3DBegin(WIN3D_TRIANGLES);
        float const midY = (float)(((double)rect->y0 + rect->y1) * 0.5);
        if (left)
        {
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y0, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x1, rect->y1, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x0, midY, 0.0f);
        }
        else
        {
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(rect->x0, rect->y0, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(rect->x0, rect->y1, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(rect->x1, midY, 0.0f);
        }
        Win3DEnd();
    }
    Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(rect->Hot ? &m_BarIdleColor
                                                                     : &m_ArrowIdleColor));
}

void CUIScroll::Draw()
{
    // LAB_00596450. Nothing with display option 0x16 off.
    if (GetGameOption(GAME_OPT_DRAW_SCROLL_BAR_CONTROLS) == 0)
        return;

    // The four colours are rewritten every frame: the custom colour, or DAT_00679bb0 (read four
    // times, as retail does).
    if (m_CustomColorFlag)
    {
        unsigned long custom = 0;
        memcpy(&custom, m_CustomColor, sizeof(custom));
        m_ArrowIdleColor = custom;
        m_ArrowHotColor = custom;
        m_BarIdleColor = custom;
        m_BarHotColor = custom;
    }
    else
    {
        m_ArrowIdleColor = g_NNPaletteCyan;
        m_ArrowHotColor = g_NNPaletteCyan;
        m_BarIdleColor = g_NNPaletteCyan;
        m_BarHotColor = g_NNPaletteCyan;
    }
    BeginDraw();

    ScrollHitRect const* const frame0 = &m_TrackBefore;
    ScrollHitRect const* const frame1 = &m_TrackAfter;
    if (m_Horizontal)
    {
        DrawArrowHorizontal(&m_BottomArrow, true, false);
        DrawArrowHorizontal(&m_TopArrow, true, true);
    }
    else
    {
        DrawArrowVertical(&m_BottomArrow, true, false);
        DrawArrowVertical(&m_TopArrow, true, true);
        // The track frame, drawn before the thumb in the vertical layout.
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowIdleColor));
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(frame1->x0, frame0->y0, 0.0f);
        Win3DVertex3f(frame1->x1, frame0->y0, 0.0f);
        Win3DVertex3f(frame1->x1, frame1->y1, 0.0f);
        Win3DVertex3f(frame1->x0, frame1->y1, 0.0f);
        Win3DEnd();
    }

    // The thumb: +0x418 pulsed while hot and active, else +0x410.
    if (m_Thumb.Hot && m_Active)
    {
        unsigned long pulse = m_BarHotColor;
        NNUIPulseBlendFromARGB(&pulse, pulse);
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&pulse));
    }
    else
    {
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowHotColor));
    }
    ScrollHitRect const thumb = m_Thumb;
    if (m_Horizontal)
    {
        // The middle between the two caps, then a cap at each end, each SCROLL_THUMB_CAP long.
        float const lead = static_cast<float>(static_cast<double>(thumb.x0) + SCROLL_THUMB_CAP);
        float const tail = static_cast<float>(static_cast<double>(thumb.x1) - SCROLL_THUMB_CAP);

        Win3DBindTexture(g_ScrollMidShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(lead, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(tail, thumb.y0, 0.0f);
        Win3DTexCoord2f(0.0f, 1.0f);
        Win3DVertex3f(tail, thumb.y1, 0.0f);
        Win3DTexCoord2f(0.0f, 0.0f);
        Win3DVertex3f(lead, thumb.y1, 0.0f);
        Win3DEnd();

        Win3DBindTexture(g_ScrollTopBottomShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(lead, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(thumb.x0, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 0.75f);
        Win3DVertex3f(thumb.x0, thumb.y1, 0.0f);
        Win3DTexCoord2f(1.0f, 0.75f);
        Win3DVertex3f(lead, thumb.y1, 0.0f);
        Win3DEnd();

        Win3DBindTexture(g_ScrollTopBottomShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(0.0f, 0.25f);
        Win3DVertex3f(tail, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 0.25f);
        Win3DVertex3f(thumb.x1, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(thumb.x1, thumb.y1, 0.0f);
        Win3DTexCoord2f(0.0f, 0.0f);
        Win3DVertex3f(tail, thumb.y1, 0.0f);
        Win3DEnd();

        // The track frame, drawn after the thumb in the horizontal layout.
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_ArrowIdleColor));
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(frame0->x0, frame1->y0, 0.0f);
        Win3DVertex3f(frame1->x1, frame1->y0, 0.0f);
        Win3DVertex3f(frame1->x1, frame1->y1, 0.0f);
        Win3DVertex3f(frame0->x0, frame1->y1, 0.0f);
        Win3DEnd();
    }
    else
    {
        // The same three quads along -Y.
        float const lead = static_cast<float>(static_cast<double>(thumb.y0) - SCROLL_THUMB_CAP);
        float const tail = static_cast<float>(static_cast<double>(thumb.y1) + SCROLL_THUMB_CAP);

        Win3DBindTexture(g_ScrollMidShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(0.0f, 0.0f);
        Win3DVertex3f(thumb.x0, lead, 0.0f);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(thumb.x1, lead, 0.0f);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(thumb.x1, tail, 0.0f);
        Win3DTexCoord2f(0.0f, 1.0f);
        Win3DVertex3f(thumb.x0, tail, 0.0f);
        Win3DEnd();

        Win3DBindTexture(g_ScrollTopBottomShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(thumb.x0, lead, 0.0f);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(thumb.x1, lead, 0.0f);
        Win3DTexCoord2f(1.0f, 0.75f);
        Win3DVertex3f(thumb.x1, thumb.y0, 0.0f);
        Win3DTexCoord2f(1.0f, 0.75f);
        Win3DVertex3f(thumb.x0, thumb.y0, 0.0f);
        Win3DEnd();

        Win3DBindTexture(g_ScrollTopBottomShape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(0.0f, 0.25f);
        Win3DVertex3f(thumb.x0, thumb.y1, 0.0f);
        Win3DTexCoord2f(1.0f, 0.25f);
        Win3DVertex3f(thumb.x1, thumb.y1, 0.0f);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(thumb.x1, tail, 0.0f);
        Win3DTexCoord2f(0.0f, 0.0f);
        Win3DVertex3f(thumb.x0, tail, 0.0f);
        Win3DEnd();
    }

    // Auto-repeat of a held arrow. Below zero the timer steps the value once per
    // frame (it is never re-armed here); it counts down by the frame time either way.
    if (m_DragPart == -1)
        return;
    if (m_RepeatTimer < 0.0f)
    {
        bool stepped = true;
        if (m_DragPart == 0)
            m_Value = static_cast<float>(static_cast<double>(m_Value) - m_Step);
        else if (m_DragPart == 1)
            m_Value = static_cast<float>(static_cast<double>(m_Step) + m_Value);
        else
            stepped = false;
        if (stepped)
        {
            ClampValues();
            Relayout();
            NotifyParent();
        }
    }
    m_RepeatTimer = static_cast<float>(static_cast<double>(m_RepeatTimer) -
                                      GetClientFrameTimeCapped());
}

void CUIScroll::MouseOver(Vector const* ray)
{
    // LAB_00596b90 (RET 4): while the thumb is dragged, map the mouse along the track to a
    // value (step mode: no grab offset and a truncated value), and on a change apply and notify.
    if (!m_Dragging || !m_Active)
        return;
    Vector const local = RayToLocal(ray);
    double const range = static_cast<double>(m_RangeMax) - m_RangeMin;
    double numerator = 0.0;
    double denominator = 0.0;
    if (m_Horizontal)
    {
        double const along = m_StepMode ? static_cast<double>(local.x)
                                        : static_cast<double>(local.x) + m_DragOffset;
        numerator = range * (static_cast<double>(m_TrackBefore.x0) - along);
        denominator = static_cast<double>(m_TrackBefore.x0) - m_TrackAfter.x1;
    }
    else
    {
        double const along = m_StepMode ? static_cast<double>(local.y)
                                        : static_cast<double>(local.y) + m_DragOffset;
        numerator = range * (static_cast<double>(m_TrackBefore.y0) - along);
        denominator = static_cast<double>(m_TrackBefore.y0) - m_TrackAfter.y1;
    }
    double newValue = numerator / denominator + m_RangeMin;
    if (m_StepMode)
        newValue = static_cast<double>(static_cast<int>(newValue));
    if (newValue == static_cast<double>(m_Value))
        return;
    m_Value = static_cast<float>(newValue);
    ClampValues();
    Relayout();
    NotifyParent();
}

void CUIScroll::MouseLeave(Vector const* ray)
{
    // LAB_00596d20 (RET 4).
    (void)ray;
    m_DragPart = -1;
}

bool CUIScroll::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00596d30 (RET 4).
    if (!m_Active)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;

    bool handled = false;
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocalViaHUD(&ray);
    m_DragPart = -1;
    int const kind = event->Action;
    bool const press = kind == WIN3D_MOUSE_PRESS || kind == WIN3D_MOUSE_DOUBLE_CLICK;
    if (!press && m_Parent != nullptr)
    {
        CWinControl* const owner = m_Parent->AsWinControl();
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_RELEASE, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }

    if (ScrollInsideBox(local.x, local.y, m_Width, m_Height))
    {
        if (ScrollRectContains(m_Thumb, local.x, local.y))
        {
            // Press on the thumb: start dragging it, keeping the grab offset.
            if (press)
            {
                m_Dragging = true;
                m_DragOffset = m_Horizontal ? m_Thumb.x0 - local.x : m_Thumb.y0 - local.y;
                if (Win3DGetCapture() != this)
                    CWin3D::PushCapture(this);
            }
        }
        else if (press)
        {
            bool changed = true;
            double newValue = 0.0;
            if (ScrollRectContains(m_TopArrow, local.x, local.y))
            {
                m_DragPart = 0;
                newValue = (double)m_Value - m_Step;
                m_RepeatTimer = SCROLL_REPEAT_DELAY;
            }
            else if (ScrollRectContains(m_BottomArrow, local.x, local.y))
            {
                newValue = (double)m_Step + m_Value;
                m_DragPart = 1;
                m_RepeatTimer = SCROLL_REPEAT_DELAY;
            }
            else if (ScrollRectContains(m_TrackBefore, local.x, local.y))
            {
                if (m_StepMode)
                {
                    // A tenth of the range down, truncated; one step when that is no change.
                    double const jump = (double)(int)(
                        (double)m_Value -
                        ((double)m_RangeMax - m_RangeMin) * SCROLL_TRACK_STEP_FRACTION);
                    if (jump != (double)m_Value)
                        newValue = jump;
                    else
                        newValue = (double)m_Value - 1.0;
                }
                else
                {
                    newValue = (double)m_Value - m_Page;
                }
            }
            else if (ScrollRectContains(m_TrackAfter, local.x, local.y))
            {
                if (m_StepMode)
                {
                    double const jump = (double)(int)(
                        ((double)m_RangeMax - m_RangeMin) * SCROLL_TRACK_STEP_FRACTION +
                        m_Value);
                    if (jump != (double)m_Value)
                        newValue = jump;
                    else
                        newValue = (double)m_Value + 1.0;
                }
                else
                {
                    newValue = (double)m_Page + m_Value;
                }
            }
            else
            {
                changed = false;
            }
            if (changed)
            {
                m_Value = (float)newValue;
                ClampValues();
                Relayout();
                NotifyParent();
            }
        }
        handled = true;
    }

    // A release ends a thumb drag.
    if (!press && m_Dragging)
    {
        m_Dragging = false;
        if (Win3DGetCapture() == this)
            CWin3D::RemoveCapture(this);
        return true;
    }
    if (handled)
        return true;
    return CWinControl::MouseEvent(event);
}

intptr_t CUIScroll::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00597350 (RET 0xc).
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        // A -> float[3], the new scroll offset: move by its change (each difference and sum
        // rounded to float), then the inverse.
        float const* const newOffset = reinterpret_cast<float const*>(a);
        Vector old;
        old = m_ScrollOffset;
        m_ScrollOffset = {newOffset[0], newOffset[1], newOffset[2]};
        Vector base;
        base.x = (float)((double)m_Placement.translation.x - old.x);
        base.y = (float)((double)m_Placement.translation.y - old.y);
        base.z = (float)((double)m_Placement.translation.z - old.z);
        Vector moved;
        moved.x = (float)((double)base.x + m_ScrollOffset.x);
        moved.y = (float)((double)base.y + m_ScrollOffset.y);
        moved.z = (float)((double)base.z + m_ScrollOffset.z);
        CWinControl::SetPosition(&moved);
        Transform inverse;
        float scratch = 0.0f;
        UIScrollMath()->GeneralInverse(inverse, scratch,
                                       m_Placement);
        m_InverseLayout = inverse;
        return 1;
    }
    case SCROLL_PROP_SET_RANGE:
    {
        // (A, B) = the integer range. The page goes back to +0x428; a range shorter than the
        // page hides the bar (flags &= 0xfc), otherwise it is shown and the top grows by one.
        int const minimum = (int)a;
        int maximum = (int)b;
        m_Page = m_DefaultPage;
        if ((double)(maximum - minimum) < (double)m_Page)
        {
            HideAndDeactivate();
        }
        else
        {
            ShowAndActivate();
            maximum = (int)((double)maximum + 1.0);
        }
        m_RangeMin = (float)minimum;
        m_RangeMax = (float)maximum;
        ClampValues();
        Relayout();
        return 1;
    }
    case SCROLL_PROP_SET_VALUE:
        m_Value = (float)(int)a;
        ClampValues();
        Relayout();
        return 1;
    case SCROLL_PROP_GET_VALUE:
        return (int)m_Value;
    default:
        return CWinControl::SetProperty(msg, a, b);
    }
}

void CUICycle::Draw()
{
    // LAB_00597560: the two arrows only (no option gate, no colour refresh), then the held-arrow
    // auto-repeat every CYCLE_REPEAT_INTERVAL. Step mode drops the top by one around the clamp.
    BeginDraw();
    if (m_Horizontal)
    {
        DrawArrowHorizontal(&m_BottomArrow, true, false);
        DrawArrowHorizontal(&m_TopArrow, true, true);
    }
    else
    {
        DrawArrowVertical(&m_BottomArrow, true, false);
        DrawArrowVertical(&m_TopArrow, true, true);
    }
    if (m_DragPart == -1)
        return;
    if (!(m_RepeatTimer < 0.0f))
    {
        m_RepeatTimer = static_cast<float>(static_cast<double>(m_RepeatTimer) -
                                          GetClientFrameTimeCapped());
        return;
    }
    if (m_DragPart == 0)
    {
        m_Value = static_cast<float>(static_cast<double>(m_Value) - m_Step);
    }
    else if (m_DragPart == 1)
    {
        m_Value = static_cast<float>(static_cast<double>(m_Step) + m_Value);
    }
    else
    {
        m_RepeatTimer = CYCLE_REPEAT_INTERVAL;
        return;
    }
    if (m_StepMode)
        m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) - 1.0);
    ClampValues();
    if (m_StepMode)
        m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) + 1.0);
    Relayout();
    NotifyParent();
    m_RepeatTimer = CYCLE_REPEAT_INTERVAL;
}

bool CUICycle::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00597760 (RET 4): a press (kind 2) on an arrow steps by +0x3d0 and arms the
    // auto-repeat; anything else inside is swallowed.
    if (!m_Active)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector const local = RayToLocal(&ray);
    m_DragPart = -1;
    if (!ScrollInsideBox(local.x, local.y, m_Width, m_Height))
        return CWinControl::MouseEvent(event);
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;
    if (ScrollRectContains(m_TopArrow, local.x, local.y))
    {
        m_DragPart = 0;
        m_Value = static_cast<float>(static_cast<double>(m_Value) - m_Step);
    }
    else if (ScrollRectContains(m_BottomArrow, local.x, local.y))
    {
        m_DragPart = 1;
        m_Value = static_cast<float>(static_cast<double>(m_Step) + m_Value);
    }
    else
    {
        return true;
    }
    m_RepeatTimer = SCROLL_REPEAT_DELAY;
    if (m_StepMode)
        m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) - 1.0);
    ClampValues();
    if (m_StepMode)
        m_RangeMax = static_cast<float>(static_cast<double>(m_RangeMax) + 1.0);
    Relayout();
    NotifyParent();
    return true;
}

// DAT_0067d99c.
CWinfactory<CUIScroll> g_UIScrollFactory("UIScroll");

// DAT_0067d970.
CWinfactory<CUICycle> g_UICycleFactory("UICycle");
