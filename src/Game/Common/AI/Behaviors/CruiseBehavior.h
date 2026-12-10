// CCruiseBehavior: the AI behavior that engages the ship's cruise engine.
//
// A child of CBehavior with no field of its own; OnEngage and OnDisengage call
// ThrustManager::EngageCruise.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

#include <cstddef>

class CCruiseBehavior : public CBehavior  // retail: CruiseBehavior
{
public:
    // The argument is the behavior type id (BEHAVIOR_CRUISE), passed by the factory.
    explicit CCruiseBehavior(int inTypeID);
    ~CCruiseBehavior() override;

    // CBehavior::BindContext only.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Run as OnEngage: CBehavior::OnEngage, then ThrustManager::EngageCruise(true).
    void Engage();

    // Run as OnDisengage: ThrustManager::EngageCruise(false), then CBehavior::OnDisengage.
    void Disengage();

    // Run as OnEvaluateReadiness: BEHAVIOR_READINESS_DISABLED when m_Disabled is set, else
    // BEHAVIOR_READINESS_WEIGHTED; stored in m_Readiness and returned.
    int SetModeFromFlags();

    // BEHAVIOR_UPDATE_RUNNING with an owner, else BEHAVIOR_UPDATE_ABORTED; stored in
    // m_UpdateResult and returned.
    int Update();

    // IBehaviorManager::UpdateBehaviorTick calls OnUpdate.
    int OnUpdate() override { return Update(); }

    void OnEngage() override { Engage(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    EvaluateResult Evaluate(unsigned int) override { return (EvaluateResult)1; }
};
