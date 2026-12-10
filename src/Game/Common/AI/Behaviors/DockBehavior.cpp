// The Dock behavior: the state machine that flies an NPC ship to a base, ship or trade lane and
// docks with it.
//
// The class is declared in DockBehavior.h. States run from the goto leg and the approach
// through the dock request and reply to the final move onto the dock hardpoints (EnterState,
// UpdateApproachTail); the request reply arrives through the IObjAffect::CRequestCB base.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DockBehavior.

#include "DockBehavior.h"
#include "Common/CmnMisc.h"   // SinglePlayer() -- UpdateApproachTail()'s DOCK_STATE_COOLDOWN calls it
#include "Common/SystemManager.h"
#include "GotoBehavior.h"
#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/Object.h"
#include "Server/Pub.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// Constructs the ideas, m_DockOp and m_Spline, and zeroes m_DockState, m_TargetWatcher,
// m_TargetType, m_LaneDisruptedNotified and m_ProxWatcher's watcher and distances. Nothing
// else is written: m_GotoDirective.NavPilotPtr is first stored by RecomputeApproach, the rest
// by SetContext / EnterState / RefreshApproachState.
// Retail: 0x062c2e60
CDockBehavior::CDockBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_SplineMove()
    , m_DockOp()
    , m_DockState(DOCK_STATE_IDLE)
    , m_TargetWatcher()
    , m_TargetType(0)
    , m_Spline()
    , m_LaneDisruptedNotified(0)
{
    m_ProxWatcher.FarDistance = 0.0f;
    m_ProxWatcher.NearDistance = 0.0f;
}

// Only the member teardown in reverse declaration order.
// Retail: 0x062c30d0
CDockBehavior::~CDockBehavior()
{
}

// The manager's float argument is not read.
// Retail: 0x062c35c0
int CDockBehavior::SetModeFromFlags()
{
    BehaviorReadiness mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY;
    if (m_Disabled != 0)
        mode = BEHAVIOR_READINESS_DISABLED;
    m_Readiness = mode;
    return mode;
}

// SetThrottle and SetCruise forward to the Goto pilot when present.
// Retail: 0x062c5650
void CDockBehavior::SetThrottle(float throttle)
{
    CBehavior* const pilot = m_GotoDirective.NavPilotPtr;
    if (pilot != nullptr)
        pilot->SetThrottle(throttle);
}

// Retail: 0x062c5670
void CDockBehavior::SetCruise(bool on)
{
    CBehavior* const pilot = m_GotoDirective.NavPilotPtr;
    if (pilot != nullptr)
        pilot->SetCruise(on);
}

// SetAfterburner and SlideStrafeBurst: when a Goto pilot is set, CBehavior's own bodies on
// this object, not the pilot.
// Retail: 0x062c5690
void CDockBehavior::SetAfterburner(bool on)
{
    if (m_GotoDirective.NavPilotPtr != nullptr)
        CBehavior::SetAfterburner(on);
}

// Retail: 0x062c56b0
void CDockBehavior::SlideStrafeBurst(StrafeDir dir)
{
    if (m_GotoDirective.NavPilotPtr != nullptr)
        CBehavior::SlideStrafeBurst(dir);
}

// Retail: 0x062c3000
bool CDockBehavior::IsClearanceState() const
{
    int mode = m_DockState;
    return mode != DOCK_STATE_OUTER_POINT && mode != DOCK_STATE_MIDDLE_POINT && mode != DOCK_STATE_SPLINE &&
           mode != DOCK_STATE_IN_TRADELANE;
}

// Retail: 0x062c2fe0
IObjRW* CDockBehavior::GetWatchedRawBlock() const
{
    return WatchedObject(m_TargetWatcher);
}

// Retail: 0x062c3b70
int CDockBehavior::Update()
{
    if (m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // No owner or no watched object aborts. The original also tests the object behind the
    // watcher for null, which cannot be null once the watched pointer is not.
    void const* watched = m_TargetWatcher.Target();
    if (m_OwnerContext == nullptr || watched == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    IObjRW* const owner = m_OwnerContext;

    // Player owner with m_TargetType bit 7: a dock target whose status is not strictly
    // positive (unordered included) plays the owner's SHIP_VOICE_TRADE_LANE_DISRUPTED once.
    if (owner->IsPlayer() && (signed char)(m_TargetType & 0xff) < 0)
    {
        IObjRW* const target = WatchedObject(m_TargetWatcher);
        float health = 1.0f;
        target->GetStatus(health);
        if (health > 0.0f)
        {
            m_LaneDisruptedNotified = 0;
        }
        else if (m_LaneDisruptedNotified == 0)
        {
            m_LaneDisruptedNotified = 1;
            static_cast<IObjAffect*>(owner)->PlayShipVoice(SHIP_VOICE_TRADE_LANE_DISRUPTED, 0);
        }
    }

    // Target speed squared, on the x87 stack, against 0.3f.
    {
        IObjRW* const target = WatchedObject(m_TargetWatcher);
        Vector const velocity = target->GetVelocity();
        double const speedSq = ((double)velocity.x * velocity.x +
                                (double)velocity.y * velocity.y) +
                               (double)velocity.z * velocity.z;
        if (speedSq > (double)0.3f)
        {
            // The target is moving: release both Ideas.
            m_Face.Commit();
            m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
            m_Move.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    // The target's position is re-read for each call.
    ProximityWatcher* const proxWatcher = &m_ProxWatcher;
    proxWatcher->RecomputeZoneFlags(m_SysMgr,
        WatchedObject(m_TargetWatcher)->GetPosition());
    proxWatcher->NotifyZoneChange(m_SysMgr, m_BehaviorMgr,
        WatchedObject(m_TargetWatcher)->GetPosition());

    return UpdateApproachTail();
}

// Copies the dock op out and returns whether BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set.
// Retail: 0x062c3590
bool CDockBehavior::CopyDockOp(pub::AI::CDirectiveDockOp* out) const
{
    *out = m_DockOp;
    return ((m_StateFlags >> 1) & 1) != 0;
}

// The IObjAffect::CRequestCB override: the answer to the dock or lane request.
// Retail: 0x062c53f0
bool CDockBehavior::OnResult(int requestEvent, int response, int dockPortIndex)
{
    if (requestEvent == REQUEST_EVENT_DOCK)
    {
        if (response == DOCK_HOST_RESPONSE_BUSY)
            return true;

        m_DockPortIndex = dockPortIndex;

        CWatchable const* watched = m_TargetWatcher.Target();
        bool const invalidBlock = (watched == nullptr);

        if (invalidBlock || dockPortIndex == -1)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestPending = 0;
            return false;
        }

        RefreshApproachState();

        if (m_TargetType & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE))
            EnterState(DOCK_STATE_OUTER_POINT);
        else
            EnterState(DOCK_STATE_APPROACH);
        return false;
    }

    if (requestEvent != REQUEST_EVENT_TRADELANE)
        return false;

    if (response == DOCK_HOST_RESPONSE_PROCEED)
    {
        if (dockPortIndex == -1)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestPending = 0;
            return false;
        }
        m_DockPointRadius = 16.0f;
        EnterState(DOCK_STATE_OUTER_POINT);
        return false;
    }
    if (response == DOCK_HOST_RESPONSE_ACCESS_DENIED)
    {
        EnterState(DOCK_STATE_FAILED);
        m_RequestPending = 0;
        return false;
    }
    return false;

}

// Retail: 0x062c31c0
bool CDockBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager)
{
    bool const ok = BindContext(owner, manager, systemManager);
    if (!ok)
        return false;

    m_InTradeLane = 0;
    m_LaneDisruptedNotified = 0;

    // Each idea's SetContext gets (m_OwnerContext, m_SysMgr, manager).
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Move.SetMode(MOVE_MODE_ENGINE);
    m_GotoDirective.Idea.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, manager);

    // Zeroes m_DestPointOffset only; m_TerminalType and m_RequestedDockPortIndex are not
    // touched here.
    m_DestPointOffset.x = 0.0f;
    m_DestPointOffset.y = 0.0f;
    m_DestPointOffset.z = 0.0f;
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);

    // GetHardpoint returns non-zero when there is no such hardpoint; then m_HPMountOffset is
    // zeroed.
    Vector hpPos;   // left uninitialised, as in the original
    if (m_OwnerContext->GetHardpoint("hpmount", &hpPos, nullptr) != 0)
    {
        m_HPMountOffset.x = 0.0f;
        m_HPMountOffset.y = 0.0f;
        m_HPMountOffset.z = 0.0f;
        return ok;
    }

    // Refresh the own ship's cached physical centre.
    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();

    // Hardpoint minus cached centre, stored in m_HPMountOffset and kept in a local.
    Vector delta;
    delta.x = hpPos.x - sys->SelfTarget.CachedPos.x;
    delta.y = hpPos.y - sys->SelfTarget.CachedPos.y;
    delta.z = hpPos.z - sys->SelfTarget.CachedPos.z;
    m_HPMountOffset = delta;

    // Into the own ship's local frame: the math engine's TransposeTransform with
    // m_HPMountOffset as source and the local as destination, then copied back.
    Transform const& ownerXform = sys->SelfTarget.Iface->GetTransform();
    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector source;
    source = m_HPMountOffset;
    math->TransposeTransform(delta, ownerXform.rotation, source);
    m_HPMountOffset = delta;
    return ok;
}

