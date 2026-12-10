// The Goto behavior: flies the ship to a point or an object with m_Move, m_Face and
// m_SplineMove.
//
// The class is declared in GotoBehavior.h and is the base of CFreeFlightBehavior.
// OnApplyDirective takes a CDirectiveGotoOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GotoBehavior.

#include "GotoBehavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Csys.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include "AI/AISteerInternal.h"

// The clearance above which a goto wants cruise (ChooseCruise).
constexpr float GOTO_CRUISE_MIN_CLEARANCE = 1750.0f;
// How far ahead of the own ship SteerTowardPoint faces when the steering triple is zero.
constexpr float GOTO_LOOK_AHEAD_DISTANCE = 1750.0f;

// Retail: 0x062fd620
CGotoBehavior::CGotoBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_SplineMove()
    , m_SteerAxis{0, 0, 0}
    , m_UserThrottle(0)
    , m_UserCruise(0)
    , m_UserEngineOn(1)
    , m_SteerAxisSet(0)
    , m_BrakeReverse(0)
    , m_GotoKind(GOTO_KIND_NONE)
    , m_ActiveTargetPos{}    // the original leaves it unset; OnApplyDirective/Update write it first
    , m_Destination{}
    , m_DestinationWatcher()
    , m_Spline()
    , m_ArrivalRange(200.0f)
    , m_MaxSpeed(-1.0f)
    , m_MaxThrottle(1.0f)
    , m_FarEnoughToCruise(0)    // the original leaves it unset; Update writes it before any read
    , m_CruiseRangePending(1)
    , m_FlyThrough(0)
    , m_Cruising(0)
    , m_GotoCruise(0)
    , m_GotoNoCruise(0)
    , m_WaitForFace(1)
    // The original zeroes only the watcher's target and its two ranges and leaves
    // CruiseSpeedRatio, ZoneFlags and PrevZoneFlags unset (as CDockBehavior's constructor
    // does); here AllZero zeroes them too, because Update can read ZoneFlags before
    // RecomputeZoneFlags writes it.
    , m_ProxWatcher(ProximityWatcher::AllZero())
    , m_GotoOp()
{
}

// Unwatches the six watchers in the original's order; ~CBehavior chains after.
// Retail: 0x062fd7a0
CGotoBehavior::~CGotoBehavior()
{
    m_ProxWatcher.TargetWatcher.Set(nullptr);
    m_DestinationWatcher.Set(nullptr);
    m_SplineMove.ClearWatchers();
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// The ideas are bound only when BindContext succeeds.
// Retail: 0x062fd890
bool CGotoBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);
    if (!bound)
        return bound;

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Retail: 0x062fd920
void CGotoBehavior::OnEngage()
{
    CBehavior::OnEngage();
    // Retail does not clear m_Cruising before the call.
    int const cruiseResult =
        m_OwnerContext->IsCruiseActive(reinterpret_cast<bool&>(m_Cruising));
    // Mode 2 only when the flag came back set AND the call returned 0.
    m_Move.SetMode((m_Cruising != 0 && cruiseResult == 0) ? MOVE_MODE_CRUISE : MOVE_MODE_ENGINE);
    m_CruiseRangePending = 1;
    m_WaitForFace = 1;
    m_Move.SetMaxThrustBearing(3.14159274f);
    m_UserThrottle = m_MaxThrottle;
    m_SteerAxisSet = 0;
    m_BrakeReverse = 0;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    SystemManager* const sys = m_SysMgr;
    if (sys->SelfTarget.Iface->IsPlayer())
        SetCruise(true);
}

// Retail: 0x062fd9c0
void CGotoBehavior::OnDisengage()
{
    m_Face.Commit();
    SystemManager* const sys = m_SysMgr;
    if (sys->SelfTarget.Iface->IsPlayer() && m_GotoKind == GOTO_KIND_OBJECT)
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    m_Move.Commit();
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
    CBehavior::OnDisengage();
}

// The argument is unread.
// Retail: 0x062fda20
int CGotoBehavior::OnEvaluateReadiness(float value)
{
    (void)value;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
        result = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    else if (m_Disabled != 0)
        result = BEHAVIOR_READINESS_DISABLED;
    m_Readiness = result;
    return result;
}

