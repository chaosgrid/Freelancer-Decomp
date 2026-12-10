// CStrafeBehavior: the AI behavior (BEHAVIOR_STRAFE) that makes strafing runs at a target or
// runs away to the side.
//
// StrafeMode lists its modes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class StrafeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

struct IObjInspect;          // IObjInspectImpl.h -- SelectStrafePoint's second argument

// CStrafeBehavior::m_StrafeMode and the mode argument of SelectStrafePoint.
enum StrafeMode
{
    STRAFE_MODE_ATTACK = 0,    // run at the target (scale m_AttackThrottle / m_TurnThrottle); re-picks at m_TriggerRange
    STRAFE_MODE_RUN_AWAY = 1,   // fly to the point m_StrafeDistance off to the side
    STRAFE_MODE_START = 2,     // ctor / SetContext / OnEngage value: Update picks the first attack point
};

class CStrafeBehavior : public CBehavior  // retail: StrafeBehavior
{
public:
    // m_StrafeMode starts at STRAFE_MODE_START.
    explicit CStrafeBehavior(int inTypeID);
    // The ideas' member destructors release their watchers; ~CBehavior runs after.
    ~CStrafeBehavior() override;

    CStrafeBehavior(CStrafeBehavior const&) = delete;
    CStrafeBehavior& operator=(CStrafeBehavior const&) = delete;

    // BindContext; on success binds m_Face, m_Move and m_Afterburner (in that order) to
    // (owner, sys, manager), then m_StrafeMode = STRAFE_MODE_START. Returns BindContext's
    // result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // CBehavior::OnEngage, avoidance on, the trigger range (m_TriggerRange), the ship's
    // forward extent (m_ForwardExtent), the strafe direction (-column 2), and the
    // personality's StrafeParams into m_StrafeDistance / m_AttackThrottle / m_TurnThrottle;
    // m_StrafeMode = STRAFE_MODE_START.
    void OnEngage() override;

    // m_Move.PublishTargetID(0), the three ideas' Commit (m_Move, m_Face, m_Afterburner),
    // then CBehavior::OnDisengage.
    void OnDisengage() override;

    // The argument is unused. BEHAVIOR_READINESS_WEIGHTED when
    // FormationLeaders.FollowerDirectiveGateA() is false, the target is no OBJ_FIGHTER /
    // OBJ_FREIGHTER / OBJ_GUNBOAT, this ship is one, and the target's speed squared is
    // <= 400; else BEHAVIOR_READINESS_NOT_READY; BEHAVIOR_READINESS_DISABLED when m_Disabled
    // is set. Stored in m_Readiness.
    int OnEvaluateReadiness(float unused) override;

    int OnUpdate() override;

    // With an op whose TargetID resolves through m_SysMgr's timer table: sets
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and returns true; otherwise clears it and returns false.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // STRAFE_MODE_ATTACK aims at target (or its subtarget), STRAFE_MODE_RUN_AWAY picks a point
    // m_StrafeDistance off to the side; both arms hand the point to m_Move and m_Face, and
    // every path ends with m_StrafeMode = mode.
    void SelectStrafePoint(StrafeMode mode, IObjInspect const* target);

private:
    // The original's unused members are noted below.
    // ---- CStrafeBehavior's own fields ----
    // OnEngage: engine speed * (1 + the 0.1-step loop counter); OnUpdate's STRAFE_MODE_ATTACK
    // re-picks the strafe point once the obstacle/target distance drops below it.
    float m_TriggerRange;
    // The original has four bytes here that no code touches.
    float m_StrafeDistance;      // OnEngage: StrafeParams.StrafeRunAwayDistance.
    Vector m_StrafeDir;          // OnEngage: -column 2 of the ship's rotation.
    float m_ForwardExtent;       // OnEngage: the watched object's archetype Min.z.
    StrafeMode m_StrafeMode;     // The constructor, SetContext and OnEngage set START.
    Vector m_StrafePoint;
    // OnEngage: StrafeParams.StrafeAttackThrottle (m_Move's throttle when the bearing to the
    // target is below pi/8).
    float m_AttackThrottle;
    float m_TurnThrottle;            // OnEngage: StrafeParams.StrafeTurnThrottle.
    // The original has an int here that the constructor and SetContext() set to 2 and OnEvaluateReadiness() to 1; nothing reads it.
    // The original has a byte here that SetContext() and OnEngage() zero; nothing reads it.
    // The original has an int here that SetContext() sets to 999; nothing reads it.
    // The original has an int here that SetContext() zeroes; nothing reads it.
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
};
