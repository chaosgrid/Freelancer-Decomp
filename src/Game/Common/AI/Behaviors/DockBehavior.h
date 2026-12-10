// CDockBehavior: the AI docking-maneuver state machine.
//
// Derives from CBehavior and IObjAffect::CRequestCB, through which the answer to the dock or
// lane request arrives.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DockBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"
#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/SplineMoveIdea.h"
#include "ProximityWatcher.h"

#include <cstddef>

// CDockBehavior::m_DockState, the state EnterState switches into and UpdateApproachTail /
// CheckCanProceed switch on. The final approach runs over the three dock
// hardpoints from the outer one (m_InterceptPoint) through the middle one (m_DestPoint) to the
// dock point (m_DockPoint).
enum DockState
{
    DOCK_STATE_IDLE = 0,         // Disengage / OnApplyDirective leave it here
    DOCK_STATE_GOTO = 1,         // flying to the target under the Goto behavior (NavPilotPtr)
    DOCK_STATE_APPROACH = 2,     // flying to m_InterceptPoint with the Move / Face ideas
    DOCK_STATE_REQUEST = 3,      // UpdateApproachTail issues the dock request (RequestEvent)
    DOCK_STATE_AWAIT_REPLY = 4,   // stopped while the request is pending (m_RequestPending); OnResult answers
    DOCK_STATE_OUTER_POINT = 6,  // to the outer hardpoint in m_InterceptOrient; a lane ring or gate faces m_DestPoint
    DOCK_STATE_MIDDLE_POINT = 7, // to the middle hardpoint in m_DestOrient (skipped with m_StraightApproach)
    DOCK_STATE_SPLINE = 8,       // trade lane / jump gate final approach on the spline (m_SplineMove)
    DOCK_STATE_DOCK_POINT = 9,   // the last move onto the dock point; a lane ring then starts GoTradelane
    DOCK_STATE_IN_TRADELANE = 10, // after a successful GoTradelane, until the lane is left
    DOCK_STATE_COOLDOWN = 0xb,   // waits m_CooldownTimer, then Disengage + RecomputeApproach
    DOCK_STATE_DONE = 0xc,       // finishes with DIRECTIVE_RESULT_COMPLETED
    DOCK_STATE_FAILED = 0xd,     // finishes with DIRECTIVE_RESULT_FAILED
};

class CDockBehavior : public CBehavior, public IObjAffect::CRequestCB  // retail: DockBehavior
{
public:
    // The argument is the behavior type id (BEHAVIOR_DOCK), passed by the factory.
    explicit CDockBehavior(int inTypeID);

    ~CDockBehavior() override;

    // Run as OnEvaluateReadiness: BEHAVIOR_READINESS_WEIGHTED with
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED set, else BEHAVIOR_READINESS_NOT_READY; m_Disabled forces
    // BEHAVIOR_READINESS_DISABLED. Stored in m_Readiness and returned.
    int SetModeFromFlags();

    // Run as AllowUserSteering: m_DockState is none of OUTER_POINT, MIDDLE_POINT, SPLINE and
    // IN_TRADELANE.
    bool IsClearanceState() const;

    // Run as GetTarget and GetDockTarget: m_TargetWatcher's object, or null.
    IObjRW* GetWatchedRawBlock() const;

    // Run as OnUpdate: the early outs, the player owner's TradeLaneDisrupted voice latch
    // (m_LaneDisruptedNotified), release of both ideas while the target moves faster than
    // sqrt(0.3), else the m_ProxWatcher zone update and UpdateApproachTail.
    int Update();

    // The tail half of Update(), its only caller. Returns the result left in m_UpdateResult.
    int UpdateApproachTail();