// The argument is unread.
// Retail: 0x062fda60
EvaluateResult CGotoBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjInspect const* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    owner->GetTarget(target);
    if (target == nullptr)
        return EVAL_BLOCKED;

    // One byte for both calls; retail zeroes it only before the first.
    bool inLane = false;
    owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;
    target->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;

    // Only a zero GetType return with a ship-class bit reaches GetBehaviorID.
    unsigned int type = 0;
    int const typeResult = target->GetType(type);
    if (typeResult == 0 && (type & OBJ_SHIP_MASK) != 0)
    {
        int const behaviorID = target->GetBehaviorID();
        if (behaviorID == BEHAVIOR_GUIDE || behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
            return EVAL_SKIP;
    }
    if ((type & OBJ_LOOT) != 0)
        return EVAL_BLOCKED;

    // A squared speed above 25.0f skips; unordered gives EVAL_BLOCKED.
    Vector const velocity = target->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x
                         + (double)velocity.y * velocity.y
                         + (double)velocity.z * velocity.z;
    return (speedSq > 25.0) ? EVAL_SKIP : EVAL_BLOCKED;
}

// Retail: 0x062c6d30
void CGotoBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const dest = WatchedObject(m_DestinationWatcher);
    if (dest != nullptr && dest->GetID() == leftID)
        m_DestinationWatcher.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher.TargetWatcher.Set(nullptr);
}

// Retail: 0x062c6db0
IObjRW const* CGotoBehavior::GetTarget()
{
    return WatchedObject(m_DestinationWatcher);
}

// ============================================================================
// CGotoBehavior::Update. RunTick and its steps below are parts of it. m_GotoKind selects the
// arm: GOTO_KIND_OBJECT flies to an object, GOTO_KIND_POINT to a point, GOTO_KIND_SPLINE along
// a spline.
// ============================================================================

// Helpers local to this file.
namespace
{
    // The negated third column of a frame's rotation, each component stored to float.
    Vector NegatedColumn2(Matrix const& rotation)
    {
        return Vector{ -rotation.e[0][2], -rotation.e[1][2], -rotation.e[2][2] };
    }
} // namespace

// Runs one tick of the goto and keeps its result in m_UpdateResult.
// Retail: 0x062fdb80
int CGotoBehavior::Update()
{
    int const result = RunTick();
    m_UpdateResult = result;
    return result;
}

// One tick of the goto. Steers toward the point or object (or along the spline), ends the goto
// on arrival or failure and returns the update result.
int CGotoBehavior::RunTick()
{
    // A pending disengage request finishes the tick with BEHAVIOR_UPDATE_FINISHED.
    if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) != 0)
        return BEHAVIOR_UPDATE_FINISHED;

    if (m_OwnerContext == nullptr || (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0)
        return BEHAVIOR_UPDATE_ABORTED;

    IObjInspect const* const owner = m_OwnerContext;
    AITarget* const self = &m_SysMgr->SelfTarget;

    // Nothing reads ownerCruise; retail issues the call anyway.
    bool ownerCruise = false;
    owner->IsCruiseActive(ownerCruise);

    self->RefreshPos();

    // The lead point starts as our own cached position.
    m_ActiveTargetPos = self->CachedPos;

    float const throttle = ChooseThrottle(self);
    float clearance = 0.0f;

    // Every kind but GOTO_KIND_POINT and GOTO_KIND_OBJECT goes straight to the proximity
    // watcher.
    if (m_GotoKind == GOTO_KIND_POINT)
    {
        clearance = static_cast<float>(GetSignedRadialClearanceToPoint(self, m_Destination));
        if (SteerTowardPoint(self, clearance))
            return EndGoto(BEHAVIOR_UPDATE_FINISHED);
        m_ActiveTargetPos = m_Destination;
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT)
    {
        if (WatchedObject(m_DestinationWatcher) == nullptr)
            return EndWithLostDestination(self);

        // For the player, a watched object moving faster than 5 m/s ends the goto.
        if (self->Iface->IsPlayer() && IsDestinationMoving())
        {
            ObjAffectOf(m_OwnerContext)->PlayShipVoice(2, 0);
            return EndGoto(BEHAVIOR_UPDATE_ABORTED);
        }

        Vector watchedPos;
        GetIfacePositionOrZero(&watchedPos, WatchedObject(m_DestinationWatcher));
        m_ActiveTargetPos = watchedPos;
        clearance = static_cast<float>(GetInterceptClearanceOfIface(self, WatchedObject(m_DestinationWatcher)));
        if (SteerTowardObject(self, clearance))
            return EndGoto(BEHAVIOR_UPDATE_FINISHED);
    }

    m_ProxWatcher.RecomputeZoneFlags(m_SysMgr, m_ActiveTargetPos);
    m_ProxWatcher.NotifyZoneChange(m_SysMgr, m_BehaviorMgr, m_ActiveTargetPos);

    int result = BEHAVIOR_UPDATE_ABORTED;
    if (m_GotoKind == GOTO_KIND_SPLINE)
        result = FlySpline(throttle);
    else if (m_GotoKind == GOTO_KIND_OBJECT || m_GotoKind == GOTO_KIND_POINT)
        result = FlyWithIdeas(self, throttle, clearance);

    if (result == BEHAVIOR_UPDATE_RUNNING)
        return result;
    return EndGoto(result);
}

