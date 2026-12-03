// EvadeBehavior: the AI behavior (type 5, "Evade") that evades incoming fire with dodge,
// break-away and missile-dodge maneuvers.
//
// Its constructor builds a DodgeIdea, a BreakAwayIdea, a DodgeMissileIdea, a FaceIdea and an
// AfterburnerIdea. The RTTI and layout notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "Common/Goods.h"     // BaseWatcher
#include "AI/Ideas/Idea.h"  // AfterburnerIdea
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/DodgeIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"
#include "AI/Ideas/DodgeMissileIdea.h"

#include <cstddef>

struct IObjRW;  // IObjInspectImpl.h -- get_target()'s result

// ============================================================================
// EvadeBehavior -- behavior type 5 ("Evade"), factory body .text:062d0e30 (`PUSH 0x2c0;
// CALL operator_new; ... CALL FUN_062c7790`). RTTI: COL .rdata:063a8e04 at vftable-4 names
// ".?AVEvadeBehavior@@"; its ClassHierarchyDescriptor (063a8df4, numBaseClasses 2) is
// [EvadeBehavior, Behavior], single inheritance at offset 0.
//
// Constructor FUN_062c7790 builds, in this order (EH states 0..4):
//   +0x030  DodgeIdea         FUN_062d77d0
//   +0x110  BreakAwayIdea     FUN_062d8970
//   +0x1ac  DodgeMissileIdea  FUN_062d94b0
//   +0x1cc  FaceIdea          FUN_062d6750
//   +0x28c  AfterburnerIdea   FUN_062da500
// then the bare BaseWatcher at +0x2a0 (EH state 6), the vptr 0639f874 and its own scalars.
//
// Vtable .rdata:0639f874, 27 slots. Overrides of Behavior's table:
//    0  FUN_062c78e0  scalar-deleting dtor around FUN_062c7900
//    1  LAB_062c79d0  SetContext
//    3  LAB_062c8260  OnEngage
//    4  FUN_062c85e0  OnDisengage
//    5  LAB_062c7ab0  OnEvaluateReadiness
//    7  LAB_062c7d60  OnUpdate
//    8  FUN_062c7d00  PostUpdate
//   10  LAB_062c8630  OnApplyDirective
//   21  LAB_062c7870  OnObjectLeftSystem
//   24  LAB_062c78c0  get_target
// Every other slot is Behavior's own entry.
// ============================================================================
// EvadeBehavior::m_EvadeMode (+0x2c), the maneuver OnUpdate picks each tick (0 = none yet; ctor and
// OnEngage zero it).
enum EvadeMode
{
    EVADE_MODE_DODGE = 1,          // the DodgeIdea (formation notified for EvadeDodge)
    EVADE_MODE_BREAK = 2,          // the BreakAwayIdea with the drawn break style (EvadeBreak)
    EVADE_MODE_BREAK_REVERSE = 3,   // the BreakAwayIdea forced to BREAK_STYLE_REVERSE
    EVADE_MODE_MISSILE = 4,        // the DodgeMissileIdea against an incoming missile
};

class CEvadeBehavior : public CBehavior  // retail: EvadeBehavior
{
public:
    // FUN_062c7790 (.text:062c7790-062c786d): FUN_062d2020(TypeId), the five ideas, the
    // +0x2a0 watcher zeroed, vptr, +0x2b4/+0x2b5/+0x2b6/+0x2b7 = 0, m_EvadeMode = 0, +0x2b8 = 0,
    // +0x2ac = 3.0f, +0x2bc = 0x3f34fdf4 (0.707f).
    explicit CEvadeBehavior(int inTypeID);
    // FUN_062c7900: set_pointer(0) on +0x2a0, +0x1e0 (FaceIdea's watcher), +0x1c0
    // (DodgeMissileIdea's), +0x138 (BreakAwayIdea's picker), +0x58 (DodgeIdea's picker) --
    // the member destructors, in reverse construction order -- then FUN_062d2080.
    ~CEvadeBehavior() override;

    CEvadeBehavior(CEvadeBehavior const&) = delete;
    CEvadeBehavior& operator=(CEvadeBehavior const&) = delete;

    // Slot 1, LAB_062c79d0 (RET 0xc): FUN_062d2090; on success each idea's slot 0 with
    // (Owner, Sys, Manager) in member order, DodgeIdea seeded m_ConeAngle = pi/2,
    // m_DodgeDistance = 50.0f, m_IntervalTime = 6.0f right after its own SetContext, then +0x2a8 = 10.0f and
    // +0x2b0 = 0. Returns the binder's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Slot 3, LAB_062c8260: re-arms the evade from the personality's EvadeDodge /
    // EvadeBreak blocks (see the .cpp).
    void OnEngage() override;

    // Slot 4, FUN_062c85e0: m_DodgeMore = 0, Commit on Dodge, m_BreakAway, m_DodgeMissile and
    // Afterburner (not Face), then `JMP FUN_062d20f0` (Behavior::OnDisengage).
    void OnDisengage() override;

    // Slot 5, LAB_062c7ab0 (RET 4, argument unread). Result stored at +0x0c.
    int OnEvaluateReadiness(float unused) override;

