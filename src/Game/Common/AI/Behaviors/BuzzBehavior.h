// CBuzzBehavior: the AI maneuver that heads away from a target, heads back toward it and passes
// by (break-away, straight-by or engine-kill pass).
//
// It embeds five ideas (move, face, afterburner, dodge, break-away).
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BuzzBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/DodgeIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"
#include "Common/IObjInspectImpl.h"
#include "Common/AISteer.h"   // AITarget + the three intercept probes Update() calls

#include <cstddef>

// CBuzzBehavior::m_BuzzState, the buzz stage.
enum BuzzState
{
    BUZZ_STATE_HEAD_AWAY = 0,
    BUZZ_STATE_HEAD_TOWARD = 1,
    BUZZ_STATE_PASS_BY = 2,
};

// CBuzzBehavior::m_HeadTowardStyle, drawn from the BuzzHeadTowardStyleWeight* keys.
enum BuzzHeadTowardStyle
{
    BUZZ_HEAD_STRAIGHT_TO = 0,
    BUZZ_HEAD_SLIDE = 1,
    BUZZ_HEAD_WAGGLE = 2,
};

// CBuzzBehavior::m_PassByStyle, drawn from the BuzzPassByStyleWeight* keys.
enum BuzzPassByStyle
{
    BUZZ_PASS_BREAK_AWAY = 0,   // ticks the BreakAwayIdea
    BUZZ_PASS_STRAIGHT_BY = 1,
    BUZZ_PASS_ENGINE_KILL = 2,  // ThrustManager::SetEngineActive(false)
};

class CBuzzBehavior : public CBehavior  // retail: BuzzBehavior
{
public:
    // The argument is the behavior type id (BEHAVIOR_BUZZ), passed by the factory.
    explicit CBuzzBehavior(int inTypeID);
    ~CBuzzBehavior();

    // CBehavior::BindContext, then SetContext on all five ideas, interleaved with the MoveIdea's
    // configuration (fly-through stop, a thrust bearing of pi, engine mode, no arrival range).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Run as OnEngage. Resets CBehavior's tick state, restarts at the head-away stage, copies
    // the dodge and break-away tunables from the personality and re-draws m_HeadTowardStyle,
    // m_PassByStyle and m_MinDistanceToHeadToward with rand()-driven weighted picks.
    void RecomputeApproach();

    // Run as OnDisengage. Commits all five ideas, the FaceIdea first, then
    // CBehavior::OnDisengage.
    void Disengage();

    // Run as OnEvaluateReadiness. While m_HeadAwayElapsed is below m_MaxTimeToHeadAway, a
    // fighter or freighter target with FollowerDirectiveGateA() false gives
    // BEHAVIOR_READINESS_WEIGHTED, anything else BEHAVIOR_READINESS_NOT_READY; otherwise the
    // timer resets. m_Disabled forces BEHAVIOR_READINESS_DISABLED.
    int EvaluateReadiness();

    // One tick of the buzz against the current target: the fast path while the target is
    // aligned ahead and close, otherwise the head-away, head-toward and pass-by stages. Keeps
    // the result in m_UpdateResult.
    int Update();

    // IBehaviorManager::UpdateBehaviorTick stores the tick delta in m_DeltaTime and calls
    // OnUpdate.
    int OnUpdate() override { return Update(); }