// The throttle the goto starts from: m_MaxThrottle, for the player full throttle in user cruise
// (unless the goto forbids cruise), else the player's own throttle.
float CGotoBehavior::ChooseThrottle(AITarget* self) const
{
    float throttle = m_MaxThrottle;
    if (self->Iface->IsPlayer())
    {
        if (m_UserCruise != 0 && m_GotoNoCruise == 0)
            throttle = 1.0f;
        else
            throttle = m_UserThrottle;
    }
    return throttle;
}

// Ends the goto: requests the disengage, leaves cruise, disengages and reports the directive as
// completed for BEHAVIOR_UPDATE_FINISHED, otherwise as failed. Returns the result.
int CGotoBehavior::EndGoto(int result)
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_Cruising = 0;
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    if (result == BEHAVIOR_UPDATE_FINISHED)
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    else
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);
    return result;
}

// Point arm. In user steering the FaceIdea faces the steering triple, or the point
// GOTO_LOOK_AHEAD_DISTANCE ahead when the triple is zero, and the MoveIdea moves along the own heading; returns true when the
// clearance is then below the arrival range. Otherwise both ideas head for the destination.
bool CGotoBehavior::SteerTowardPoint(AITarget* self, float clearance)
{
    if (m_SteerAxisSet == 0)
    {
        m_Face.SetPosition(m_Destination);
        m_Move.SetPosition(m_Destination);
        return false;
    }

    Vector const dir = NegatedColumn2(self->Iface->GetTransform().rotation);

    self->RefreshPos();

    // Ahead = cachedPos + Dir * GOTO_LOOK_AHEAD_DISTANCE. x and y round the product before the
    // add; z adds the unrounded product.
    float const scaledX = dir.x * GOTO_LOOK_AHEAD_DISTANCE;
    float const scaledY = dir.y * GOTO_LOOK_AHEAD_DISTANCE;
    Vector const ahead{
        scaledX + self->CachedPos.x,
        scaledY + self->CachedPos.y,
        (float)((double)dir.z * GOTO_LOOK_AHEAD_DISTANCE + self->CachedPos.z) };

    // A non-zero steering triple makes the FaceIdea face that axis, otherwise it faces the
    // point ahead.
    Vector const& steer = m_SteerAxis;
    if (LengthSquaredX87(steer) > 0.0)
        m_Face.SetAxis(steer);
    else
        m_Face.SetPosition(ahead);

    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    m_Move.SetDirection(dir);

    m_FlyThrough = 1;
    return clearance < m_ArrivalRange;
}

