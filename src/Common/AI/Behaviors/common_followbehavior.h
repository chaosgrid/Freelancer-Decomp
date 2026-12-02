// FollowBehavior: the AI behavior (type 17, "Follow") that follows a leader.
//
// Derives from BaseFollowerBehavior (common_behavior.h), which builds the shared +0x2c..+0x2a0
// block; sizeof is 0x2bc. The RTTI and vtable notes are below the includes.
//
// Retail: Common.dll, class FollowBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior, BaseFollowerBehavior
#include "../../../include/common_goods.h"     // BaseWatcher
#include "../../../include/common_ini.h"       // Vector
#include "../Ideas/common_idea.h"      // MatchThrottle2Idea, FaceIdea, MoveIdea

#include <cstddef>

// ============================================================================
// FollowBehavior -- RTTI ".?AVFollowBehavior@@" (COL .rdata:063a9004, TypeDescriptor
// .data:063ebf74; BaseClassArray {FollowBehavior, BaseFollowerBehavior, Behavior}, a single
// inheritance chain). Behavior type 17 ("Follow"); factory `PUSH 0x2bc` before the ctor
// FUN_062ccaf0, so sizeof is 0x2bc.
//
// The +0x2c..+0x2a0 block (m_LeadWatcher, the five Ideas, the delegates, the flags, the
// +0x290 offset) is BaseFollowerBehavior's: FUN_062cb2b0 builds it for both subclasses.
//
// Vtable .rdata:0639fbe4 (29 slots). Own slots; the rest are BaseFollowerBehavior's:
//    3  FUN_062ccc80  OnEngage            4  FUN_062ccce0  OnDisengage
//    5  FUN_062ccb70  OnEvaluateReadiness            6  LAB_062ccc10  evaluate
//   10  FUN_062cd3d0  OnApplyDirective          27  LAB_062ccd30  UpdateFollowerSteering
//   28  LAB_062cd4c0  GetRotatedOffset
// ============================================================================
class CFollowBehavior : public CBaseFollowerBehavior  // retail: FollowBehavior
{
public:
    // FUN_062ccaf0 (RET 4): FUN_062cb2b0(TypeId); +0x281 = +0x280 = 0; vptr 0639fbe4;
    // +0x2a0 = 150.0f; +0x290/+0x294/+0x298 = 0; +0x285 = 0; +0x2ac = 150.0f;
    // +0x2b0 = 2.0f; +0x2b4 = 400.0f; +0x2b8 = 100.0f; +0x2a4 = 1.
    explicit CFollowBehavior(int inTypeID);

    // Slot 3, FUN_062ccc80.
    void OnEngage() override;
    // Slot 4, FUN_062ccce0.
    void OnDisengage() override;
    // Slot 5, FUN_062ccb70 (RET 4, argument unread).
    int OnEvaluateReadiness(float value) override;
    // Slot 6, LAB_062ccc10 (RET 4, argument unread).
    EvaluateResult Evaluate(unsigned int context) override;
    // Slot 10, FUN_062cd3d0 (RET 4): take a pub::AI::DirectiveFollowOp.
    bool OnApplyDirective(void* directiveOp) override;
    // Slot 27, LAB_062ccd30 (536 instructions): the per-tick follow work.
    void UpdateFollowerSteering() override;
    // Slot 28, LAB_062cd4c0: m_Offset290 rotated out of the leader's frame, by value.
    Vector GetRotatedOffset() override;

private:
    // Not a retail function: the engage toggle UpdateFollowerSteering inlines twice (062ccf83-062cd043 and
    // 062cd0a3-062cd164) -- m_LeaderInRange follows IsWithinInterceptRangeOfIface and each
    // transition goes to IBehaviorManager::NotifyFollowEvent (FUN_062d29c0).
    void UpdateInterceptEngageState();

public:
    // ---- FollowBehavior's own fields (+0x2a0..+0x2bc) ----
    float m_FollowDistance;        // +0x2a0. Ctor 150.0f; OnApplyDirective copies the op's m_FollowDistance.
    unsigned char m_LeaderInRange;   // +0x2a4. Ctor 1; UpdateFollowerSteering toggles it on range transitions.
    unsigned char Pad2a5[3];
    float m_Distance2a8;          // +0x2a8. Not ctor-set; OnApplyDirective: |m_Offset290|.
    float m_Field2ac;             // +0x2ac. Ctor 150.0f; no reader in .text:062ccaf0..062cd600
    float m_LeadClearanceScale;             // +0x2b0. Ctor 2.0f; UpdateFollowerSteering's weight factor.
    float m_EngageRange;             // +0x2b4. Ctor 400.0f; OnEvaluateReadiness's range; OnApplyDirective's failure path
                                // copies the op's m_EngageRange.
    float m_FollowRangeBias;             // +0x2b8. Ctor 100.0f; UpdateFollowerSteering's range bias.
};

static_assert(offsetof(CFollowBehavior, m_FollowDistance) == 0x2a0, "CFollowBehavior::FollowDistance offset");
static_assert(offsetof(CFollowBehavior, m_LeaderInRange) == 0x2a4, "CFollowBehavior::bLeaderInRange offset");
static_assert(offsetof(CFollowBehavior, m_Distance2a8) == 0x2a8, "CFollowBehavior::Distance2a8 offset");
static_assert(offsetof(CFollowBehavior, m_Field2ac) == 0x2ac, "CFollowBehavior::Field2ac offset");
static_assert(offsetof(CFollowBehavior, m_LeadClearanceScale) == 0x2b0, "CFollowBehavior::LeadClearanceScale offset");
static_assert(offsetof(CFollowBehavior, m_EngageRange) == 0x2b4, "CFollowBehavior::EngageRange offset");
static_assert(offsetof(CFollowBehavior, m_FollowRangeBias) == 0x2b8, "CFollowBehavior::FollowRangeBias offset");
static_assert(sizeof(CFollowBehavior) == 0x2bc, "CFollowBehavior size == retail operator_new(0x2bc)");
