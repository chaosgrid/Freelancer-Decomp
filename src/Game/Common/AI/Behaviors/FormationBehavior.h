// CFormationBehavior: the AI behavior (type 10, "Formation") that places the ship in its slot
// of the leader's formation. Derives from CBaseFollowerBehavior.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FormationBehavior.

#pragma once

#include "Common/Exports.h"
#include "BaseFollowerBehavior.h"

#include <cstddef>

class CFormationBehavior : public CBaseFollowerBehavior  // retail: FormationBehavior
{
public:
    explicit CFormationBehavior(int inTypeID);

    void OnEngage() override;
    void OnDisengage() override;
    // The argument is unread.
    int OnEvaluateReadiness(float value) override;
    // The argument is unread. EVAL_BLOCKED when the owner's target is a valid formation
    // candidate, else EVAL_SKIP.
    EvaluateResult Evaluate(unsigned int context) override;
    // Sets BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and returns true.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void SetDirection(Vector const& dir) override;

    // Places the ship in the leader's formation slot.
    void UpdateFollowerSteering() override;
    // The owner's formation offset rotated into the leader's frame.
    Vector GetRotatedOffset() override;

private:
    // ---- CFormationBehavior's own fields ----
    // The standoff UpdateFollowerSteering adds to the own physical radius:
    // m_CruiseStandoffDistance when cruising outside a trade lane, m_StandoffDistance
    // otherwise. Ctor 200.0f / 500.0f.
    float m_StandoffDistance;
    float m_CruiseStandoffDistance;
    // SetDirection writes 1 (non-zero direction) or 0; OnEngage clears it; UpdateFollowerSteering
    // steers along m_FaceAxis while it is set. Ctor 0.
    unsigned char m_DirectionSet;
    // SetDirection's (-y*k, -x*k, -z), the first two clamped to [-1, 1]; UpdateFollowerSteering
    // hands it to CFaceIdea::SetAxis.
    Vector m_FaceAxis;
};
