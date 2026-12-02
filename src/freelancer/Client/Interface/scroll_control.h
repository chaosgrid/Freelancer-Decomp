// ScrollControl: the NeuroNet mesh scroll bar. A back plate, "next" and "prev" buttons and a
// thumb that slides between two hardpoints, each a mesh of its own, over an integer range.
// RTTI .?AUScrollControl@@ : WinControl.
//
// Retail: freelancer.exe, class ScrollControl.

#pragma once

// WINFACTORY<ScrollControl> DAT_0067c488 "ScrollControl": static init LAB_0057fd20, Create
// FUN_005834f0 (operator new(0x67c)). Also built directly by WinControl::CreateScrollControl
// (FUN_005a0ef0), which the trade lists use.
//
// vftable 0x005e4984 (45 slots) -- WinControl's with the overrides declared below; slot 0 is
// FUN_00580170 (scalar deleting dtor), and MouseOver / MouseLeave share LAB_00583120, which
// forwards to MouseEnter. The IDataViewOwner face (+0x7c, 0x005e4978) keeps WinControl's.
//
// Each of the three buttons is one ScrollControlPart (0xa4 bytes); the thumb has two
// hardpoint transforms (its ends of travel) and a current transform interpolated between them
// by the value.
//
// The value is reported to the parent WinControl as SetProperty(0x3e, this, Value) whenever the
// user changes it (NotifyValue and its inlined copies).

#include "Interface/wincontrol_base.h"

#include "Common/Graphics/client_mesh_load.h"
#include "X86Math/X86Math.h"

#include <stddef.h>
#include <stdint.h>

// One button of the bar (back plate +0x32c, next +0x3d0, prev +0x474).
struct ScrollControlPart
{
    CClientMeshHolder holder;    // +0x00 "<part>_mesh"
    Vector offset;              // +0x28 "<part>_offset"
    Transform xform;            // +0x34 the instance transform: Hp moved by Offset + position
    Vector mouseSize;           // +0x64 "<part>_mouse" -- the half extents the ray is tested on
    unsigned char noMeshRender; // +0x70 "<part>_no_mesh_render" -- skip the untinted pass
    Transform hp;               // +0x74 "<part>_hp" -- the parent's hardpoint (identity if none)
};

static_assert(sizeof(ScrollControlPart) == 0xa4, "CScrollControl part stride 0xa4");
static_assert(offsetof(ScrollControlPart, xform) == 0x34, "part +0x34 transform");
static_assert(offsetof(ScrollControlPart, hp) == 0x74, "part +0x74 hardpoint transform");

class CScrollControl : public CWinControl  // retail: ScrollControl
{
public:
    // FUN_0057fd50
    CScrollControl();
    // FUN_00580190
    ~CScrollControl() override;

    // FUN_00582120 (RET 0x6c) -- the argument list of CreateScrollControl after the name. A null
    // mesh leaves that holder alone; a null hardpoint name leaves that transform alone. A null
    // PrevMesh skips the whole prev block (offset, hardpoint, mouse, no-mesh-render), as retail.
    void Init(char const* backMesh, Vector const* backOffset, char const* backHP,
              Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
              Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
              bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
              char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
              char const* thumbMesh, Vector const* newThumbOffset0, Vector const* newThumbOffset1,
              char const* newThumbHP0, char const* newThumbHP1, Vector const* newThumbMouse,
              bool newThumbNoMeshRender, int newMinRange, int newMaxRange, int newPageSize,
              bool newSliderBehavior, bool newNoZEnable);

    // --- Win3D / WinControl overrides ---
    bool HitTest(Vector const* ray) override;                          // slot 4  LAB_00583130
    void SetPosition(Vector const* newPosition) override;              // slot 5  LAB_00582aa0
    void SetOrientation(Matrix const* newOrientation) override;        // slot 7  FUN_00582ac0
    bool Create(CWin3D* newParent, void* data) override;               // slot 9  LAB_005815a0
    void Update() override;                                           // slot 11 FUN_00582ae0
    void Draw() override;                                             // slot 13 LAB_005826e0
    void MouseOver(Vector const* ray) override;                        // slot 14 LAB_00583120
    void MouseEnter(Vector const* ray) override;                       // slot 15 LAB_005830a0
    void MouseLeave(Vector const* ray) override;                       // slot 16 LAB_00583120
    bool MouseEvent(Win3DMouseEvent const* event) override;          // slot 19 LAB_00582c50
    void RefreshAttachment() override;                                // slot 35 FUN_00401e90
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override; // slot 42 FUN_005831b0
    void AddAttachOffset(Vector const* delta) override;                // slot 43 LAB_00583390