    // OnEvaluateReadiness ignores its float argument.
    void OnEngage() override { RecomputeApproach(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return EvaluateReadiness(); }

private:
    // ---- The steps of Update (BuzzBehavior.cpp).
    int FlyFastPath(AITarget& target);
    int FlyStages(AITarget* self, AITarget& target, IObjRW* handle);
    int HeadAway(AITarget* self, AITarget& target);
    void RunHeadAwayStyle(AITarget* self, AITarget& target);
    void TurnAwayFromTarget(AITarget* self, AITarget& target);
    void StartHeadToward();
    int HeadToward(AITarget* self, AITarget& target);
    void StartPassBy();
    void RunHeadTowardStyle(AITarget* self, AITarget& target);
    bool IsTargetWithinAngle(AITarget* self, AITarget& target, float maxAngle);
    void WaggleTowardTarget(AITarget* self, AITarget& target);
    void AcquireLockAtFullThrottle();
    int PassBy(AITarget& target, IObjRW* handle);
    void RunPassByStyle(AITarget& target, IObjRW* handle);
    void MoveAlongHeading();
    void UpdateFaceIdea();
    void NotifyFormationLeader(bool breakApart, float breakTime, bool regroup);

    // Sets the DodgeIdea's style and interval pair (the personality's dodge pair, or its slide
    // pair for the slide).
    void SetDodgeFate(int fate, float interval, float intervalVariance);

    // SetDodgeFate, then ticks the DodgeIdea.
    void ApplySteeringFate(int fate, float interval, float intervalVariance);

    // Points the FaceIdea and the MoveIdea at the current target
    // (TargetManager::GetTarget), ticks the FaceIdea, ticks or commits the afterburner by
    // IsAlignedAndOutsideHeadingCone, and flies the MoveIdea along the own heading. Writes no
    // field of its own.
    void AcquireLockEffects();

    // The timer table's IsTimer0Active, IsTimer5Active and IsTimer4Active.
    static bool CheckNavHelperTimeout(SystemManager* sysMgr);
    static bool IsRollDamageTimerActive(SystemManager* sysMgr);
    static bool IsAfterburnerDamageTimerActive(SystemManager* sysMgr);

    // The orientation from GetTransform() of the target and of the own ship.
    static Matrix const& FetchHandleBasis(IObjInspect const* handle);
    static Matrix const& FetchNavCandidateBasis(SystemManager* sysMgr);

    // The angle AngleToBasisZColumn3 measures from the own ship's orientation and cached
    // position to candidatePos. Returned unrounded, as the callers compare it.
    static double ReadCandidateMetric(SystemManager* sysMgr, Vector const& candidatePos);

public:

private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    CDodgeIdea m_Dodge;

    CBreakAwayIdea m_BreakAway;

    // The original has a Vector here that RecomputeApproach() sets to RandomVector(1.0f); nothing reads it.
    // The original has a float here that SetContext() sets to 300.0f; nothing reads it.
    // The original has a byte here that SetContext() and RecomputeApproach() zero; nothing reads it.
    // Per-tick accumulator compared against m_FastPathMaxDuration in Update(); the original's
    // constructor leaves it unset (RecomputeApproach() zeroes it), here it starts at zero.
    float m_FastPathElapsed;
    float m_FastPathMaxDuration;  // Set to 5.0f by RecomputeApproach(). Threshold for m_FastPathElapsed.
    // Reset to 0 by RecomputeApproach(); accumulator compared against m_AfterburnerDelay in Update().
    float m_AlignedElapsed;

    float m_AfterburnerDelay;     // Ctor 1.5f. Threshold for m_AlignedElapsed.

    // The fields below are set from the personality's [BuzzHeadTowardBlock] (BuzzHeadParams) and
    // [BuzzPassByBlock] (BuzzPassParams) keys, which RecomputeApproach() copies in.

    // The buzz stage. RecomputeApproach() and the pass-by timeout reset it to BUZZ_STATE_HEAD_AWAY.
    //   BUZZ_STATE_HEAD_AWAY: its timer (m_HeadAwayElapsed) runs against m_MaxTimeToHeadAway and
    //       it is left when IsWithinInterceptRange(m_MinDistanceToHeadToward) fails;
    //   BUZZ_STATE_HEAD_TOWARD: on entry the formation notifications are gated by
    //       BreakApartFormationOnBuzzHeadToward / RegroupFormationOnBuzzHeadToward;
    //   BUZZ_STATE_PASS_BY: entered under the ...OnBuzzPassBy flags and BuzzDropBombOnPassBy;
    //       its timer (m_PassByElapsed) runs against m_PassByTime.
    int m_BuzzState;
    // A BuzzHeadTowardStyle, weighted pick over the BuzzHeadTowardStyleWeight* keys.
    // BUZZ_HEAD_SLIDE uses the BuzzSlideIntervalTime pair, the others the BuzzDodgeIntervalTime
    // pair.
    int m_HeadTowardStyle;
    // A BuzzPassByStyle, weighted pick over the BuzzPassByStyleWeight* keys.
    int m_PassByStyle;
    // Ctor 500.0f; RecomputeApproach(): BuzzMinDistanceToHeadToward scaled by
    // (1 + r * BuzzMinDistanceToHeadTowardVariancePercent), r in [-1, 1).
    float m_MinDistanceToHeadToward;
    // The original has a float here that the constructor sets to 1.5f; nothing reads it.
    float m_DistanceToPassBy;          // Ctor 100.0f; BuzzDistanceToPassBy.
    // The original has a float here that the constructor sets to 5.0f; nothing reads it.
    float m_PassByTime;                // Ctor 3.0f; BuzzPassByTime.
    // Ctor 0. m_DeltaTime sum in the pass-by stage, compared against m_PassByTime.
    float m_PassByElapsed;
    float m_MaxTimeToHeadAway;         // Ctor 6.0f; BuzzMaxTimeToHeadAway.
    // Ctor 0. m_DeltaTime sum in the head-away stage, compared against m_MaxTimeToHeadAway
    // (Update() and EvaluateReadiness()).
    float m_HeadAwayElapsed;
    // Set to 300.0f by RecomputeApproach(). The fast path runs only while
    // GetInterceptClearance(...) < m_FastPathRange.
    float m_FastPathRange;
    // Ctor 0; BuzzPassByRollThrottle (the z of FaceIdea::SetAxis in BUZZ_PASS_STRAIGHT_BY).
    float m_PassByRollThrottle;
    // Ctor 1.0f; BuzzHeadTowardEngineThrottle (MoveIdea::SetThrottle in AcquireLockEffects()).
    float m_HeadTowardEngineThrottle;
    // Ctor 1.0f; BuzzHeadTowardTurnThrottle (FaceIdea::SetTurnThrottle in AcquireLockEffects()).
    float m_HeadTowardTurnThrottle;
};