    // Slot 7, LAB_062c7d60 (391 instructions). Result stored at +0x10.
    int OnUpdate() override;

    // Slot 8, FUN_062c7d00 (RET 0).
    void PostUpdate() override;

    // Slot 10, LAB_062c8630 (RET 4): watch the op's target (FUN_062e74a0 on Sys+0x34) or,
    // with no op, the closest hostile (SystemManagerTimerTable::FindClosestHostileTarget); StateFlags |= 2; true.
    bool OnApplyDirective(void* directiveOp) override;

    // Slot 21, LAB_062c7870 (RET 4): drop the watched object when its id is Id.
    void OnObjectLeftSystem(void* arg) override;

    // Slot 24, LAB_062c78c0: the watched object (Watched - 8) or null.
    IObjRW const* GetTarget() override;

    // FUN_062c8690 (RET 0, non-virtual, one caller .text:062c8417): a rand()-weighted pick
    // 0..3 over the personality's EvadeDodge Field_04..m_Field10.
    int PickDodgeStyle();

    // ---- EvadeBehavior's own fields ----
    int m_EvadeMode;                  // +0x2c. OnUpdate's mode 1..4; ctor and OnEngage zero it.
    CDodgeIdea m_Dodge;             // +0x30
    CBreakAwayIdea m_BreakAway;     // +0x110
    CDodgeMissileIdea m_DodgeMissile; // +0x1ac
    CFaceIdea m_Face;               // +0x1cc
    CAfterburnerIdea m_Afterburner; // +0x28c
    BaseWatcher m_Watcher2a0;      // +0x2a0, the object being evaded.
    float m_DodgeTime2a8;          // +0x2a8. SetContext 10.0f; OnEngage: EvadeDodge.Field_30.
    float m_BreakTime2ac;          // +0x2ac. Ctor 3.0f; OnEngage: EvadeBreak.Field_00.
    float m_Elapsed2b0;            // +0x2b0. OnUpdate accumulates m_DeltaTime; SetContext/OnEngage zero
                                 // it; OnEvaluateReadiness/PostUpdate set it to m_DodgeTime2a8.
    unsigned char m_BreakDamageTriggered; // +0x2b4. Timers[0] (EvadeBreakDamageTrigger) active: m_Elapsed2b0 jumps to
                                         // m_DodgeTime2a8 (skip the dodge)
    unsigned char m_DodgeMore;    // +0x2b5. Timers[1] (EvadeDodgeMoreDamageTrigger) latch: dodge with 3x cone and
                                 // shorter interval
    unsigned char m_SkipDodge;    // +0x2b6. Ctor 0, never set in retail; OnUpdate skips the dodge mode while set
    unsigned char m_SkipBreak;    // +0x2b7. Ctor 0, never set in retail; OnUpdate finishes instead of entering the break
                                 // mode while set
    float m_ConeCos2b8;            // +0x2b8. Ctor 0; OnEngage -cos(pi/3) when the dodge style is 2.
    float m_ConeCos2bc;            // +0x2bc. Ctor 0x3f34fdf4.
};

static_assert(offsetof(CEvadeBehavior, m_EvadeMode) == 0x2c, "CEvadeBehavior::EvadeMode offset");
static_assert(offsetof(CEvadeBehavior, m_Dodge) == 0x30, "CEvadeBehavior::Dodge offset");
static_assert(offsetof(CEvadeBehavior, m_BreakAway) == 0x110, "CEvadeBehavior::BreakAway offset");
static_assert(offsetof(CEvadeBehavior, m_DodgeMissile) == 0x1ac, "CEvadeBehavior::DodgeMissile offset");
static_assert(offsetof(CEvadeBehavior, m_Face) == 0x1cc, "CEvadeBehavior::Face offset");
static_assert(offsetof(CEvadeBehavior, m_Afterburner) == 0x28c, "CEvadeBehavior::Afterburner offset");
static_assert(offsetof(CEvadeBehavior, m_Watcher2a0) == 0x2a0, "CEvadeBehavior::Watcher2a0 offset");
static_assert(offsetof(CEvadeBehavior, m_DodgeTime2a8) == 0x2a8, "CEvadeBehavior::DodgeTime2a8 offset");
static_assert(offsetof(CEvadeBehavior, m_BreakTime2ac) == 0x2ac, "CEvadeBehavior::BreakTime2ac offset");
static_assert(offsetof(CEvadeBehavior, m_Elapsed2b0) == 0x2b0, "CEvadeBehavior::Elapsed2b0 offset");
static_assert(offsetof(CEvadeBehavior, m_BreakDamageTriggered) == 0x2b4, "CEvadeBehavior::bBreakDamageTriggered offset");
static_assert(offsetof(CEvadeBehavior, m_SkipBreak) == 0x2b7, "CEvadeBehavior::bSkipBreak offset");
static_assert(offsetof(CEvadeBehavior, m_ConeCos2b8) == 0x2b8, "CEvadeBehavior::ConeCos2b8 offset");
static_assert(offsetof(CEvadeBehavior, m_ConeCos2bc) == 0x2bc, "CEvadeBehavior::ConeCos2bc offset");
static_assert(sizeof(CEvadeBehavior) == 0x2c0, "CEvadeBehavior size must match retail 0x2c0");
