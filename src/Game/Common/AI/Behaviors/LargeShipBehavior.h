// CLargeShipBehavior: the AI "move" behavior for large ships.
//
// Holds a CMoveIdea and a CFaceIdea.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "Common/IObjInspectImpl.h"

#include <cstddef>

class CLargeShipBehavior : public CBehavior  // retail: LargeShipBehavior
{
public:
    // inTypeID is the behavior type id (BEHAVIOR_LARGE_SHIP), forwarded to CBehavior's
    // constructor.
    explicit CLargeShipBehavior(int inTypeID);
    ~CLargeShipBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    // BEHAVIOR_READINESS_WEIGHTED for a cruiser-class owner (OBJ_CRUISER) that has a target,
    // BEHAVIOR_READINESS_DISABLED when m_Disabled is set, else BEHAVIOR_READINESS_NOT_READY.
    // The OBJ_CRUISER test is on GetType's out-parameter; its return value is discarded.
    int OnEvaluateReadiness(float value) override;

    // Without a target the behavior finishes. A station, cruiser or capital-ship target is
    // steered at directly and the decision held for 30 seconds (m_ThreatCooldown). Otherwise,
    // once m_AvoidanceScanCooldown runs out, the avoidance scan walks the AI target list:
    //   Pass 1 averages the positions of every candidate whose cached attitude is <= -0.6,
    //     the hostile contacts' centre.
    //   Pass 2, which runs only when m_ThreatCooldown has run down this tick, averages the
    //     positions of every OBJ_CRUISER / OBJ_TRANSPORT / OBJ_CAPITAL candidate within 1500
    //     units and offsets the goal 500 units away from that crowd's bearing.
    //   The goal is then clamped to within +/-50 units of our own altitude and abandoned if it
    //     is already within 100 units.
    //   Pass 3 sweeps a ray from us to the goal against every candidate's (radius + 500)
    //     sphere and pulls the goal back to the nearest hit, or latches "blocked" and commits
    //     both ideas instead when we are already inside somebody's envelope.
    // m_Move and m_Face then steer toward m_AvoidanceGoalPos.
    int Update();

    // Called by IBehaviorManager::UpdateBehaviorTick.
    int OnUpdate() override { return Update(); }

private:

public:

private:
    // 1500 until OnEngage refreshes it from GunGroups.ComputeGunRangeStats's average when that
    // succeeds. Nothing reads it.
    float m_AverageGunRange;
    CMoveIdea m_Move;
    CFaceIdea m_Face;

    // Starts at zero; Update() subtracts m_DeltaTime, and once negative the avoidance scan runs
    // and resets it to 5 seconds.
    float m_AvoidanceScanCooldown;
    // Starts at zero; decremented and clamped to 0; the immediate-threat branch and a
    // successful avoidance steer set it to 30 seconds.
    float m_ThreatCooldown;
    // The avoidance steering goal the scan computes (see Update); read by no other method.
    Vector m_AvoidanceGoalPos;
};