// Retail: 0x062c3720
void CDockBehavior::RecomputeApproach()
{
    // m_GotoDirective.NavPilotPtr is cleared without its release sequence.
    m_TradeLaneExited = 0;
    m_RequestPending = 0;
    m_LaneDisruptedNotified = 0;
    m_GotoDirective.NavPilotPtr = nullptr;

    CBehavior::OnEngage();

    CWatchable const* watched = m_TargetWatcher.Target();
    bool const invalidBlock = (watched == nullptr);
    if (invalidBlock)
    {
        EnterState(DOCK_STATE_FAILED);
        return;
    }

    m_DockPortIndex = -1;
    m_StraightApproach = 0;

    // The engine speed rounded to float, its coast distance, times 1.4f.
    {
        float const speed = Behavior_GetSpeed(m_OwnerContext, 1.0f,
                                                         IObject::THRUST_EQUIP_ENGINE);
        m_BrakingDistance = (float)(
            (double)Behavior_GetCoastDistance(m_OwnerContext, speed) * 1.4f);
    }

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    // Bit 7 of the low byte set.
    if ((signed char)m_TargetType < 0)
    {
        // GetLaneStart on the watched object (or null).
        IObjInspect const* const watchedObj = ObjRwFromWatchable(watched);
        int const laneResult = m_OwnerContext->GetLaneStart(
            watchedObj, m_LaneNextRing,
            m_DestPoint, m_ApproachDirection);
        // A ring with no existing neighbour or without its lane hardpoint gives no lane start
        // (GetLaneStart logs it); the dock fails.
        if (laneResult != 0)
        {
            EnterState(DOCK_STATE_FAILED);
            return;
        }
        m_DestOrient = LookMatrixYup(m_ApproachDirection);
        // PublishTargetID with the re-read watched object's id; on a null target this calls
        // through a null pointer, as in the original.
        CWatchable const* const watched2 = m_TargetWatcher.Target();
        IObjRW const* const obj2 = ObjRwFromWatchable(watched2);
        m_Move.PublishTargetID(obj2->GetID());
    }
    else if ((m_TargetType & OBJ_JUMP_GATE) != 0)
    {
        // Retail resets the -1 written above to 0 on this branch only.
        m_DockPortIndex = 0;

        RefreshApproachState();
    }

    // Squared distances are compared against 10000 squared. Strictly closer continues the
    // approach (DOCK_STATE_GOTO); farther or unordered aborts (DOCK_STATE_FAILED).
    float const APPROACH_RANGE_SQ = 10000.0f * 10000.0f;   // 1e8f exactly

    DockState nextState = DOCK_STATE_GOTO;
    IObjInspect const* const threatObject = m_OwnerContext;
    if (threatObject->IsPlayer())
    {
        // Owner position first, then the object's (no null test).
        CWatchable const* const watched3 = m_TargetWatcher.Target();
        IObjRW const* const obj3 = ObjRwFromWatchable(watched3);
        Vector const& threatPos = threatObject->GetPosition();
        Vector const& watchedPos = obj3->GetPosition();

        // Kept on the x87 stack, hence double.
        double const dx = (double)watchedPos.x - threatPos.x;
        double const dy = (double)watchedPos.y - threatPos.y;
        double const dz = (double)watchedPos.z - threatPos.z;
        double const distSq = dx * dx + dy * dy + dz * dz;
        if (!(distSq < APPROACH_RANGE_SQ))
        {
            ObjAffectOf(m_OwnerContext)->PlayShipVoice(SHIP_VOICE_DOCK_TOO_FAR, 0);
            nextState = DOCK_STATE_FAILED;
        }
    }
    EnterState(nextState);

    // m_Offset = 0, then SetMaxThrustBearing(pi).
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    m_Move.SetOffset(zero);
    m_Move.SetMaxThrustBearing(3.14159274f);
    m_MaxApproachSpeed = 1000.0f;
}

