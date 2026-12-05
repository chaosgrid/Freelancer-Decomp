// DelayBehavior: the AI behavior that waits a number of seconds and then notifies its owner.
//
// Same shape as IdleBehavior (an IdleIdea at +0x2c) plus two floats at +0x40 / +0x44. The RTTI and
// constructor notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "AI/Ideas/Idea.h"      // IdleIdea (m_Watcher2c)

#include <cstddef>

// ============================================================================
// DelayBehavior -- AI "wait N seconds then notify" timer state (Behavior family)
// ============================================================================
//
// RTTI: COL .rdata:0x063a9274 -> ".?AVDelayBehavior@@", numBaseClasses = 2 (self +
// Behavior): single inheritance, like IdleBehavior/CruiseBehavior/NullBehavior.
//
// Constructor FUN_062d0a10: FUN_062d2020, then an IdleIdea at +0x2c (ctor FUN_062d9b10, as
// in IdleBehavior), then the vtable. IdleBehavior's shape plus two floats at +0x40/+0x44.
// ============================================================================

class CDelayBehavior : public CBehavior  // retail: DelayBehavior
{
public:
    // Retail's ctor argument is the behavior type id (20, "Delay"), pushed by the factory out of
    // the descriptor's +0x04 -- see Behavior::TypeId in Behavior.h.
    explicit CDelayBehavior(int inTypeID);
    ~CDelayBehavior() override;

    // ------------------------------------------------------------------
    // Vtable (.rdata:0x0639ff9c, 27 slots):
    //   0  (0x00) FUN_062c7090        scalar-deleting-dtor thunk, ICF-shared
    //   1  (0x04) LAB_062d0a70        SetContext()
    //   3  (0x0c) FUN_062d0ac0        ResetTickState()
    //   4  (0x10) FUN_062cd5e0        Disengage() (shared with IdleBehavior)
    //   5  (0x14) LAB_062ce3c0        SetModeFromFlags() (shared with Cruise/Idle)
    //   6  (0x18) LAB_062cf5e0        `MOV EAX,2; RET 4` (14-way fold)
    //   7  (0x1c) FUN_062d0ae0        Update()
    //  10  (0x28) LAB_062d0b40        ApplyDirective()
    // The rest are Behavior's base entries (see Behavior.h).
    // ------------------------------------------------------------------

    // Slot 1, LAB_062d0a70. The binder FUN_062d2090; on success
    // m_Watcher2c.SetContext(m_OwnerContext, m_SysMgr, Param2), then zeroes
    // m_DelayDuration and m_DelayElapsed.
    bool SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3);

    // Slot 3, FUN_062d0ac0: FUN_062d20d0 (Behavior::OnEngage), then m_DelayElapsed = 0.
    void ResetTickState();

    // Slot 4, FUN_062cd5e0 (shared with IdleBehavior::Disengage): m_Watcher2c.Commit(), then
    // FUN_062d20f0 (Behavior::OnDisengage).
    void Disengage();

    // Slot 5, LAB_062ce3c0 (shared): `Readiness = Flag29 ? 3 : 1`, returned. RET 4.
    int SetModeFromFlags();

    // Slot 7, FUN_062d0ae0.
    //   if (m_OwnerContext == nullptr) { m_UpdateResult = 3; return 3; }
    //   m_Watcher2c.Update(m_DeltaTime);
    //   m_DelayElapsed += m_DeltaTime;     // compared unrounded, strictly greater
    //   if (m_DelayElapsed > m_DelayDuration) {
    //       m_DelayElapsed = <float bit-pattern 0xccbebc20>;
    //       m_BehaviorMgr->FUN_062d29a0(0x14, 0);   // writes manager +0x118/+0x11c
    //   }
    //   m_UpdateResult = 1;
    //   return 1;
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // Slot 10, LAB_062d0b40. Sets both m_DelayDuration and m_DelayElapsed to op->m_DelaySeconds
    // (retail quirk: not m_DelayElapsed = 0 as SetContext/ResetTickState do), sets Flags28
    // bit 0x2, returns true.
    bool ApplyDirective(pub::AI::CDirectiveDelayOp const* op);

    // Slots 3/4/5/10 of the vftable (.rdata:0639ff9c); 5 and 10 are `RET 4`.
    void OnEngage() override { ResetTickState(); }                      // 3 FUN_062d0ac0
    void OnDisengage() override { Disengage(); }                           // 4 FUN_062cd5e0
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }         // 5 LAB_062ce3c0
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override                                  // 10
    { return ApplyDirective(static_cast<pub::AI::CDirectiveDelayOp const*>(directiveOp)); }

public:
    // ------------------------------------------------------------------
    // Fields: Behavior's +0x04..+0x29, an IdleIdea, two floats. Retail size 0x48.
    // ------------------------------------------------------------------

    CIdleIdea m_Watcher2c;        // +0x2c, 0x14 bytes (ctor FUN_062d9b10 at .text:062d0a42)
    float m_DelayDuration;             // +0x40. Zeroed by SetContext(); set to op->m_DelaySeconds by
                               // ApplyDirective(); compared (FCOMP) against m_DelayElapsed in Update().
    float m_DelayElapsed;             // +0x44. Zeroed by SetContext()/ResetTickState(); set to
                               // op->m_DelaySeconds by ApplyDirective(); accumulated by Update()
                               // and reset to the bit-pattern 0xccbebc20 once it exceeds
                               // m_DelayDuration.
};

static_assert(offsetof(CDelayBehavior, m_Watcher2c) == 0x2c, "CDelayBehavior::Watcher2c offset");
static_assert(offsetof(CDelayBehavior, m_DelayDuration) == 0x40, "CDelayBehavior::DelayDuration offset");
static_assert(offsetof(CDelayBehavior, m_DelayElapsed) == 0x44, "CDelayBehavior::DelayElapsed offset");

// Retail object size from the factory's `PUSH 0x48` before operator_new. The upper bound
// catches fields declared past the end of the retail object.
static_assert(sizeof(CDelayBehavior) <= 0x48, "CDelayBehavior must not exceed its retail size 0x48");