    // FUN_00580290 -- the thumb transform for the current value (valid only for
    // Min < Max and Min <= Value <= Max; otherwise m_ThumbValid is cleared and nothing moves).
    void UpdateThumb();
    // FUN_005803d0 -- rebuild every part transform from its hardpoint, offset and the control's
    // position, push them to the engine, then UpdateThumb.
    void UpdateLayout();
    // FUN_00580750 (RET 8) -- which way a click on the back plate pages: m_PageTowardMin.
    void ChoosePageDirection(unsigned screenX, unsigned screenY);
    // FUN_00580d00 -- one page towards the cursor, while the thumb has not reached it.
    void PageStep();
    // FUN_005811b0 (RET 8) -- the value under the cursor projected on the thumb's track.
    void DragThumb(unsigned screenX, unsigned screenY);
    // FUN_00581560 -- parent->SetProperty(0x3e, this, Value).
    void NotifyValue();

    ScrollControlPart m_Back;         // +0x32c "back_*"
    ScrollControlPart m_Next;         // +0x3d0 "nextb_*"
    ScrollControlPart m_Prev;         // +0x474 "prevb_*"
    CClientMeshHolder m_ThumbHolder;   // +0x518 "thumb_mesh"
    Transform m_ThumbStart;           // +0x540 m_ThumbHP0 moved by m_ThumbOffset0 + position
    Transform m_ThumbEnd;             // +0x570 m_ThumbHP1 moved by m_ThumbOffset1 + position
    Vector m_ThumbOffset0;            // +0x5a0 "thumb_offset0"
    Vector m_ThumbOffset1;            // +0x5ac "thumb_offset1"
    Transform m_ThumbXform;           // +0x5b8 the thumb now
    Vector m_ThumbMouse;              // +0x5e8 "thumb_mouse"
    unsigned char m_ThumbNoMeshRender; // +0x5f4 "thumb_no_mesh_render"
    Transform m_ThumbHP0;             // +0x5f8 "thumb_hp0"
    Transform m_ThumbHP1;             // +0x628 "thumb_hp1"
    int m_MinRange;                    // +0x658 "min_range"
    int m_MaxRange;                    // +0x65c "max_range"
    int m_PageSize;                    // +0x660 "page_size" (ctor 1)
    int m_Value;                       // +0x664
    int m_Step;                        // +0x668 the button step (ctor 1; property 0x3c)
    unsigned char m_SliderBehavior;   // +0x66c "slider_behavior": a back click drags the thumb
    unsigned char m_ThumbValid;       // +0x66d set by UpdateThumb
    float m_RepeatTime;                // +0x670 the last auto-repeat; not set by the ctor
    unsigned char m_Dragging;         // +0x674 the thumb follows the cursor
    unsigned char m_Paging;           // +0x675 the back plate is held: page every 0.3 s
    unsigned char m_NextPressed;      // +0x676 the next button is held: step every 0.3 s
    unsigned char m_PrevPressed;      // +0x677 the prev button is held
    unsigned char m_ThumbHover;       // +0x678
    unsigned char m_NextHover;        // +0x679
    unsigned char m_PrevHover;        // +0x67a
    unsigned char m_PageTowardMin;    // +0x67b ChoosePageDirection; not set by the ctor

private:
    CScrollControl(CScrollControl const&) = delete;
    CScrollControl& operator=(CScrollControl const&) = delete;
};

static_assert(sizeof(CScrollControl) == 0x67c, "retail CScrollControl is 0x67c bytes (0x00583508)");
static_assert(offsetof(CScrollControl, m_Back) == 0x32c, "CScrollControl +0x32c back");
static_assert(offsetof(CScrollControl, m_Next) == 0x3d0, "CScrollControl +0x3d0 next");
static_assert(offsetof(CScrollControl, m_Prev) == 0x474, "CScrollControl +0x474 prev");
static_assert(offsetof(CScrollControl, m_ThumbHolder) == 0x518, "CScrollControl +0x518 thumb");
static_assert(offsetof(CScrollControl, m_ThumbXform) == 0x5b8, "CScrollControl +0x5b8 thumb xform");
static_assert(offsetof(CScrollControl, m_ThumbHP1) == 0x628, "CScrollControl +0x628 thumb hp1");
static_assert(offsetof(CScrollControl, m_MinRange) == 0x658, "CScrollControl +0x658 min");
static_assert(offsetof(CScrollControl, m_RepeatTime) == 0x670, "CScrollControl +0x670 repeat time");
static_assert(offsetof(CScrollControl, m_PageTowardMin) == 0x67b, "CScrollControl +0x67b");

// DAT_0067c4c4 -- set while a ScrollControl drags its thumb, cleared by the dtor, Update and
// MouseEvent; retail never reads it.
extern unsigned char g_ScrollControlDragging;