// Retail: 0x062c3910
void CDockBehavior::Disengage()
{
    // DOCK_STATE_IDLE takes a short, separate path.
    if (m_DockState == DOCK_STATE_IDLE)
    {
        if (m_ApproachCleared == 0)
            return;

        m_TerminalType = TERM_NONE;
        m_RequestedDockPortIndex = -1;
        m_ApproachCleared = 0;
        CancelOwnerRequest(REQUEST_EVENT_DOCK);
        return;
    }

    m_BehaviorMgr->LockManeuvers(false);

    if (m_GotoDirective.NavPilotPtr != nullptr)
    {
        m_GotoDirective.NavPilotPtr->OnDisengage();
        m_GotoDirective.NavPilotPtr->ReleaseDirectiveTarget();
        m_GotoDirective.NavPilotPtr = nullptr;
    }

    if ((signed char)m_TargetType < 0)
    {
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);

        // The original calls RequestExitTradelane on a possibly-null CShip (a fault); here it
        // is called only for a ship.
        if (m_InTradeLane != 0 && m_TradeLaneExited == 0)
        {
            CObject const* const obj = m_OwnerContext->Cobject();
            CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);
            if (ship != nullptr)
                ship->RequestExitTradelane();
        }

        if (m_RequestPending != 0)
            CancelOwnerRequest(REQUEST_EVENT_TRADELANE);
    }
    else
    {
        SystemManager* const sys = m_SysMgr;
        int const level = (sys->SelfTarget.Iface->IsPlayer() && m_DockState == DOCK_STATE_GOTO) ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT;
        m_Move.SetStopStyle(level);

        if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) == 0)
        {
            m_TerminalType = TERM_NONE;
            m_RequestedDockPortIndex = -1;
            m_ApproachCleared = 0;
            CancelOwnerRequest(REQUEST_EVENT_DOCK);
        }
    }

    // The shared tail.
    m_RequestPending = 0;
    m_InTradeLane = 0;
    m_GotoDirective.Idea.Commit();
    m_Face.Commit();
    m_Move.Commit();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_SysMgr->GunGroups.SetShieldActive(1);
    CBehavior::OnDisengage();
    m_DockState = DOCK_STATE_IDLE;
}

// The three RequestCancel calls in Disengage. The id is the watched object's GetID, or 0
// without a target; the re-read is not null-tested, as in the original.
void CDockBehavior::CancelOwnerRequest(int requestType)
{
    unsigned int id = 0;
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched != nullptr)
    {
        CWatchable const* const again = m_TargetWatcher.Target();
        IObjRW const* const obj = ObjRwFromWatchable(again);
        id = obj->GetID();
    }
    ObjAffectOf(m_OwnerContext)->RequestCancel(requestType, &id, 0);
}

