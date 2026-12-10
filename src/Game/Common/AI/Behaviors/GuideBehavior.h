// CGuideBehavior: the AI behavior that guides or escorts a ship along a point-to-point course.
//
// Holds the CDirectiveGotoOp and CDirectiveFollowOp it hands to the manager's Goto and Follow
// behaviors.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GuideBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"

#include <cstddef>

class CGuideBehavior : public CBehavior  // retail: GuideBehavior
{
public:
    // The argument is the behavior type id (14, "Guide").
    explicit CGuideBehavior(int inTypeID);
    ~CGuideBehavior() override;

    // Only binds the context.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Re-arm, capture the manager's Goto and Follow behaviors, hand them m_GotoOp/m_FollowOp
    // and engage both.
    void OnEngage() override;

    // Disengage both siblings and release their directive bit.
    void OnDisengage() override;

    // The argument is unread.
    int OnEvaluateReadiness(float value) override;

    // Take a pub::AI::CDirectiveGuideOp.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // ------------------------------------------------------------------
    // Body in GuideBehavior.cpp.
    //
    // The per-tick brain of the guide/escort behavior: an NPC leads the watched object
    // (m_EscortWatcher, in practice the player) along a course, hands the actual flying to one
    // of two sibling behaviors owned by the manager, and sends a numbered guide event to the
    // manager's notification callback whenever the escort's progress crosses a threshold.
    //
    // Steps:
    //   1. Guards. No m_EscortWatcher object -> clear BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and
    //      return BEHAVIOR_UPDATE_ABORTED. No m_OwnerContext -> return BEHAVIOR_UPDATE_ABORTED
    //      without touching m_StateFlags.
    //   2. Refresh m_GuideDestination from m_GotoOp.GotoKind:
    //        GOTO_KIND_OBJECT -> m_DestinationWatcher's world position via
    //             GetIfacePositionOrZero; if m_DestinationWatcher is unset, clear the flag, report
    //             DIRECTIVE_RESULT_TARGET_LOST and return BEHAVIOR_UPDATE_FINISHED.
    //        GOTO_KIND_POINT -> a straight copy of m_GotoOp.Destination.
    //        anything else -> m_GuideDestination keeps whatever the last tick put there.
    //   3. m_ArrivalRadius = m_GotoOp.ArrivalRange; then three steering queries on SelfTarget:
    //      clearance (to the escort), radialClearance (to m_GuideDestination) and dist (the
    //      escort's position to m_GuideDestination).
    //   4. Two independent "is the escorted object already with me" tests, either of which
    //      clears m_EscortFollowing: (a) the escort runs BEHAVIOR_FORMATION and its formation
    //      leader is this ship -- this one also latches leaderIsSelf; (b) the escort's id is
    //      among this ship's formation followers.
    //   5. m_SampleElapsed accumulates m_DeltaTime until it passes m_SampleInterval (ctor
    //      10.0f). Then it samples: m_ProgressDelta = previous m_LastSampleDistance - dist
    //      (distance closed since the last sample, positive == closing), m_ApproachAngleRad =
    //      acos(clamped dot of the escort's negated forward axis with the normalized delta from
    //      it to m_GuideDestination) == how far off course it is pointing, then
    //      m_LastSampleDistance = dist and m_SampleElapsed = 0. Step 6 runs only on a sampling
    //      tick.
    //   6. The event table, two mirror halves selected by m_EscortFollowing:
    //        following: LEAD_FOLLOW_NEG = fell behind hard (m_ProgressDelta <
    //                   m_ProgressLowThreshold), LEAD_FOLLOW_POS_APP_OFF = caught up hard but
    //                   pointing away (m_ProgressDelta > m_ProgressHighThreshold and
    //                   m_ApproachAngleRad > m_CourseAngleThreshold), LEAD_FOLLOW_POS = caught up
    //                   hard and pointing the right way, LEAD_FOLLOW_FLAT = neither, but
    //                   clearance dropped below m_EscortMinClearance. All but LEAD_FOLLOW_POS
    //                   clear m_EscortFollowing.
    //        leading:   LEAD_GOTO_NEG = fell behind hard, LEAD_GOTO_POS = caught up, on course
    //                   and inside m_EscortMaxClearance, LEAD_GOTO_FLAT = steady but outside
    //                   m_EscortMaxClearance, LEAD_SELF = the "leader is me" shortcut.
    //                   LEAD_GOTO_POS and LEAD_GOTO_FLAT set m_EscortFollowing.
    //      The dist < radialClearance flag gates them unevenly: LEAD_FOLLOW_NEG,
    //      LEAD_FOLLOW_POS_APP_OFF, LEAD_FOLLOW_FLAT, LEAD_GOTO_NEG and LEAD_GOTO_FLAT are
    //      suppressed when it is set, LEAD_SELF's second entry requires it, and LEAD_GOTO_POS,
    //      LEAD_FOLLOW_POS and LEAD_SELF's leaderIsSelf entry ignore it.
    //      Each event is an IBehaviorManager::NotifyGuideEvent(selfID, watchedID, code,
    //      clearance, &m_GuideDestination), the lead-event sibling of NotifyFollowEvent.
    //   7. Hand off to a sibling: m_EscortFollowing set -> m_FollowDelegate drives and
    //      m_GotoDelegate is parked; m_EscortFollowing clear -> the reverse. A transition
    //      disengages the outgoing one, applies this class's matching op to the incoming one and
    //      engages it; no transition just hands m_DeltaTime to the active one and ticks it.
    //   8. Termination test: if the radial clearance to m_GuideDestination exceeds
    //      m_ArrivalRadius, or the intercept clearance to the escort exceeds
    //      m_GotoOp.TetherNearRange, the directive is still running -> BEHAVIOR_UPDATE_RUNNING.
    //      Otherwise clear the flag, report DIRECTIVE_RESULT_COMPLETED and return
    //      BEHAVIOR_UPDATE_FINISHED. (BEHAVIOR_UPDATE_FINISHED from m_GotoDelegate skips
    //      straight to the intercept test.)
    int Update();