    // IBehaviorManager::UpdateBehaviorTick calls OnUpdate.
    int OnUpdate() override { return Update(); }

    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void OnObjectLeftSystem(unsigned int leftID) override;
    void OnEngage() override { RecomputeApproach(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    EvaluateResult Evaluate(unsigned int) override
    { return (EvaluateResult)CheckClearanceProgress(); }
    bool AllowUserSteering() override { return IsClearanceState(); }
    void SetDirection(Vector const& dir) override { SubmitGotoDirective(dir); }
    // Forwarded to the Goto pilot when there is one.
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    // CBehavior's own bodies, run only while a Goto pilot is attached.
    void SetAfterburner(bool on) override;
    void SlideStrafeBurst(StrafeDir dir) override;
    void OnEvent(BehaviorManagerEvent const* event) override { OnWatchedObjectDestroyed(event); }

    // Copies m_DockOp to *out and returns whether BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set.
    // Only CFleeBehavior calls it.
    bool CopyDockOp(pub::AI::CDirectiveDockOp* out) const;
    IObjRW const* GetTarget() override { return GetWatchedRawBlock(); }
    IObjRW* GetDockTarget() override { return GetWatchedRawBlock(); }

    // The IObjAffect::CRequestCB override: the answer to the dock or lane request. It moves on
    // through EnterState and RefreshApproachState.
    bool OnResult(int requestEvent, int response, int dockPortIndex) override;

    // CBehavior::BindContext (false when the owner or the system manager is null) gates the
    // rest: resets m_InTradeLane/m_LaneDisruptedNotified, sets the context of m_Move,
    // m_GotoDirective.Idea, m_Face and m_SplineMove, zeroes m_DestPointOffset and
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED, and reads the own "hpmount" hardpoint into
    // m_HPMountOffset. Returns the binder's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager) override;

    // Run as OnEngage. Enters DOCK_STATE_FAILED when m_TargetWatcher has no object; otherwise
    // resets m_DockPortIndex and m_StraightApproach, sets m_BrakingDistance from the engine
    // speed's coast distance times 1.4 and allows avoidance. For a lane target (sign bit of
    // m_TargetType's low byte) it reads the lane start into m_LaneNextRing, m_DestPoint and
    // m_ApproachDirection and builds m_DestOrient with LookMatrixYup; for a jump gate it
    // refreshes the approach state. A player owner 10000 or more from the target enters
    // DOCK_STATE_FAILED with SHIP_VOICE_DOCK_TOO_FAR, otherwise DOCK_STATE_GOTO follows; then
    // the MoveIdea's offset and thrust bearing are reset and m_MaxApproachSpeed is set to 1000.
    void RecomputeApproach();

    // Run as OnDisengage: gives up the maneuver.
    //   * DOCK_STATE_IDLE: returns unless m_ApproachCleared; else resets
    //     m_TerminalType/m_RequestedDockPortIndex/m_ApproachCleared and cancels the owner's
    //     dock request.
    //   * Otherwise LockManeuvers(false) and releases the Goto pilot, then by m_TargetType's
    //     sign bit: set -> fly-through stop style, the lane exit request gated by
    //     m_InTradeLane/m_TradeLaneExited and the lane request cancel gated by
    //     m_RequestPending; clear -> fly-through stop style for a player owner in
    //     DOCK_STATE_GOTO, else throttle cut, and unless BEHAVIOR_FLAG_DISENGAGE_REQUESTED the
    //     resets and the dock request cancel.
    //   * Shared tail: clears m_RequestPending/m_InTradeLane, commits m_GotoDirective.Idea,
    //     m_Face and m_Move, allows avoidance, SetShieldActive(1), CBehavior::OnDisengage,
    //     m_DockState = DOCK_STATE_IDLE.
    void Disengage();

    // Run as Evaluate. Returns 1 or 2 (an EvaluateResult, hence int). 1 while m_InTradeLane;
    // 2 without a target. Otherwise the target's type bits decide (lane rings, jump gates and
    // jump holes; docking rings and stations with dock hardpoints; planets and moons with a
    // base that an object docks at) whether the status and speed checks follow (status above
    // 0, speed squared below 0.3): 1 if both pass, else 2.
    int CheckClearanceProgress();

    // Run as SetDirection. No-op without a Goto pilot. A non-zero referencePoint (unordered
    // included) goes to the pilot's SetDirection. A zero one builds a
    // pub::AI::CDirectiveGotoOp (arrival range 1000, tether from m_ProxWatcher, destination
    // m_DestPoint for jump gates and lane rings, else the watched object) and hands it to the
    // pilot's OnApplyDirective.
    void SubmitGotoDirective(Vector const& referencePoint);

    // Run as OnEvent. EVENT_TRADELANE: when the owner leaves the lane whose entrance is the
    // watched object, sets m_TradeLaneExited and enters DOCK_STATE_DONE.
    // EVENT_OBJECT_LEFT_SYSTEM: when the own ship is the one that left, enters
    // DOCK_STATE_DONE. Any other event, or a non-matching id, is ignored.
    void OnWatchedObjectDestroyed(BehaviorManagerEvent const* event);

    // The state entry; not a virtual. Callers: RecomputeApproach, OnResult,
    // OnWatchedObjectDestroyed and UpdateApproachTail.
    void EnterState(DockState newState);

private:
    // Helpers of UpdateApproachTail()/EnterState().
    bool CheckCanProceed();
    // Builds the final-approach spline (m_Spline) and hands it to m_SplineMove.
    void BuildFinalApproachSpline();

    // Computes this tick's linear and angular speed caps and pushes them into the three idea
    // sub-objects; see the .cpp.
    void AdvancePreamble();
    // The double 0.6, the multiplier EnterState() applies to m_DockPointRadius for
    // DOCK_STATE_DOCK_POINT.
    static double const ENTER_STATE9_RADIUS_SCALE;

    static float QueryHandleRange(void* handleField, int mode);


    // Disengage's three RequestCancel calls on the owner (requestType, the target id, 0).
    void CancelOwnerRequest(int requestType);
    // Re-reads the dock hardpoints of m_TargetWatcher's
    // object for m_DockPortIndex into the approach fields and sets m_StraightApproach / m_ApproachDirection.
    // Called from RecomputeApproach() and OnResult()'s requestEvent==0 path.
    void RefreshApproachState();

public:
    BaseWatcher const& GetTargetWatcher() const { return m_TargetWatcher; }
    int GetDockPortIndex() const { return m_DockPortIndex; }

private:
    struct LayoutCheck;

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CSplineMoveIdea m_SplineMove;

    // A CAfterburnerIdea followed by the manager's Goto behavior pointer. EnterState and
    // Disengage commit the idea; SetContext sets its context.
    struct GotoDirectiveHandle
    {
        CAfterburnerIdea Idea;
        CBehavior* NavPilotPtr;              // the manager's Goto behavior
    };
    GotoDirectiveHandle m_GotoDirective;

    pub::AI::CDirectiveDockOp m_DockOp;

    DockState m_DockState;    // Zeroed by the constructor; the EnterState() state.
    // Zeroed by the constructor and cleared by the destructor. GetWatchedRawBlock() reads its
    // watched pointer.
    BaseWatcher m_TargetWatcher;
    // The dock target's object type bits (OnApplyDirective); zeroed by the constructor.
    unsigned m_TargetType;
    int m_RequestedDockPortIndex;    // Set to -1 by OnApplyDirective()/Disengage().
    unsigned char m_ApproachCleared; // Cleared by Disengage().
    // EnterState(DOCK_STATE_APPROACH): the watched object's size times 0.5f
    // (OBJ_TRADELANE_RING) or 1/3 (OBJ_JUMP_GATE). The constructor leaves it unwritten, as in
    // the original.
    float m_StandOffRadius;
    // Written by RecomputeApproach() from the coast distance at engine speed.
    float m_BrakingDistance;
    // The DOCK_STATE_COOLDOWN elapsed seconds UpdateApproachTail() accumulates and EnterState()
    // clears.
    float m_CooldownTimer;
    // Set by RefreshApproachState when the three dock hardpoints lie on one line, so the
    // middle one is skipped; cleared by RecomputeApproach().
    unsigned char m_StraightApproach;
    ICRSplineSegment m_Spline;

    // The next lane ring: an out-param of GetLaneStart in RecomputeApproach, also set by
    // OnApplyDirective from the op's NextRingID. UpdateApproachTail null-tests it and reads
    // its id.
    IObjInspect const* m_LaneNextRing;
    // An out-param of the same GetLaneStart call; input to LookMatrixYup for m_DestOrient.
    Vector m_ApproachDirection;
    // Set once GoTradelane succeeded; Disengage then requests the lane exit.
    unsigned char m_InTradeLane;
    // Set when the owner leaves the watched lane ring (OnEvent); Disengage then skips
    // RequestExitTradelane.
    unsigned char m_TradeLaneExited;
    // Set once the dock/lane request is sent or GoTradelane succeeds; Disengage cancels the
    // request.
    unsigned char m_RequestPending;
    // One-shot latch of the player's TradeLaneDisrupted voice (dock target status <= 0).
    unsigned char m_LaneDisruptedNotified;
    // A computed lead/intercept point. EnterState()'s APPROACH and OUTER_POINT pass it to the
    // MoveIdea/FaceIdea setters.
    Vector m_InterceptPoint;
    // RefreshApproachState copies the third dock-hardpoint rotation here; EnterState's
    // OUTER_POINT passes it to FaceIdea::SetBasis.
    Matrix m_InterceptOrient;
    // The destination point: EnterState's GOTO copies it into CDirectiveGotoOp::Destination,
    // OUTER_POINT / MIDDLE_POINT feed it to the Move/Face setters, and UpdateApproachTail
    // copies it into m_DockPoint for a lane.
    Vector m_DestPoint;
    // Built by RecomputeApproach() via LookMatrixYup for a lane; otherwise the middle
    // dock-hardpoint rotation from RefreshApproachState.
    Matrix m_DestOrient;
    // The dock point; DOCK_STATE_DOCK_POINT builds its retreat point from it.
    Vector m_DockPoint;
    // Set to 16.0f by OnResult() on a lane PROCEED. Also the radius out-param of
    // GetDockHardpoints in RefreshApproachState.
    float m_DockPointRadius;
    // RefreshApproachState copies the first dock-hardpoint rotation here and reads its z
    // column.
    Matrix m_DockOrient;
    // The own ship's "hpmount" hardpoint relative to its centre, in its local frame
    // (SetContext); zeroed when there is no such hardpoint. EnterState hands it to the
    // MoveIdea's m_Offset.
    Vector m_HPMountOffset;
    // Set by OnResult() to its dockPortIndex argument; also reset to -1 by RecomputeApproach().
    int m_DockPortIndex;
    int m_TerminalType;       // Cleared by OnApplyDirective()/Disengage().
    // An offset from m_DestPoint. SetContext zeroes it; BuildFinalApproachSpline adds it to
    // m_DestPoint for the spline's P2.
    Vector m_DestPointOffset;

public:
    // m_DestPointOffset = offset. Only CBaseFollowerBehavior calls it, on its m_DockDelegate
    // with its GetRotatedOffset result.
    void SetDestPointOffset(Vector const& offset);

private:
    // The proximity watcher: a BaseWatcher followed by two distances, a cruise speed ratio and
    // two zone flag words; OnApplyDirective rewrites all of it. Its CruiseSpeedRatio is the
    // op's TetherCruiseRatio when > 0, else the own cruise speed over the tether object's
    // engine speed, raised to at least 1.0f.
    typedef ProximityWatcher DockProximityWatcher;
    DockProximityWatcher m_ProxWatcher;

    // The approach speed cap. EnterState() sets it on entry to 1000.0f ("no limit"), then to
    // 10.0f (OUTER_POINT at a lane ring or gate) or 18.0f. AdvancePreamble min-clamps it
    // against FormationFollowerEnvelope::Speed and ProximityWatcher::ComputeSpeedCap and feeds
    // it to the MoveIdea/SplineMoveIdea SetThrottleScale.
    float m_MaxApproachSpeed;
};

struct CDockBehavior::LayoutCheck
{
    static_assert(sizeof(CDockBehavior::DockProximityWatcher) == 0x1c, "DockProximityWatcher size (0x450..0x46c)");
};