// Run as Evaluate; the manager's context argument is not read.
// Retail: 0x062c35f0
EvaluateResult CDockBehavior::CheckClearanceProgress()
{
    if (m_InTradeLane != 0)
        return EVAL_BLOCKED;

    IObjRW* candidate = nullptr;
    m_OwnerContext->GetTarget(candidate);
    if (candidate == nullptr)
        return EVAL_SKIP;

    unsigned int type = 0;   // the original leaves this unset; GetType always writes it
    candidate->GetType(type);
    if ((type & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
    {
        if ((type & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0)
        {
            if ((type & (OBJ_DOCKING_RING | OBJ_STATION)) == 0)
                return EVAL_SKIP;
            if (!candidate->HasDockHardpoints())
                return EVAL_SKIP;
        }
    }
    else
    {
        if ((type & (OBJ_MOON | OBJ_PLANET)) == 0)
            return EVAL_SKIP;
        unsigned int base = 0;
        candidate->GetBase(base);
        if (base == 0)
            return EVAL_SKIP;
        if (m_SysMgr->Timers.FindObjectDockingAtBase(candidate) == nullptr)
            return EVAL_SKIP;
    }

    // Go on only when strictly > 0 (unordered fails).
    float health = 1.0f;
    candidate->GetStatus(health);
    if (!(health > 0.0f))
        return EVAL_SKIP;

    // Speed squared on the x87 stack, strictly below 0.3f.
    Vector const velocity = candidate->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x +
                           (double)velocity.y * velocity.y +
                           (double)velocity.z * velocity.z;
    return (speedSq < 0.3f) ? EVAL_BLOCKED : EVAL_SKIP;
}

// m_GotoDirective.NavPilotPtr is the manager's Goto behavior (EnterState loads it for
// DOCK_STATE_GOTO).
// Retail: 0x062c5540
void CDockBehavior::SubmitGotoDirective(Vector const& referencePoint)
{
    CBehavior* const pilot = m_GotoDirective.NavPilotPtr;
    if (pilot == nullptr)
        return;

    // Anything but exactly zero (unordered included) forwards the direction unchanged.
    double const magSq = (double)referencePoint.x * referencePoint.x +
                         (double)referencePoint.y * referencePoint.y +
                         (double)referencePoint.z * referencePoint.z;
    if (!(magSq == 0.0))
    {
        pilot->SetDirection(referencePoint);
        return;
    }

    // A zero direction: send the pilot a goto directive instead.
    pub::AI::CDirectiveGotoOp op;
    op.ArrivalRange = 1000.0f;
    op.FlyThrough = 1;
    IObjRW const* const proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (proxObj != nullptr)
        op.TetherObjectID = proxObj->GetID();
    else
        op.TetherObjectID = 0;
    op.TetherNearRange = m_ProxWatcher.NearDistance;
    op.TetherFarRange = m_ProxWatcher.FarDistance;

    if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
    {
        op.GotoKind = GOTO_KIND_POINT;
        op.Destination = m_DestPoint;
    }
    else
    {
        // The watched object is not null-tested.
        op.GotoKind = GOTO_KIND_OBJECT;
        CWatchable const* const watched = m_TargetWatcher.Target();
        IObjRW const* const obj = ObjRwFromWatchable(watched);
        op.TargetID = (int32_t)obj->GetID();
    }

    pilot->OnApplyDirective(&op);
}

// The argument is the manager's event, a type code and a payload.
// Retail: 0x062c54b0
void CDockBehavior::OnWatchedObjectDestroyed(BehaviorManagerEvent const* event)
{
    int const typeCode = event->EventType;
    void const* const payload = event->Data;

    if (typeCode == BehaviorManagerEvent::EVENT_TRADELANE)
    {
        // No null test on the payload or on the watched object.
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(payload);
        if (lane->EnteringLane != 0)
            return;
        if (m_OwnerContext->GetID() !=
            lane->ShipID)
            return;
        CWatchable const* const watched = m_TargetWatcher.Target();
        IObjRW const* const obj = ObjRwFromWatchable(watched);
        if (obj->GetID() != lane->EntranceID)
            return;
        m_TradeLaneExited = 1;
        EnterState(DOCK_STATE_DONE);
        return;
    }

    if (typeCode != BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM)
        return;

    // A null payload is ignored; no m_TradeLaneExited store on this path.
    if (payload == nullptr)
        return;
    BehaviorLeftSystemEvent const* const left = static_cast<BehaviorLeftSystemEvent const*>(payload);
    SystemManager* const sys = m_SysMgr;
    if (left->ShipID !=
        sys->SelfTarget.Iface->GetID())
        return;
    EnterState(DOCK_STATE_DONE);
}

// The dock state machine's state-entry function. Called from RecomputeApproach(),
// OnWatchedObjectDestroyed(), OnResult() and UpdateApproachTail().
// Radii set per state: 64.0f / 10.0f / 15.0f / 25.0f and m_DockPointRadius * 0.6; approach
// speed caps 10.0f and 18.0f, otherwise 1000.0f.
// Retail: 0x062c3d10
void CDockBehavior::EnterState(DockState newState)
{
    if (newState != DOCK_STATE_GOTO && m_DockState == DOCK_STATE_GOTO)
    {
        // No null test on the pilot, as in the original.
        m_GotoDirective.NavPilotPtr->OnDisengage();
        m_GotoDirective.NavPilotPtr->ReleaseDirectiveTarget();
        m_GotoDirective.NavPilotPtr = nullptr;
        m_SysMgr->Thrust.EngageCruise(false);
        m_GotoDirective.Idea.Commit();
    }

    m_MaxApproachSpeed = 1000.0f;   // unconditional
    m_DockState = newState;

    switch (newState)
    {
    case DOCK_STATE_GOTO:
    {
        // m_BehaviorDispatchTable[2] is the Goto behavior; no null test.
        m_GotoDirective.NavPilotPtr = m_BehaviorMgr->GetBehaviorDispatchTable()[2];

        pub::AI::CDirectiveGotoOp op;
        op.ArrivalRange = 1000.0f;
        op.FlyThrough = 1;

        IObjRW* proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
        if (proxObj != nullptr)
        {
            op.TetherObjectID = proxObj->GetID();
        }
        else
        {
            op.TetherObjectID = 0;
        }

        // QueryHandleRange(&m_ProxWatcher, 0) is the far threshold unscaled.
        op.TetherNearRange = m_ProxWatcher.NearDistance;
        op.TetherFarRange = QueryHandleRange(&m_ProxWatcher, 0);

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            op.GotoKind = GOTO_KIND_POINT;
            op.Destination = m_DestPoint;
        }
        else
        {
            op.GotoKind = GOTO_KIND_OBJECT;
            // The watched object is not null-tested, as in the original.
            op.TargetID = (int32_t)(
                WatchedObject(m_TargetWatcher)->GetID());
        }

        // All on m_GotoDirective.NavPilotPtr with no null test.
        CGotoBehavior* const pilot = static_cast<CGotoBehavior*>(
            m_GotoDirective.NavPilotPtr);
        pilot->OnApplyDirective(&op);
        pilot->OnEngage();
        pilot->SetWaitForFace(0);
        return;
    }
    case DOCK_STATE_APPROACH:
    {
        SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            // Each value rounded to float is a float below; everything kept on the x87 stack is
            // double.
            SystemManager* const sys = m_SysMgr;
            sys->SelfTarget.RefreshPos();

            Vector delta;
            delta.x = (float)((double)sys->SelfTarget.CachedPos.x - m_DestPoint.x);
            delta.y = (float)((double)sys->SelfTarget.CachedPos.y - m_DestPoint.y);
            delta.z = (float)((double)sys->SelfTarget.CachedPos.z - m_DestPoint.z);

            // The watched object is not null-tested; Behavior_GetIfaceMaxScalarAttribute gives its
            // size.
            IObjRW* const watched = WatchedObject(m_TargetWatcher);
            Matrix const& rot0 = watched->GetTransform().rotation;
            float const col0X = rot0.e[0][0];
            float const col0Y = rot0.e[1][0];
            float const col0Z = rot0.e[2][0];
            double const size = Behavior_GetIfaceMaxScalarAttribute(watched);

            // Offset = column0 * Size * 2 * (1/3). x stays on the x87 stack; y and
            // z are rounded after the multiply by Size, and z once more after the doubling.
            double const oneThird = 0.3333333432674408;
            Vector offset;
            offset.x = (float)(((double)col0X * size * 2.0) * oneThird);
            float const scaledY = (float)((double)col0Y * size);
            offset.y = (float)(((double)scaledY * 2.0) * oneThird);
            float const scaledZ = (float)((double)col0Z * size);
            float const doubledZ = (float)((double)scaledZ * 2.0);
            offset.z = (float)((double)doubledZ * oneThird);

            // Kept on greater or unordered, otherwise negated.
            double const facing = (double)offset.y * delta.y
                                + (double)offset.x * delta.x
                                + (double)offset.z * delta.z;
            if (facing <= 0.0)
            {
                offset.x = -offset.x;
                offset.y = -offset.y;
                offset.z = -offset.z;
            }

            // Spread = lerp(-128, 128, rand() / 32768); the rand() product is stored as a double,
            // the result as a float.
            float const spreadHalf = 128.0f;
            float const spreadLow = -spreadHalf;
            double const randUnit = (double)rand() * 3.0517578125e-05;
            float const spread = (float)(
                ((double)spreadHalf - spreadLow) * randUnit + spreadLow);

            // Column 1 of a second GetTransform() call, times Spread, plus Offset. x goes
            // through a float temporary first; z stays on the x87 stack.
            Matrix const& rot1 = watched->GetTransform().rotation;
            float const col1X = rot1.e[0][1];
            float const col1Y = rot1.e[1][1];
            float const col1Z = rot1.e[2][1];
            float const spreadX = (float)((double)col1X * spread);
            float const jitterX = (float)((double)spreadX + offset.x);
            float const jitterY = (float)((double)col1Y * spread + offset.y);
            double const jitterZ = (double)col1Z * spread + offset.z;

            // m_InterceptPoint = m_DestPoint + (64 - 200) * m_ApproachDirection + jitter. x stays
            // on the x87 stack; y and z are rounded after the multiply, z once more after adding
            // Dest.z.
            double const back = 64.0 - 200.0;
            double const backX = back * m_ApproachDirection.x;
            float const backY = (float)(back * m_ApproachDirection.y);
            float const backZ = (float)(back * m_ApproachDirection.z);
            double const baseX = backX + m_DestPoint.x;
            double const baseY = (double)backY + m_DestPoint.y;
            float const baseZ = (float)((double)backZ + m_DestPoint.z);
            m_InterceptPoint.x = (float)(baseX + jitterX);
            m_InterceptPoint.y = (float)(baseY + jitterY);
            m_InterceptPoint.z = (float)((double)baseZ + jitterZ);

            // m_StandOffRadius from the watched object's size: times 0.5f for OBJ_TRADELANE_RING,
            // times 1/3 for OBJ_JUMP_GATE only, otherwise unchanged.
            unsigned int const typeBits = m_TargetType;
            if ((typeBits & OBJ_TRADELANE_RING) != 0)
                m_StandOffRadius = (float)(
                    (double)Behavior_GetIfaceMaxScalarAttribute(watched) * 0.5);
            else if ((typeBits & OBJ_JUMP_GATE) != 0)
                m_StandOffRadius = (float)(
                    (double)Behavior_GetIfaceMaxScalarAttribute(watched) * oneThird);
        }

        // Reached from both branches.
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetArrivalRange(64.0f);
        m_Move.SetPosition(m_InterceptPoint);
        m_Face.SetPosition(m_InterceptPoint);
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        return;
    }
    case DOCK_STATE_AWAIT_REPLY:
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        m_Move.Commit();
        m_Face.Commit();
        return;
    case DOCK_STATE_OUTER_POINT:
        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetFacingTolerance(0.39269908f); // pi/8
            m_Face.SetPosition(m_DestPoint);
            m_Move.SetPosition(m_DestPoint);
            m_Move.SetArrivalRange(10.0f);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            m_MaxApproachSpeed = 10.0f;
            return;
        }
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
            break;

        m_Face.SetBasis(m_InterceptOrient);
        m_Move.SetPosition(m_InterceptPoint);
        m_Move.SetArrivalRange(10.0f);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = 18.0f;
        m_Move.SetOffset(m_HPMountOffset);
        return;
    case DOCK_STATE_MIDDLE_POINT:
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        m_Move.SetOffset(m_HPMountOffset);
        if (m_StraightApproach != 0)
        {
            m_Face.SetPosition(m_DockPoint);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_Move.SetPosition(m_DockPoint);
            m_Move.SetArrivalRange(25.0f);
            return;
        }
        m_Face.SetBasis(m_DestOrient);
        m_Move.SetPosition(m_DestPoint);
        m_Move.SetArrivalRange(15.0f);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = 18.0f;
        return;
    case DOCK_STATE_SPLINE:
        BuildFinalApproachSpline();
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_SplineMove.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        return;
    case DOCK_STATE_DOCK_POINT:
    {
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetPosition(m_DockPoint);
        m_Move.SetOffset(m_HPMountOffset);
        // Float radius times the double 0.6, rounded once.
        m_Move.SetArrivalRange((float)(
            (double)m_DockPointRadius * ENTER_STATE9_RADIUS_SCALE));

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetDirection(m_ApproachDirection);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            return;
        }
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
        {
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_Move.SetKillEngineOffBearing(0);
            m_Move.SetMaxThrustBearing(0.34906587f); // pi/9, 20 degrees
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            m_Face.SetPosition(m_DockPoint);
            return;
        }
        // No null test on m_BehaviorMgr.
        m_BehaviorMgr->LockManeuvers(true);
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        if (m_StraightApproach != 0)
        {
            m_Face.SetPosition(m_DockPoint);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            return;
        }
        m_Face.SetBasis(m_DockOrient);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = 18.0f;
        if ((m_TargetType & OBJ_DOCKING_RING) != 0)
            break;
        m_SysMgr->GunGroups.SetShieldActive(0);
        return;
    }
    case DOCK_STATE_COOLDOWN:
        m_CooldownTimer = 0.0f;
        return;
    case DOCK_STATE_DONE:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, pub::AI::DIRECTIVE_RESULT_COMPLETED);
        return;
    case DOCK_STATE_FAILED:
        // Same sequence, DIRECTIVE_RESULT_FAILED.
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, pub::AI::DIRECTIVE_RESULT_FAILED);
        return;
    default:
        // DOCK_STATE_REQUEST, DOCK_STATE_IN_TRADELANE, the unused value 5 and out-of-range
        // values only get the writes above.
        break;
    }
}

