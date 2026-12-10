// CDelayBehavior: the AI behavior that waits a number of seconds and then notifies its owner.
//
// The shape of CIdleBehavior (a CIdleIdea) plus two floats.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

#include <cstddef>

class CDelayBehavior : public CBehavior  // retail: DelayBehavior
{
public:
    // The argument is the behavior type id (BEHAVIOR_DELAY), passed by the factory.
    explicit CDelayBehavior(int inTypeID);
    ~CDelayBehavior() override;

    // CBehavior::BindContext; on success m_Idle.SetContext(m_OwnerContext, m_SysMgr, manager),
    // then zeroes m_DelayDuration and m_DelayElapsed.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Run as OnEngage: CBehavior::OnEngage, then m_DelayElapsed = 0.
    void ResetTickState();

    // Run as OnDisengage: m_Idle.Commit(), then CBehavior::OnDisengage.
    void Disengage();

    // Run as OnEvaluateReadiness: BEHAVIOR_READINESS_DISABLED when m_Disabled is set, else
    // BEHAVIOR_READINESS_WEIGHTED; stored in m_Readiness and returned.
    int SetModeFromFlags();

    // Aborts without an owner. Otherwise ticks m_Idle and adds m_DeltaTime to m_DelayElapsed;
    // once that exceeds m_DelayDuration, m_DelayElapsed is set to -1e8 and the manager gets
    // DIRECTIVE_RESULT_COMPLETED for BEHAVIOR_DELAY. Returns BEHAVIOR_UPDATE_RUNNING.
    int Update();

    // IBehaviorManager::UpdateBehaviorTick calls OnUpdate.
    int OnUpdate() override { return Update(); }

    // Sets both m_DelayDuration and m_DelayElapsed to op->DelaySeconds (as in the original,
    // not m_DelayElapsed = 0 as SetContext/ResetTickState do), sets
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED, returns true.
    bool ApplyDirective(pub::AI::CDirectiveDelayOp const* op);

    void OnEngage() override { ResetTickState(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return ApplyDirective(static_cast<pub::AI::CDirectiveDelayOp const*>(directiveOp)); }

public:

private:
    CIdleIdea m_Idle;
    // Zeroed by SetContext(); set to op->DelaySeconds by ApplyDirective(); compared against
    // m_DelayElapsed in Update().
    float m_DelayDuration;
    // Zeroed by SetContext()/ResetTickState(); set to op->DelaySeconds by ApplyDirective();
    // accumulated by Update() and set to -1e8 once it exceeds m_DelayDuration.
    float m_DelayElapsed;
};
