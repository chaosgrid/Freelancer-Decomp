// FormationBehavior: the AI behavior (type 10, "Formation") that places the ship in its slot of
// the leader's formation. Derives from BaseFollowerBehavior; sizeof is 0x2b8. The vtable notes
// are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FormationBehavior.

#pragma once

#include "Common/Exports.h"
#include "BaseFollowerBehavior.h"  // BaseFollowerBehavior

#include <cstddef>

// ============================================================================
// FormationBehavior -- RTTI ".?AVFormationBehavior@@" (COL 0639fb60 -> 063a8fb8), behavior
// type 10 ("Formation"). vftable .rdata:0639fb64, 29 slots; factory .text:062d1b67
// `PUSH 0x2b8` before the ctor FUN_062cbfe0, so sizeof is 0x2b8.
//
// Own slots (the rest are BaseFollowerBehavior's):
//    3  FUN_062cc3b0  OnEngage          4  LAB_062cc410  OnDisengage
//    5  FUN_062cc030  OnEvaluateReadiness          6  LAB_062cc0d0  evaluate
//   10  LAB_062cd630  OnApplyDirective        12  LAB_062cc990  SetDirection
//   27  LAB_062cc470  UpdateFollowerSteering        28  LAB_062cc8f0  GetRotatedOffset
// ============================================================================
class CFormationBehavior : public CBaseFollowerBehavior  // retail: FormationBehavior
{
public:
    // FUN_062cbfe0 (RET 4): FUN_062cb2b0(TypeId); +0x280 = +0x281 = +0x2a8 = 0; vptr;
    // +0x2a0 = 200.0f; +0x2a4 = 500.0f.
    explicit CFormationBehavior(int inTypeID);

    // Slot 3, FUN_062cc3b0.
    void OnEngage() override;
    // Slot 4, LAB_062cc410.
    void OnDisengage() override;
    // Slot 5, FUN_062cc030 (RET 4, argument unread).
    int OnEvaluateReadiness(float value) override;
    // Slot 6, LAB_062cc0d0 (RET 4, argument unread): 1 when the owner's target is a valid
    // formation candidate, else 2.
    EvaluateResult Evaluate(unsigned int context) override;
    // Slot 10, LAB_062cd630: `OR byte [ECX+0x28],0x2; MOV AL,1; RET 4` (shared with
    // IdleBehavior's slot 10).
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    // Slot 12, LAB_062cc990 (RET 4).
    void SetDirection(Vector const& dir) override;

    // Slot 27, LAB_062cc470 (362 instructions): place the ship in the leader's formation slot.
    void UpdateFollowerSteering() override;
    // Slot 28, LAB_062cc8f0 (`RET 4` = hidden return buffer): the owner's formation offset
    // rotated into the leader's frame.
    Vector GetRotatedOffset() override;

    // ---- FormationBehavior's own fields (+0x2a0..+0x2b8) ----
    // +0x2a0 / +0x2a4: the standoff UpdateFollowerSteering adds to the own physical radius -- +0x2a4 when
    // cruising outside a trade lane, +0x2a0 otherwise. Ctor 200.0f / 500.0f (062cc007/062cc011).
    float m_StandoffDistance2a0;       // +0x2a0
    float m_CruiseStandoffDistance2a4; // +0x2a4
    // +0x2a8: SetDirection writes 1 (non-zero direction) or 0; OnEngage clears it; UpdateFollowerSteering
    // steers along m_FaceAxis2ac while it is set. Ctor 0.
    unsigned char m_DirectionSet2a8;  // +0x2a8
    // +0x2ac: SetDirection's (-y*k, -x*k, -z), the first two clamped to [-1, 1]; UpdateFollowerSteering hands
    // it to FaceIdea::SetAxis. Not ctor-initialised in retail.
    Vector m_FaceAxis2ac;              // +0x2ac
};

static_assert(offsetof(CFormationBehavior, m_StandoffDistance2a0) == 0x2a0, "CFormationBehavior::StandoffDistance2a0 offset");
static_assert(offsetof(CFormationBehavior, m_CruiseStandoffDistance2a4) == 0x2a4, "CFormationBehavior::CruiseStandoffDistance2a4 offset");
static_assert(offsetof(CFormationBehavior, m_DirectionSet2a8) == 0x2a8, "CFormationBehavior::bDirectionSet2a8 offset");
static_assert(offsetof(CFormationBehavior, m_FaceAxis2ac) == 0x2ac, "CFormationBehavior::FaceAxis2ac offset");
static_assert(sizeof(CFormationBehavior) == 0x2b8, "CFormationBehavior size == retail operator_new argument at .text:062d1b67");