// Retail: 0x062c50e0
void CDockBehavior::RefreshApproachState()
{
    if (m_DockPortIndex < -1)   // signed
        return;
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched == nullptr)
        return;

    // GetDockHardpoints; the transforms are left uninitialised, as in the original.
    IObjInspect const* const obj = ObjRwFromWatchable(watched);
    Transform xformA;
    Transform xformB;
    Transform xformC;
    obj->GetDockHardpoints(m_DockPortIndex, &m_TerminalType,
                             &xformA, &xformB, &xformC, &m_DockPointRadius);
    m_DockPoint = xformA.translation;
    m_DockOrient = xformA.rotation;
    m_DestPoint = xformB.translation;
    m_DestOrient = xformB.rotation;
    m_InterceptPoint = xformC.translation;
    m_InterceptOrient = xformC.rotation;

    m_StraightApproach = 0;
    if ((m_TargetType & (OBJ_STATION | OBJ_CAPITAL)) == 0)
    {
        Vector d1;
        d1.x = m_DestPoint.x - m_InterceptPoint.x;
        d1.y = m_DestPoint.y - m_InterceptPoint.y;
        d1.z = m_DestPoint.z - m_InterceptPoint.z;
        Vector d2;
        d2.x = m_DockPoint.x - m_DestPoint.x;
        d2.y = m_DockPoint.y - m_DestPoint.y;
        d2.z = m_DockPoint.z - m_DestPoint.z;

        // D2 is normalized first. Strictly below pi/32.
        Vector n2;
        VecNormalize3(&d2, &n2);
        Vector n1;
        VecNormalize3(&d1, &n1);
        double const angle = std::acos(ClampedDot3(n1, n2));
        if (angle < 3.14159274f / 32.0f)
        {
            // Sum of the three z columns, each partial sum rounded to float.
            Vector sum1;
            sum1.x = m_DockOrient.e[0][2] + m_DestOrient.e[0][2];
            sum1.y = m_DockOrient.e[1][2] + m_DestOrient.e[1][2];
            sum1.z = m_DockOrient.e[2][2] + m_DestOrient.e[2][2];
            Vector sum2;
            sum2.x = sum1.x + m_InterceptOrient.e[0][2];
            sum2.y = sum1.y + m_InterceptOrient.e[1][2];
            sum2.z = sum1.z + m_InterceptOrient.e[2][2];
            // D2 un-normalized here; strictly above 0.9999f.
            Vector negSum;
            negSum.x = -sum2.x;
            negSum.y = -sum2.y;
            negSum.z = -sum2.z;
            if (ClampedDot3(d2, negSum) > 0.9999f)
                m_StraightApproach = 1;
        }
    }

    if ((m_TargetType & OBJ_JUMP_GATE) == 0)
        return;

    Vector d3;
    d3.x = m_DockPoint.x - m_DestPoint.x;
    d3.y = m_DockPoint.y - m_DestPoint.y;
    d3.z = m_DockPoint.z - m_DestPoint.z;
    Vector n3;
    VecNormalize3(&d3, &n3);
    m_ApproachDirection = n3;
}

