// CIdleBehavior: the AI behavior that idles or loiters.
//
// A direct child of CBehavior, not of CBaseFollowerBehavior; it embeds a CIdleIdea.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

#include <cstddef>

class CIdleBehavior : public CBehavior  // retail: IdleBehavior
{
public:
    // inTypeID is the behavior type id (BEHAVIOR_IDLE), forwarded to CBehavior's constructor.
    explicit CIdleBehavior(int inTypeID);
    ~CIdleBehavior() override;

    // BindContext; on success also binds m_Idle to the owner, m_SysMgr and the manager.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Only runs CBehavior::OnEngage.
    void ResetTickState();

    // m_Idle.Commit(), then CBehavior::OnDisengage.
    void Disengage();

    // m_Readiness = BEHAVIOR_READINESS_DISABLED when m_Disabled is set, else
    // BEHAVIOR_READINESS_WEIGHTED; returns it.
    int SetModeFromFlags();

    // Without an owner context, BEHAVIOR_UPDATE_ABORTED; otherwise runs
    // m_Idle.Update(m_DeltaTime) (result discarded) and returns BEHAVIOR_UPDATE_RUNNING.
    int Update();

    // Called by IBehaviorManager::UpdateBehaviorTick.
    int OnUpdate() override { return Update(); }

    // Sets BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and returns true.
    bool RequestFlag();

    // The readiness and directive arguments are unused.
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const*) override { return RequestFlag(); }

public:
private:
    CIdleIdea m_Idle;
};
