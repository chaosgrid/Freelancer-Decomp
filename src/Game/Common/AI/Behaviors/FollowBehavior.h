// CFollowBehavior: the AI behavior (type 17, "Follow") that follows a leader.
//
// Derives from CBaseFollowerBehavior (BaseFollowerBehavior.h), which holds the leader watcher,
// the ideas and the flags it shares with CFormationBehavior.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FollowBehavior.

#pragma once

#include "Common/Exports.h"
#include "BaseFollowerBehavior.h"
#include "Common/INIReader.h"

#include <cstddef>

class CFollowBehavior : public CBaseFollowerBehavior  // retail: FollowBehavior
{
public:
    explicit CFollowBehavior(int inTypeID);

    void OnEngage() override;
    void OnDisengage() override;
    // The argument is unread.
    int OnEvaluateReadiness(float value) override;
    // The argument is unread.
    EvaluateResult Evaluate(unsigned int context) override;
    // Take a pub::AI::CDirectiveFollowOp.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    // The per-tick follow work.
    void UpdateFollowerSteering() override;
    // m_FollowOffset rotated by the leader's orientation, by value.
    Vector GetRotatedOffset() override;

private:
    // m_LeaderInRange follows IsWithinInterceptRangeOfIface and each transition goes to
    // IBehaviorManager::NotifyFollowEvent.
    void UpdateInterceptEngageState();

private:
    // ---- CFollowBehavior's own fields ----
    float m_FollowDistance;        // Ctor 150.0f; OnApplyDirective copies the op's FollowDistance.
    unsigned char m_LeaderInRange;   // Ctor 1; UpdateFollowerSteering toggles it on range transitions.
    float m_OffsetDistance;          // OnApplyDirective: |m_FollowOffset|.
    // The original has a float here that the constructor sets to 150.0f; nothing reads it.
    float m_LeadClearanceScale;             // Ctor 2.0f; UpdateFollowerSteering's weight factor.
    // Ctor 400.0f; OnEvaluateReadiness's range; OnApplyDirective's failure path copies the op's
    // EngageRange.
    float m_EngageRange;
    float m_FollowRangeBias;             // Ctor 100.0f; UpdateFollowerSteering's range bias.
};