    // IBehaviorManager::UpdateBehaviorTick calls this each tick.
    int OnUpdate() override { return Update(); }
    // ------------------------------------------------------------------

    // Releases m_EscortWatcher when its object id equals leftID.
    void OnObjectLeftSystem(unsigned int leftID) override;

    // m_EscortWatcher's object or null.
    IObjRW const* GetTarget() override;

private:
    // The eight guide-event call sites in Update() differ only in the event code. The own ship
    // is asked for its id first, then the escorted object, then the manager is called; the
    // order matters because both are virtual calls on live game objects.
    void FireGuideEvent(IObjRW* watched, AITarget* navElem, int eventCode, float clearance);

public:

private:
    BaseWatcher m_EscortWatcher;       // Zeroed by ctor; cleared by dtor. The escorted object.
    // Ctor 0. OnApplyDirective copies CDirectiveGuideOp::GuideRange; OnEvaluateReadiness
    // passes it to IsWithinInterceptRangeOfIface as the range.
    float m_GuideRange;
    // Set to 1 by ctor. OnApplyDirective overwrites it from CDirectiveGuideOp::StartFollowing;
    // OnEngage seeds m_EscortFollowing from it.
    unsigned char m_StartFollowing;
    // OnApplyDirective: GotoParams.TetherNearRange. Update() compares the intercept clearance
    // with it.
    float m_EscortMaxClearance;
    // The original has a field here that OnApplyDirective sets to GotoParams.TetherFarRange;
    // nothing reads it.
    // Zeroed by ctor; written by OnApplyDirective from the follow offset's length. Update()
    // compares the intercept clearance with it.
    float m_EscortMinClearance;
    // The live guide destination point. Update() refreshes it each tick either from
    // m_DestinationWatcher's world position or from m_GotoOp.Destination, then uses it as the
    // reference point for every clearance/distance query and passes its address as the 5th
    // argument of every guide event.
    Vector m_GuideDestination;
    // Update() reloads it from m_GotoOp.ArrivalRange every tick and compares the radial
    // clearance against it to decide whether the directive is done.
    float m_ArrivalRadius;
    // Written only on a sampling tick: the previous m_LastSampleDistance minus the current
    // distance, i.e. how much ground was closed since the last sample. Drives the guide event
    // table.
    float m_ProgressDelta;
    // Written only on a sampling tick: the acos of the clamped dot between the escorted ship's
    // negated forward axis and the normalized delta to m_GuideDestination -- an angle in
    // radians, compared against m_CourseAngleThreshold.
    float m_ApproachAngleRad;
    // The manager's Goto (dispatch table entry 2) and Follow (entry 17) behaviors, captured by
    // OnEngage and OnApplyDirective. Update drives them, handing m_GotoDelegate &m_GotoOp and
    // m_FollowDelegate &m_FollowOp, alternating by m_EscortFollowing.
    CBehavior* m_GotoDelegate;
    CBehavior* m_FollowDelegate;

    pub::AI::CDirectiveGotoOp m_GotoOp;
    pub::AI::CDirectiveFollowOp m_FollowOp;

    BaseWatcher m_DestinationWatcher;        // Zeroed by ctor; cleared by dtor.
    // Ctor 10.0f; OnApplyDirective: CDirectiveGuideOp::SampleInterval.
    float m_SampleInterval;
    // Zeroed by ctor; Update() adds m_DeltaTime. The sampling-period accumulator.
    float m_SampleElapsed;
    // Distance to m_GuideDestination at the last sampling tick.
    float m_LastSampleDistance;
    // The original has a float here that OnApplyDirective() sets from the op's FieldAC; nothing reads it.
    // Ctor -10.0f; OnApplyDirective: CDirectiveGuideOp::ProgressLowThreshold.
    float m_ProgressLowThreshold;
    // Ctor 10.0f; OnApplyDirective: CDirectiveGuideOp::ProgressHighThreshold.
    float m_ProgressHighThreshold;
    // Ctor pi/8; OnApplyDirective: CDirectiveGuideOp::CourseAngleThreshold.
    float m_CourseAngleThreshold;
    // The "escort is following me" latch that picks which delegate drives; seeded from
    // m_StartFollowing by OnEngage.
    unsigned char m_EscortFollowing;
};