// The watched destination object is gone: the goto fails. Retail disengages and reports twice,
// the first time without leaving cruise; the player hears voice line 3 in between.
int CGotoBehavior::EndWithLostDestination(AITarget* self)
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);

    if (self->Iface->IsPlayer())
        ObjAffectOf(m_OwnerContext)->PlayShipVoice(3, 0);

    return EndGoto(BEHAVIOR_UPDATE_ABORTED);
}

// Whether the watched destination object moves faster than 5 m/s (squared speed above 25).
bool CGotoBehavior::IsDestinationMoving() const
{
    Vector const velocity = WatchedObject(m_DestinationWatcher)->GetVelocity();
    return LengthSquaredX87(velocity) > 25.0;
}

// Object arm. In user steering the FaceIdea faces the steering triple and the MoveIdea moves
// along the own heading; returns true when the clearance is then below the arrival range.
// Otherwise both ideas watch the object.
bool CGotoBehavior::SteerTowardObject(AITarget* self, float clearance)
{
    if (m_SteerAxisSet == 0)
    {
        m_Move.SetWatchObject(WatchedObject(m_DestinationWatcher));
        m_Face.SetWatchObject(WatchedObject(m_DestinationWatcher));
        return false;
    }

    Vector const dir = NegatedColumn2(self->Iface->GetTransform().rotation);
    m_Face.SetAxis(m_SteerAxis);
    m_Move.SetDirection(dir);
    return clearance < m_ArrivalRange;
}

// Spline arm: the lead point is the spline's end point and the SplineMoveIdea flies the curve,
// slowed to the proximity watcher's speed cap while there is a tether object. Returns the
// update result.
int CGotoBehavior::FlySpline(float throttle)
{
    m_ActiveTargetPos = m_Spline.P2;
    m_SplineMove.SetBankBlendCap(throttle);

    if (WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr)
    {
        float const speedCap = static_cast<float>(
            m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, m_MaxThrottle));
        // RunTick has checked the owner, so the speed comes from GetSpeed without the null
        // guard of Behavior_GetSpeed; the result is compared unrounded.
        IObjInspect const* const owner = m_OwnerContext;
        if (owner->GetSpeed(throttle, THRUST_EQUIP_ENGINE) > speedCap)
            m_SplineMove.SetThrottleScale(speedCap);
    }

    int const splineResult = m_SplineMove.Update(m_DeltaTime);
    if (splineResult == IDEA_RESULT_RUNNING)
        return BEHAVIOR_UPDATE_RUNNING;
    if (splineResult != IDEA_RESULT_DONE)
        return BEHAVIOR_UPDATE_ABORTED;
    if (WaitsForTether())
        return BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_FINISHED;
}

// Point and object arms with the MoveIdea and FaceIdea: picks cruise, applies the formation
// envelope and the tether's speed cap, runs both ideas and returns the update result.
int CGotoBehavior::FlyWithIdeas(AITarget* self, float throttle, float clearance)
{
    m_Move.SetStopStyle(m_FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);

    unsigned char cruise = ChooseCruise(self, clearance);
    ApplyFormationEnvelope(throttle, cruise);

    // Unless forced, a tether object that is not cruising and is not one of our formation
    // followers cancels cruise.
    bool const tetherCruise = IsTetherCruising();
    if (m_GotoCruise == 0 && WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr && !tetherCruise)
    {
        if (!m_SysMgr->FormationLeaders.IsIDAmongOwnerFormationFollowers(m_ProxWatcher.TargetWatcher.GetWatchedID()))
            cruise = 0;
    }

    SwitchCruiseMode(cruise);
    throttle = CapThrottleForTether(throttle, tetherCruise);

    int const faceResult = m_Face.Update(m_DeltaTime);
    int const moveResult = RunMoveIdea(self, throttle);
    if (moveResult == IDEA_RESULT_RUNNING)
        return BEHAVIOR_UPDATE_RUNNING;
    if (moveResult != IDEA_RESULT_DONE)
        return BEHAVIOR_UPDATE_ABORTED;

    // The face counts as done while m_WaitForFace is clear. The player keeps going while
    // neither cruise is on nor the face is done.
    bool const faceDone = m_WaitForFace == 0 || faceResult == IDEA_RESULT_DONE;
    IObjInspect const* const owner = m_OwnerContext;
    if (owner->IsPlayer() && cruise == 0 && !faceDone)
        return BEHAVIOR_UPDATE_RUNNING;
    if (WaitsForTether())
        return BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_FINISHED;
}

