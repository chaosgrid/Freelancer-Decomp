// CUIScroll and CUICycle: the PAGE_*.txt and CRichTextWin scrollbars.
//
// Retail: freelancer.exe, classes UIScroll and UICycle.

#pragma once

#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <vector>

struct TexShape;

// One scrollbar part in local coordinates: x0/y0 top-left, x1/y1 bottom-right (Y grows
// downwards as negative values), Hot = the mouse is over it (Update).
struct ScrollHitRect
{
    float x0;
    float y0;
    float x1;
    float y1;
    bool Hot;
};

// A scrollbar: two arrows, the track before and after the thumb, and the thumb. Every value
// change (thumb drag, input, the draw's auto-repeat) sends the parent WIN_MSG_SCROLL, then
// WIN_NOTIFY_SCROLL_VALUE with the value truncated to int to the parent's CWinControl face.
// HitTest sends WIN_NOTIFY_HOVER, MouseEvent WIN_NOTIFY_RELEASE.
class CUIScroll : public CWinControl
{
public:
    CUIScroll();
    ~CUIScroll() override;

    // Inside (0..m_Width, 0..-m_Height) tells the parent.
    bool HitTest(Vector const* ray) override;
    // Adds the offsets and rebuilds the inverse.
    void SetPosition(Vector const* newPosition) override;

    // payload is a UIPayloadScrollCycle*.
    bool Create(CWin3D* newParent, void* payload) override;

    // Then the hit rects' hover flags from the cached mouse ray.
    void Update() override;
    void Draw() override;
    // Thumb drag.
    void MouseOver(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // WIN_PROP_OFFSET scroll offset, SCROLL_PROP_SET_RANGE, SCROLL_PROP_SET_VALUE,
    // SCROLL_PROP_GET_VALUE, else CWinControl's.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Rebuild the five part rects from the size, range and value.
    void Relayout();
    // Clamp min <= max, page, value into range.
    void ClampValues();
    // m_RangeMin = minimum, m_RangeMax = maximum, clamp, relayout.
    void SetRange(float minimum, float maximum);
    void GetRange(float* outMin, float* outMax) const;
    // m_Value = value, clamp, relayout; returns 1.
    bool SetValue(float value);
    // m_Page = m_DefaultPage = page, clamp, relayout; returns 1.
    bool SetPage(float page);
    // m_Step = step, clamp, relayout; returns 1.
    bool SetStep(float step);
    // m_Width / m_Height, arrow size = the smaller * 0.2, relayout.
    void SetSize(float width, float height);
    void SetArrowColors(unsigned long const* idle, unsigned long const* hot);
    void SetBarColors(unsigned long const* idle, unsigned long const* hot);
    // Move by the change of m_ScrollOffset.
    void SetScrollOffset(Vector const* offset);

    // The original's callers write the byte directly.
    void SetStepMode(bool stepMode) { m_StepMode = stepMode; }
    // m_Page alone, without SetPage's m_DefaultPage copy, clamp and relayout (the inventory
    // screen's use).
    void SetPageField(float page) { m_Page = page; }
    // The preferences screen's RefreshRows sets both (greyed: 0 / 1; live: 1 / 0).
    void SetActiveField(bool active) { m_Active = active; }
    void SetCustomColorField(bool customColor) { m_CustomColorFlag = customColor; }

    float GetValue() const { return m_Value; }
    // No relayout.
    void SetHorizontal(bool horizontal) { m_Horizontal = horizontal; }

protected:
    // The arrow held down (m_DragPart); the draw auto-repeats its step.
    enum ScrollPart
    {
        SCROLL_PART_NONE = -1,
        SCROLL_PART_UP = 0,      // the up (left) arrow
        SCROLL_PART_DOWN = 1     // the down (right) arrow
    };

    // Vertical arrow triangle in rect, pointing up when up; drawn only
    // when draw. Always leaves the current colour at m_BarIdleColor (hot) or m_ArrowIdleColor.
    void DrawArrowVertical(ScrollHitRect const* rect, bool draw, bool up);
    // The same for a horizontal scrollbar, pointing left when left.
    void DrawArrowHorizontal(ScrollHitRect const* rect, bool draw, bool left);
    // The model-view bind and the seven render states both draws open with.
    void BeginDraw();
    // The parent notifications every value change ends with (after ClampValues and Relayout).
    void NotifyParent();
    // The mouse ray on the scrollbar plane in local coordinates (through m_InverseLayout), with
    // this file's math engine.
    Vector RayToLocal(Vector const* ray) const;
    // The same through the HUD target's math engine; MouseEvent uses it.
    Vector RayToLocalViaHUD(Vector const* ray) const;

    bool m_Active;                     // ctor 1; gates the draw hover tint and the drag
    bool m_CustomColorFlag;                // ctor 0; draw uses m_CustomColor for every part
    unsigned char m_CustomColor[4];     // ctor g_NNPaletteGrey (80 80 80 ff)
    float m_Width;                      // the payload's Right
    float m_Height;                     // the payload's Bottom
    ScrollHitRect m_TopArrow;          // up (left) arrow
    ScrollHitRect m_BottomArrow;       // down (right) arrow
    ScrollHitRect m_TrackBefore;       // track before the thumb
    ScrollHitRect m_TrackAfter;        // track after the thumb
    ScrollHitRect m_Thumb;
    // {&m_TopArrow, &m_BottomArrow, &m_Thumb}.
    std::vector<ScrollHitRect*> m_HitRects;
    float m_ArrowSize;                  // min(m_Width, m_Height) * 0.2
    bool m_StepMode;                   // ctor 0; set by owners (see SetStepMode)
    // ctor / MouseLeave SCROLL_PART_NONE
    ScrollPart m_DragPart;
    // MouseEvent sets 0.3f, the draw counts it down by the frame time and repeats below 0
    float m_RepeatTimer;
    float m_RangeMin;                   // the payload's RangeMin
    float m_RangeMax;                   // the payload's RangeMax
    float m_Value;
    float m_Page;                       // the payload's Page
    float m_Step;                       // the payload's Step
    bool m_Dragging;
    float m_DragOffset;
    Transform m_InverseLayout;          // ctor identity; SetPosition: the inverse of Placement
    unsigned long m_ArrowIdleColor;
    unsigned long m_ArrowHotColor;
    unsigned long m_BarIdleColor;
    unsigned long m_BarHotColor;
    Vector m_ScrollOffset;
    float m_DefaultPage;                // ctor m_Page (0), the payload's Page, SetPage
    bool m_Horizontal;                 // the payload's Horizontal
};

// CUICycle — the same object with its own draw and input: only the two arrows, stepping by
// m_Step. Everything else is CUIScroll's.
class CUICycle : public CUIScroll
{
public:
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
};

// Clear g_UIShapeDB if UITextures.ini was loaded.
void UIScrollClearShapes();