// Update()'s tail: the per-state tick of the dock state machine. DOCK_STATE_COOLDOWN's
// threshold is 3.0f, or 10.0f for a player owner outside single player.
// Retail: 0x062c4900
int CDockBehavior::UpdateApproachTail()
{
    // The result starts as BEHAVIOR_UPDATE_RUNNING and is stored on every exit.
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    AdvancePreamble();

    if (m_DockState == DOCK_STATE_GOTO)
    {
        // Hand the tick delta to the Goto pilot, then its OnUpdate; anything but
        // BEHAVIOR_UPDATE_FINISHED returns. m_GotoDirective.NavPilotPtr is never null-tested.
        CBehavior* const pilot = m_GotoDirective.NavPilotPtr;
        pilot->SetDeltaTime(m_DeltaTime);
        if (pilot->OnUpdate() != BEHAVIOR_UPDATE_FINISHED)
            return m_UpdateResult;

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            EnterState(DOCK_STATE_APPROACH);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        EnterState(DOCK_STATE_REQUEST);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }

    bool aborted = false;
    if (m_DockState != DOCK_STATE_DONE)
    {
        // Aborts on not-greater or unordered. The watched object is not null-tested.
        float health = 1.0f;
        WatchedObject(m_TargetWatcher)->GetStatus(health);
        if (!(health > 0.0f))
            aborted = true;
    }

    {
        CWatchable const* proxWatched = m_ProxWatcher.TargetWatcher.Target();
        if (aborted ||
            (IsLiveWatchable(proxWatched) &&
             ((m_ProxWatcher.ZoneFlags & PROX_ZONE_NEAR) == 0)))
        {
            m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
            m_Move.Commit();
            m_Face.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
    }

    if (!CheckCanProceed())
    {
        Disengage();
        RecomputeApproach();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }

    switch (m_DockState)
    {
    case DOCK_STATE_APPROACH:
    {
        // In the original's order; m_OwnerContext is not null-tested.
        if ((m_LaneNextRing == nullptr) &&
            !m_OwnerContext->IsPlayer() &&
            ((char)m_TargetType < 0))
        {
            EnterState(DOCK_STATE_DONE);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        bool pastDock = false;
        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            // ((Dz*Fz + Dy*Fy) + Dx*Fx) on the x87 stack; >= 0 or unordered keeps approaching,
            // < 0 is past the dock point.
            SystemManager* const sys = m_SysMgr;
            sys->SelfTarget.RefreshPos();
            Vector delta;
            delta.x = sys->SelfTarget.CachedPos.x - m_DestPoint.x;
            delta.y = sys->SelfTarget.CachedPos.y - m_DestPoint.y;
            delta.z = sys->SelfTarget.CachedPos.z - m_DestPoint.z;
            double const along = (double)delta.z * m_ApproachDirection.z
                               + (double)delta.y * m_ApproachDirection.y
                               + (double)delta.x * m_ApproachDirection.x;
            // The original then compares against 200.0f and leaves on not-greater, which a
            // negative value always takes, so the code behind that test is unreachable.
            pastDock = along < 0.0;
        }

        if (!pastDock)
        {
            // The FaceIdea's result is discarded; the MoveIdea's decides.
            (void)m_Face.Update(m_DeltaTime);
            if (m_Move.Update(m_DeltaTime) != IDEA_RESULT_DONE)
                break;
        }

        EnterState(((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0) ? DOCK_STATE_OUTER_POINT : DOCK_STATE_REQUEST);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_REQUEST:
    {
        // The RequestEvent kind and target id are filled in only on the sign-bit branch.
        int slotMode = REQUEST_EVENT_DOCK;
        int targetQuery = 0;
        if ((char)m_TargetType < 0)
        {
            m_DockPoint = m_DestPoint;
            // m_LaneNextRing is not null-tested.
            targetQuery = (int)m_LaneNextRing->GetID();
            slotMode = REQUEST_EVENT_TRADELANE;
        }
        if (m_ApproachCleared != 0)
        {
            EnterState(DOCK_STATE_OUTER_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        EnterState(DOCK_STATE_AWAIT_REPLY);
        m_RequestPending = 1;

        // The docking object is not null-tested.
        int const engineQuery = (int)WatchedObject(m_TargetWatcher)->GetID();

        // RequestEvent with our own CRequestCB base last. Result unused; no null test on
        // m_OwnerContext.
        (void)ObjAffectOf(m_OwnerContext)->RequestEvent(
            slotMode, reinterpret_cast<unsigned const*>(&engineQuery),
            reinterpret_cast<unsigned const*>(&targetQuery), 0,
            this);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_OUTER_POINT:
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
        {
            EnterState(DOCK_STATE_DOCK_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        {
            int moveResult = m_Move.Update(m_DeltaTime);
            int faceResult = m_Face.Update(m_DeltaTime);
            if (((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0) && (faceResult == IDEA_RESULT_DONE))
            {
                EnterState(DOCK_STATE_SPLINE);
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return m_UpdateResult;
            }
            if (moveResult != IDEA_RESULT_DONE)
                break;
            EnterState((m_StraightApproach != 0) ? DOCK_STATE_DOCK_POINT : DOCK_STATE_MIDDLE_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
    case DOCK_STATE_MIDDLE_POINT:
        // Only the MoveIdea's result is tested; falls into IN_TRADELANE's tail either way.
        (void)m_Face.Update(m_DeltaTime);
        if (m_Move.Update(m_DeltaTime) == IDEA_RESULT_DONE)
            EnterState(DOCK_STATE_DOCK_POINT);
        [[fallthrough]];
    case DOCK_STATE_IN_TRADELANE:
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return m_UpdateResult;
    case DOCK_STATE_SPLINE:
    {
        if (m_SplineMove.Update(m_DeltaTime) == IDEA_RESULT_DONE)
        {
            m_SplineMove.Commit();
            EnterState(DOCK_STATE_DOCK_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        // GetFaceAngle against pi/16; unordered builds the spline.
        if (!(m_SplineMove.GetFaceAngle() < 0.19634955f))
        {
            BuildFinalApproachSpline();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        break;
    }
    case DOCK_STATE_DOCK_POINT:
    {
        // The result is set to BEHAVIOR_UPDATE_BUSY first; exits that do not set it again
        // return that.
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        (void)m_Face.Update(m_DeltaTime);
        int moveResult = m_Move.Update(m_DeltaTime);

        if ((char)m_TargetType < 0)
        {
            if (moveResult != IDEA_RESULT_DONE)
            {
                // m_DockPoint + m_ApproachDirection * -25. x and y stay on the x87 stack until
                // the add; z's product is rounded first.
                Vector retreatPoint;
                retreatPoint.x = (float)((double)m_ApproachDirection.x * -25.0 + m_DockPoint.x);
                retreatPoint.y = (float)((double)m_ApproachDirection.y * -25.0 + m_DockPoint.y);
                float const backZ = (float)((double)m_ApproachDirection.z * -25.0);
                retreatPoint.z = (float)((double)backZ + m_DockPoint.z);
                if (!IsPointOutsideHeadingCone(retreatPoint, m_OwnerContext, 0.0f))
                    break;
            }

            m_Move.Commit();
            m_Face.Commit();
            (void)ObjAffectOf(m_OwnerContext)->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);

            // A non-zero GoTradelane result enters DOCK_STATE_FAILED.
            IObjRW* engineObj = WatchedObject(m_TargetWatcher);
            if (ObjAffectOf(m_OwnerContext)->GoTradelane(engineObj, m_LaneNextRing, false, 0.0f) != 0)
            {
                EnterState(DOCK_STATE_FAILED);
                return m_UpdateResult;
            }
            m_BehaviorMgr->QueueNotification(
                m_OwnerContext, FORMATION_NOTIFY_UPDATE_FORMATION, 0.0f);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            EnterState(DOCK_STATE_IN_TRADELANE);
            m_InTradeLane = 1;
            m_RequestPending = 1;
            return m_UpdateResult;
        }

        if (moveResult != IDEA_RESULT_DONE)
            break;
        if (m_TerminalType != TERM_MOOR_SMALL && m_TerminalType != TERM_MOOR_MEDIUM && m_TerminalType != TERM_MOOR_LARGE)
        {
            EnterState(DOCK_STATE_COOLDOWN);
            return m_UpdateResult;
        }
        m_Move.Commit();
        m_Face.Commit();
        (void)ObjAffectOf(m_OwnerContext)->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);
        EnterState(DOCK_STATE_DONE);
        return m_UpdateResult;
    }
    case DOCK_STATE_COOLDOWN:
    {
        m_CooldownTimer += m_DeltaTime;
        float threshold = 3.0f;
        if (!SinglePlayer() && m_OwnerContext->IsPlayer())
        {
            // No null test on m_OwnerContext.
            threshold = 10.0f;
        }
        // Strictly less; unordered stays.
        if (!(threshold < m_CooldownTimer))
            break;

        Disengage();
        RecomputeApproach();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_DONE:
    case DOCK_STATE_FAILED:
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        break;
    default:
        break;
    }

    return m_UpdateResult;
}

// A switch on m_DockState:
//   APPROACH              -> the range test
//   REQUEST, OUTER_POINT  -> the facing test, then the range test
//   SPLINE                -> range test only when m_RequestPending or m_ApproachCleared
//   anything else         -> true
// The range test is IsWithinInterceptRangeOfIface on the own ship's target record and the
// watched object with float(1000.0f * 1.05).
// Retail: 0x062c4530
bool CDockBehavior::CheckCanProceed()
{
    SystemManager* const sys = m_SysMgr;
    switch (m_DockState)
    {
    case DOCK_STATE_REQUEST:
    case DOCK_STATE_OUTER_POINT:
    {
        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) == 0)
            break;
        sys->SelfTarget.RefreshPos();
        Vector delta;
        delta.x = sys->SelfTarget.CachedPos.x - m_DestPoint.x;
        delta.y = sys->SelfTarget.CachedPos.y - m_DestPoint.y;
        delta.z = sys->SelfTarget.CachedPos.z - m_DestPoint.z;
        // On the x87 stack; false on >= 0 or unordered.
        double const along = (double)delta.z * m_ApproachDirection.z
                           + (double)delta.y * m_ApproachDirection.y
                           + (double)delta.x * m_ApproachDirection.x;
        if (!(along < 0.0))
            return false;
        // The original then compares against 200.0f and goes to the range test on
        // not-greater, which a negative value always takes, so the code behind that test is
        // unreachable and not kept.
        break;
    }
    case DOCK_STATE_SPLINE:
        if (m_RequestPending == 0 && m_ApproachCleared == 0)
            return false;
        break;
    case DOCK_STATE_APPROACH:
        break;
    default:
        return true;
    }

    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    float const range = (float)(1000.0 * 1.05);           // float times double
    return IsWithinInterceptRangeOfIface(&sys->SelfTarget, watched, range);
}

// Run every tick: this tick's linear and angular speed caps for the three ideas.
//
//   LinearCap  = m_MaxApproachSpeed
//   AngularCap = 1000.0f
//   if (FormationLeaders.ComputeFormationFollowerEnvelope(&Envelope))
//   {
//       LinearCap  = min(LinearCap,  Envelope.Speed);
//       AngularCap = min(AngularCap, Envelope.AngularSpeed);
//   }
//   if (m_ProxWatcher watches an object)
//       LinearCap = min(LinearCap, ProximityWatcher::ComputeSpeedCap(...));
//   m_Move and m_SplineMove get LinearCap, m_Face AngularCap.
//
// The min-clamps keep the incumbent only when it is strictly less (unordered takes the new
// value). ProximityWatcher::ComputeSpeedCap is called twice with identical arguments, as in the
// original: the compare uses the unrounded first result, the store the rounded second, and
// only a strictly greater cap skips the store.
// Retail: 0x062c47f0
void CDockBehavior::AdvancePreamble()
{
    float linearCap = m_MaxApproachSpeed;
    float angularCap = 1000.0f;

    // The four floats are zeroed and the callee writes the trailing flag, so that flag is
    // left alone here.
    FormationFollowerEnvelope envelope;
    envelope.Speed = 0.0f;
    envelope.Throttle = 0.0f;
    envelope.AngularSpeed = 0.0f;
    envelope.AngularThrottle = 0.0f;

    // This caller reads only Speed and AngularSpeed; CGotoBehavior::Update reads the others.
    if (m_SysMgr->FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
    {
        if (!(linearCap < envelope.Speed))
            linearCap = envelope.Speed;
        if (!(angularCap < envelope.AngularSpeed))
            angularCap = envelope.AngularSpeed;
    }

    if (WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr)
    {
        if (!(m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f) >
              (double)linearCap))
        {
            linearCap = (float)m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f);
        }
    }

    m_Move.SetThrottleScale(linearCap);
    m_Face.SetThrottleScale(angularCap);
    m_SplineMove.SetThrottleScale(linearCap);
}

// Builds the final-approach Catmull-Rom segment m_Spline and gives it to m_SplineMove. Every
// component is one float operation; only the two lengths stay on the x87 stack through the
// square root and the scale, so double.
// Retail: 0x062c56d0
void CDockBehavior::BuildFinalApproachSpline()
{
    SystemManager* const sys = m_SysMgr;

    // Without a formation leader, the owner's formation offset rotated into
    // world space by the 3DMathEngine's TransformMatrix.
    Vector formationOffset;
    formationOffset.x = 0.0f;
    formationOffset.y = 0.0f;
    formationOffset.z = 0.0f;
    bool const hasLeader = sys->FormationLeaders.GetFormationLeader() != nullptr;
    if (!hasLeader)
    {
        m_OwnerContext->GetFormationOffset(formationOffset);
        Transform const& shipXform = sys->SelfTarget.Iface->GetTransform();
        Vector rotated;
        Acquire3DMathEngine()->TransformMatrix(rotated, shipXform.rotation, formationOffset);
        formationOffset = rotated;
    }

    sys->SelfTarget.RefreshPos();
    m_Spline.P1.x = sys->SelfTarget.CachedPos.x + formationOffset.x;
    m_Spline.P1.y = sys->SelfTarget.CachedPos.y + formationOffset.y;
    m_Spline.P1.z = sys->SelfTarget.CachedPos.z + formationOffset.z;

    Vector dockPoint;
    dockPoint.x = m_DestPoint.x + m_DestPointOffset.x;
    dockPoint.y = m_DestPoint.y + m_DestPointOffset.y;
    dockPoint.z = m_DestPoint.z + m_DestPointOffset.z;
    m_Spline.P2.x = dockPoint.x + formationOffset.x;
    m_Spline.P2.y = dockPoint.y + formationOffset.y;
    m_Spline.P2.z = dockPoint.z + formationOffset.z;

    // The original builds the same difference twice; (z*z + y*y) + x*x, square root, times
    // 0.5f and 2.5f.
    Vector span;
    span.x = m_Spline.P2.x - m_Spline.P1.x;
    span.y = m_Spline.P2.y - m_Spline.P1.y;
    span.z = m_Spline.P2.z - m_Spline.P1.z;
    double const spanLength = std::sqrt((double)span.z * span.z
                                        + (double)span.y * span.y
                                        + (double)span.x * span.x);
    float const leadIn = (float)(spanLength * 0.5);
    float const leadOut = (float)(spanLength * 2.5);

    // Rotation column 2; the original negates it and back, an exact identity.
    Transform const& xform = sys->SelfTarget.Iface->GetTransform();
    Vector forward;
    forward.x = xform.rotation.e[0][2];
    forward.y = xform.rotation.e[1][2];
    forward.z = xform.rotation.e[2][2];

    Vector ahead;
    ahead.x = forward.x * leadIn;
    ahead.y = forward.y * leadIn;
    ahead.z = forward.z * leadIn;
    Vector start;
    start.x = ahead.x + m_Spline.P1.x;
    start.y = ahead.y + m_Spline.P1.y;
    start.z = ahead.z + m_Spline.P1.z;
    m_Spline.P0.x = start.x + formationOffset.x;
    m_Spline.P0.y = start.y + formationOffset.y;
    m_Spline.P0.z = start.z + formationOffset.z;

    Vector behind;
    behind.x = leadOut * m_ApproachDirection.x;
    behind.y = leadOut * m_ApproachDirection.y;
    behind.z = leadOut * m_ApproachDirection.z;
    Vector end;
    end.x = behind.x + m_Spline.P2.x;
    end.y = behind.y + m_Spline.P2.y;
    end.z = behind.z + m_Spline.P2.z;
    m_Spline.P3.x = end.x + formationOffset.x;
    m_Spline.P3.y = end.y + formationOffset.y;
    m_Spline.P3.z = end.z + formationOffset.z;

    m_Spline.CalculateArclength();
    m_SplineMove.SetSpline(&m_Spline);
}

// A double, as in the original.
double const CDockBehavior::ENTER_STATE9_RADIUS_SCALE = 0.6;
// handleField is the proximity watcher: its FarDistance, times its CruiseSpeedRatio when the
// low byte of mode is set. The caller rounds the result to float.
// Retail: 0x062c2ad0
float CDockBehavior::QueryHandleRange(void* handleField, int mode)
{
    DockProximityWatcher const* const watcher = static_cast<DockProximityWatcher const*>(handleField);
    if ((unsigned char)mode != 0)
        return (float)((double)watcher->FarDistance * watcher->CruiseSpeedRatio);
    return watcher->FarDistance;
}

// The argument is a pub::AI::CDirectiveDockOp. Always returns true.
// Retail: 0x062c3370
bool CDockBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    SystemManagerTimerTable* const objDB = &m_SysMgr->Timers;
    m_DockOp = *static_cast<pub::AI::CDirectiveDockOp const*>(directiveOp);
    m_DockState = DOCK_STATE_IDLE;
    m_TargetType = 0;
    IObjRW* const dock = static_cast<IObjRW*>(
        objDB->FindVerifiedObject(&m_DockOp.DockObjectID));
    m_TargetWatcher.Set(dock != nullptr ? static_cast<CWatchable const*>(dock) : nullptr);
    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    if (watched == nullptr)
    {
        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        return true;
    }

    // An object docking at that base replaces it.
    IObjRW* const docking = objDB->FindObjectDockingAtBase(watched);
    if (docking != nullptr)
        m_TargetWatcher.Set(docking);

    m_TargetType = GetObjectTypeOrZero(
        WatchedObject(m_TargetWatcher));
    m_LaneNextRing = objDB->FindVerifiedObject(&m_DockOp.NextRingID);   // stored raw
    m_ApproachCleared = m_DockOp.HasDockPortIndex;
    m_DockPointRadius = -1.0f;
    if (m_DockOp.HasDockPortIndex != 0)
    {
        m_RequestedDockPortIndex = m_DockOp.DockPortIndex;
        m_DockPortIndex = m_DockOp.DockPortIndex;
        RefreshApproachState();
    }
    else
    {
        m_TerminalType = TERM_NONE;
        m_RequestedDockPortIndex = -1;
    }

    IObjRW* const prox = static_cast<IObjRW*>(
        objDB->FindVerifiedObject(reinterpret_cast<unsigned const*>(&m_DockOp.TetherObjectID)));
    m_ProxWatcher.NearDistance = m_DockOp.TetherNearRange;
    m_ProxWatcher.FarDistance = m_DockOp.TetherFarRange;
    m_ProxWatcher.TargetWatcher.Set(prox != nullptr ? static_cast<CWatchable const*>(prox) : nullptr);
    m_ProxWatcher.ZoneFlags = 0;
    m_ProxWatcher.PrevZoneFlags = 0;
    IObjRW* const proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (proxObj != nullptr)
    {
        // TetherCruiseRatio as a float against double 0.0; not greater (or unordered) derives
        // the ratio from speeds.
        float const ratio = m_DockOp.TetherCruiseRatio;
        if (ratio > 0.0)
        {
            m_ProxWatcher.CruiseSpeedRatio = ratio;
        }
        else
        {
            // Own cruise speed rounded to float, divided by the prox object's engine speed.
            SystemManager* const sys = m_SysMgr;
            IObjRW* const self = sys->OwnerObject();
            float const ownSpeed = Behavior_GetSpeed(
                self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
            double const proxSpeed = Behavior_GetSpeed(
                proxObj, 1.0f, IObject::THRUST_EQUIP_ENGINE);
            m_ProxWatcher.CruiseSpeedRatio = (float)(ownSpeed / proxSpeed);
        }
        // Kept on >= 1.0f or unordered.
        if (m_ProxWatcher.CruiseSpeedRatio < 1.0f)
            m_ProxWatcher.CruiseSpeedRatio = 1.0f;
    }
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Releases m_TargetWatcher, then the proximity watcher, when their object's id is the one
// leaving.
// Retail: 0x062c2f60
void CDockBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    if (watched != nullptr && watched->GetID() == leftID)
        m_TargetWatcher.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher.TargetWatcher.Set(nullptr);
}

// Called only from CBaseFollowerBehavior::OnUpdate on its m_DockDelegate,
// m_BehaviorDispatchTable[7].
// Retail: 0x062c50c0
void CDockBehavior::SetDestPointOffset(Vector const& offset)
{
    m_DestPointOffset = offset;
}