// The cruise wish. Once per goto (m_CruiseRangePending) a clearance above
// GOTO_CRUISE_MIN_CLEARANCE marks the destination far enough to cruise; unordered gives 0. For the player that counts only while
// m_UserCruise is set; a non-zero wish is then confirmed by the pathfinder when there is one.
// m_GotoCruise forces it on, m_GotoNoCruise forces it off.
unsigned char CGotoBehavior::ChooseCruise(AITarget* self, float clearance)
{
    if (m_CruiseRangePending != 0)
    {
        m_FarEnoughToCruise = (clearance > GOTO_CRUISE_MIN_CLEARANCE) ? 1 : 0;
        m_CruiseRangePending = 0;
    }

    unsigned char cruise;
    if (self->Iface->IsPlayer())
    {
        cruise = m_UserCruise;
        if (m_UserCruise != 0)
            cruise = m_FarEnoughToCruise;
    }
    else
    {
        cruise = m_FarEnoughToCruise;
    }
    if (cruise != 0 && m_BehaviorMgr->GetPathfind() != nullptr)
        cruise = m_BehaviorMgr->GetPathfind()->IsCruiseUnobstructed() ? 1 : 0;
    if (m_GotoCruise != 0)
        cruise = 1;
    if (m_GotoNoCruise != 0)
        cruise = 0;
    return cruise;
}

// Inside a formation the follower envelope caps the throttle, scales the FaceIdea's turning and
// can cancel cruise; outside one the FaceIdea turns at full throttle.
void CGotoBehavior::ApplyFormationEnvelope(float& throttle, unsigned char& cruise)
{
    // The original zeroes only the envelope's first four fields; here the flag byte starts at
    // zero too (the callee writes it on every path returning true).
    FormationFollowerEnvelope envelope{};
    if (!m_SysMgr->FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
    {
        m_Face.SetTurnThrottle(1.0f);
        return;
    }

    m_Move.SetMaxThrustBearing(3.14159274f);
    if (envelope.Throttle < throttle)
        throttle = envelope.Throttle;
    m_Move.SetThrottle(throttle);

    // A clear envelope flag cancels cruise.
    m_Face.SetThrottleScale(envelope.AngularSpeed);
    if (envelope.CruiseAllowed == 0)
        cruise = 0;
}

// Whether there is a tether object and it cruises.
bool CGotoBehavior::IsTetherCruising() const
{
    if (WatchedObject(m_ProxWatcher.TargetWatcher) == nullptr)
        return false;
    bool watchedCruise = false;
    WatchedObject(m_ProxWatcher.TargetWatcher)->IsCruiseActive(watchedCruise);
    return watchedCruise;
}

// Switches the MoveIdea between cruise and engine mode when the wish differs from m_Cruising.
void CGotoBehavior::SwitchCruiseMode(unsigned char cruise)
{
    if (cruise == m_Cruising)
        return;

    if (cruise != 0)
    {
        m_Move.SetMode(MOVE_MODE_CRUISE);
        m_Cruising = 1;
    }
    else
    {
        m_Move.SetArrivalRange(m_ArrivalRange);
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Cruising = 0;
    }
}

// With a tether object, lowers the throttle to the proximity watcher's speed cap (the cruise cap
// while we cruise). The speed is judged in cruise only while both we and the tether cruise.
float CGotoBehavior::CapThrottleForTether(float throttle, bool tetherCruise)
{
    if (WatchedObject(m_ProxWatcher.TargetWatcher) == nullptr)
        return throttle;

    float const speedCap = static_cast<float>(m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, m_Cruising != 0 ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE, m_MaxThrottle));
    ThrustEquipType const queryType =
        (m_Cruising != 0 && tetherCruise) ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    // As in FlySpline, GetSpeed without the null guard; the result is compared unrounded.
    IObjInspect const* const owner = m_OwnerContext;
    if (owner->GetSpeed(throttle, queryType) > speedCap)
        return Behavior_GetProjectedThrottle(m_OwnerContext, speedCap, queryType);
    return throttle;
}

