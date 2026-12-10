// CNullBehavior: the AI "do nothing" placeholder behavior.
//
// Its own methods return constants. SetContext does not call BindContext, so CBehavior's
// fields keep their constructor values. The original has no constructor of its own.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

#include <cstddef>

class CNullBehavior : public CBehavior  // retail: NullBehavior
{
public:
    // inTypeID is the behavior type id (BEHAVIOR_NULL), forwarded to CBehavior's constructor.
    explicit CNullBehavior(int inTypeID);
    ~CNullBehavior() override;

    // Returns true and touches nothing (no BindContext call).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Returns BEHAVIOR_UPDATE_FINISHED.
    int Update();

    // Called by IBehaviorManager::UpdateBehaviorTick.
    int OnUpdate() override { return Update(); }

    // OnEngage and OnDisengage do nothing; the CBehavior versions would reset the behavior's
    // state and the pathfind manager's. CBehavior::OnEvaluateReadiness is pure.
    void OnEngage() override {}
    void OnDisengage() override {}
    int OnEvaluateReadiness(float) override { return BEHAVIOR_READINESS_WEIGHTED; }

    // No fields of its own; CBehavior's keep their constructor values.
};