// Runs the MoveIdea at the throttle and returns its result. For the player, m_BrakeReverse
// sets throttle -1.0f and a clear m_UserEngineOn switches the engine off instead; both count
// as running.
int CGotoBehavior::RunMoveIdea(AITarget* self, float throttle)
{
    if (self->Iface->IsPlayer())
    {
        if (m_BrakeReverse != 0)
        {
            m_SysMgr->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
            return IDEA_RESULT_RUNNING;
        }
        if (m_UserEngineOn == 0)
        {
            m_SysMgr->Thrust.SetEngineActive(false);
            return IDEA_RESULT_RUNNING;
        }
    }
    m_Move.SetThrottle(throttle);
    return m_Move.Update(m_DeltaTime);
}

// After the ideas or the spline are done, the goto keeps running while there is a tether object
// that is not near yet and m_FlyThrough is clear.
bool CGotoBehavior::WaitsForTether() const
{
    return WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr && (m_ProxWatcher.ZoneFlags & PROX_ZONE_NEAR) == 0 && m_FlyThrough == 0;
}

// Apply a pub::AI::CDirectiveGotoOp.
// Retail: 0x062fe670
bool CGotoBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    pub::AI::CDirectiveGotoOp const& op = *static_cast<pub::AI::CDirectiveGotoOp const*>(directiveOp);
    m_GotoOp = op;
    SystemManagerTimerTable const* const objDB = &m_SysMgr->Timers;
    m_GotoKind = op.GotoKind;

    switch (op.GotoKind)
    {
    case GOTO_KIND_OBJECT:
    {
        // Watch the object op.TargetID names.
        IObjRW* const dest = static_cast<IObjRW*>(
            objDB->FindVerifiedObject(reinterpret_cast<unsigned const*>(&m_GotoOp.TargetID)));
        m_DestinationWatcher.Set(dest != nullptr ? static_cast<CWatchable const*>(dest) : nullptr);
        m_Move.SetArrivalRange(m_ArrivalRange);
        IObjRW* const watched = WatchedObject(m_DestinationWatcher);
        m_Move.SetWatchObject(watched);
        m_Face.SetWatchObject(watched);
        break;
    }
    case GOTO_KIND_POINT:
        m_Destination = op.Destination;
        m_Move.SetPosition(m_Destination);
        m_Face.SetPosition(m_Destination);
        break;
    case GOTO_KIND_SPLINE:
        // The op holds the control points as float bits, copied unchanged.
        BitCopy(m_Spline.P0.x, op.SplineP0X);
        BitCopy(m_Spline.P0.y, op.SplineP0Y);
        BitCopy(m_Spline.P0.z, op.SplineP0Z);
        BitCopy(m_Spline.P1.x, op.SplineP1X);
        BitCopy(m_Spline.P1.y, op.SplineP1Y);
        BitCopy(m_Spline.P1.z, op.SplineP1Z);
        BitCopy(m_Spline.P2.x, op.SplineP2X);
        BitCopy(m_Spline.P2.y, op.SplineP2Y);
        BitCopy(m_Spline.P2.z, op.SplineP2Z);
        BitCopy(m_Spline.P3.x, op.SplineP3X);
        BitCopy(m_Spline.P3.y, op.SplineP3Y);
        BitCopy(m_Spline.P3.z, op.SplineP3Z);
        m_Spline.CalculateArclength();
        m_SplineMove.SetSpline(&m_Spline);
        m_SplineMove.SetWideMode(op.GotoCruise);                        // the raw byte
        m_ActiveTargetPos = m_Spline.P2;
        break;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    m_ArrivalRange = op.ArrivalRange;
    m_Move.SetArrivalRange(m_ArrivalRange);
    m_MaxSpeed = op.MaxSpeed;
    // Above 1.0e-5 (double) or unordered takes the projected throttle.
    if (!(static_cast<double>(op.MaxSpeed) <= 1.0e-5))
        m_MaxThrottle = Behavior_GetProjectedThrottle(m_OwnerContext, op.MaxSpeed,
                                                IObject::THRUST_EQUIP_ENGINE);
    else
        m_MaxThrottle = 1.0f;
    m_FlyThrough = op.FlyThrough;
    m_Move.SetStopStyle(op.FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);
    m_SplineMove.SetStopStyle(op.FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);
    SetAvoidanceAllowed(op.DisableAvoidance == 0 ? 1 : 0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoCruise = op.GotoCruise;
    m_GotoNoCruise = op.GotoNoCruise;

    // Only a nonzero TetherObjectID is looked up, and only then are the tether ranges and
    // cruise ratio passed; otherwise all four arguments are zero.
    IObjRW* proxTarget = nullptr;
    float proxNear = 0.0f;
    float proxFar = 0.0f;
    float proxRatio = 0.0f;
    if (op.TetherObjectID != 0)
    {
        proxTarget = objDB->FindVerifiedObject(&m_GotoOp.TetherObjectID);
        proxNear = op.TetherNearRange;
        proxFar = op.TetherFarRange;
        proxRatio = *reinterpret_cast<float const*>(&op.TetherCruiseRatio);
    }
    m_ProxWatcher.Init(m_SysMgr, proxTarget,
                    proxNear, proxFar, proxRatio);

    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxisSet = 0;
    return true;
}

// Copies the goto op back out (the inverse of OnApplyDirective's copy) and
// returns whether BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set.
// Retail: 0x062fe940
bool CGotoBehavior::CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const
{
    *out = m_GotoOp;
    return ((m_StateFlags >> 1) & 1) != 0;
}

// Helpers local to this file.
namespace
{
    // The clamp to [-1, 1]: NaN becomes -1.0f.
    float GotoClampUnit(float value)
    {
        if (!(value > -1.0f))
            return -1.0f;
        if (!(value < 1.0f))
            return 1.0f;
        return value;
    }
} // namespace

// Retail: 0x062fe970
void CGotoBehavior::SetDirection(Vector const& dir)
{
    // GOTO_KIND_POINT always proceeds; GOTO_KIND_OBJECT only on a strictly positive |dir|^2.
    bool proceed = false;
    if (m_GotoKind == GOTO_KIND_POINT)
    {
        proceed = true;
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT)
    {
        double const lengthSq = (double)dir.x * dir.x
                              + (double)dir.y * dir.y
                              + (double)dir.z * dir.z;
        proceed = lengthSq > 0.0;
    }
    if (!proceed)
    {
        m_SteerAxisSet = 0;
        return;
    }

    m_SteerAxisSet = 1;
    m_SteerAxis.x = -dir.y;
    m_SteerAxis.z = 0.0f;
    m_SteerAxis.y = -dir.x;
    // Only a strictly positive factor scales; the reciprocal stays on the x87 stack and each
    // product is rounded once.
    double const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0)
    {
        double const invFactor = 1.0 / factor;
        m_SteerAxis.x = (float)(invFactor * m_SteerAxis.x);
        m_SteerAxis.y = (float)(invFactor * m_SteerAxis.y);
    }
    m_SteerAxis.x = GotoClampUnit(m_SteerAxis.x);
    m_SteerAxis.y = GotoClampUnit(m_SteerAxis.y);
    m_SteerAxis.z = -dir.z;
}

// Retail: 0x062feae0
void CGotoBehavior::SetThrottle(float throttle)
{
    m_UserThrottle = throttle;
    m_UserEngineOn = 1;
}

// Retail: 0x062feb00
void CGotoBehavior::SetCruise(bool on)
{
    if (on)
    {
        m_UserCruise = 1;
        m_UserThrottle = m_MaxThrottle;
        m_UserEngineOn = 1;
        return;
    }
    if (m_UserCruise != 0)
        m_UserThrottle = m_MaxThrottle;
    m_SysMgr->Thrust.EngageCruise(false);
    m_UserCruise = 0;
    m_UserEngineOn = 1;
}

// Retail: 0x062feb60
void CGotoBehavior::BrakeReverse(bool on)
{
    m_BrakeReverse = on ? 1 : 0;
}

