// The Goto behavior: flies the ship to a point or an object with the Move, Face and SplineMove
// ideas.
//
// The class is declared in GotoBehavior.h and is the base of FreeFlightBehavior.
// OnApplyDirective takes a DirectiveGotoOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GotoBehavior.

#include "GotoBehavior.h"
#include "Common/IObjInspectImpl.h"   // IObjInspect / IObjRW, ObjInspectOf, ObjRwFromWatchable
#include "Common/Csys.h"          // Transform, Matrix, Acquire3DMathEngine
#include "Common/SystemManager.h" // SystemManager: CachedPhysicalCenter/Radius, Flags1578, ExternalIface
#include "X86Math/X86Math.h"              // CI3DMathEngine::TransformMatrix, Vector, Matrix
#include "Common/PathfindManager.h"      // PathfindManager::IsCruiseUnobstructed (FUN_062de160)
#include "Port/BitCast.h"                // BitCopy -- the spline control points

#include <cmath>
#include <cstdint>
#include <cstring> // std::memcpy -- the m_GotoOp copy in OnApplyDirective (LAB_062fe670)
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// FUN_062fd620. Behavior's ctor FUN_062d2020 runs first. The sub-ideas are FUN_062d4e60 (MoveIdea), FUN_062d6750 (FaceIdea) and
// FUN_062d9bf0 (SplineMoveIdea); m_ProxWatcher is the ProximityWatcher FUN_062c29b0 builds.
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
    , m_Flag2eb(0)
    , m_BrakeReverse(0)
    , m_Field2f0(1.5f)
    , m_GotoKind(GOTO_KIND_NONE)
    , m_ActiveTargetPos{}    // not written by retail's ctor; value-initialised (OnApplyDirective/Update write it first)
    , m_Destination{}
    , m_DestinationWatcher()
    , m_Spline()
    , m_ArrivalRange(200.0f)
    , m_MaxSpeed(-1.0f)
    , m_MaxThrottle(1.0f)
    , m_FarEnoughToCruise(0)    // not written by retail's ctor; Update writes it before any read
    , m_CruiseRangePending(1)
    , m_FlyThrough(0)
    , m_Flag367(0)    // not written by retail's ctor; SetContext/OnApplyDirective set it before any read
    , m_Cruising(0)
    , m_Flag369(0)
    , m_GotoCruise(0)
    , m_GotoNoCruise(0)
    , m_WaitForFace(1)
    // Deviation: retail's FUN_062c29b0 zeroes only the watcher's first four dwords and leaves
    // m_CruiseSpeedRatio, m_ZoneFlags and m_PrevZoneFlags uninitialised (as DockBehavior's ctor
    // does at +0x460/+0x464/+0x468); AllZero zeroes them too because Update reads m_ZoneFlags
    // (062fe1c4) on a path reachable before FUN_062c2af0 writes it.
    , m_ProxWatcher(ProximityWatcher::AllZero())
    , m_GotoOp()
{
}

// FUN_062fd7a0 (scalar deleting FUN_062fd780). Retail unwatches six watchers in this order:
// +0x370, +0x310, +0x204 (m_SplineMove.Face), +0x18c (m_SplineMove.Move), +0xb8 (Face),
// +0x40 (Move). ~Behavior (FUN_062d2080) chains after.
CGotoBehavior::~CGotoBehavior()
{
    m_ProxWatcher.m_Watcher.Set(nullptr);
    m_DestinationWatcher.Set(nullptr);
    m_SplineMove.m_Face.m_Watcher.Set(nullptr);
    m_SplineMove.m_Move.m_Watcher.Set(nullptr);
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);
}

// ============================================================================
// GotoBehavior's vtable slots (.rdata:063a2284). Sub-objects, from the ctor's LEAs:
// +0x2c MoveIdea (0x78), +0xa4 FaceIdea (0xc0), +0x164 SplineMoveIdea (0x174, ends +0x2d8).
// FUN_062d5a10 and FUN_062d88b0 are /OPT:ICF folds of one-line setters shared with other
// BaseIdea siblings, so they do not by themselves identify the receiver's class.
// ============================================================================

// Slot 1, LAB_062fd890. The ideas are bound only when BindContext (FUN_062d2090) succeeds.
bool CGotoBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);
    if (!bound)
        return bound;

    m_Flag367 = 1;
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Move.SetField58(m_Flag367);                             // FUN_062d5a10 (raw byte)
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Slot 3, FUN_062fd920.
void CGotoBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_Flag369 = 0;
    // Retail does not clear m_Cruising before the call.
    int const cruiseResult =
        m_OwnerContext->IsCruiseActive(reinterpret_cast<bool&>(m_Cruising));
    // Mode 2 only when the flag came back set AND the call returned 0.
    m_Move.SetMode((m_Cruising != 0 && cruiseResult == 0) ? MOVE_MODE_CRUISE : MOVE_MODE_ENGINE);    // FUN_062d5980
    m_CruiseRangePending = 1;
    m_WaitForFace = 1;
    m_Move.SetAngle38(3.14159274f);                             // 0x40490fdb
    m_UserThrottle = m_MaxThrottle;
    m_SteerAxisSet = 0;
    m_BrakeReverse = 0;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0
    SystemManager* const sys = m_SysMgr;
    if (sys->m_SelfTarget.m_Iface->IsPlayer())
        SetCruise(true);
}

// Slot 4, FUN_062fd9c0.
void CGotoBehavior::OnDisengage()
{
    m_Face.Commit();
    SystemManager* const sys = m_SysMgr;
    if (sys->m_SelfTarget.m_Iface->IsPlayer() && m_GotoKind == GOTO_KIND_OBJECT)
        m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                                   // FUN_062d88b0
    m_Move.Commit();
    m_SysMgr->m_Thrust.SetStrafeDir(STRAFE_NONE); // FUN_062e9030(+0x18, 0)
    CBehavior::OnDisengage();
}

// Slot 5, LAB_062fda20 (argument unread).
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

// Slot 6, LAB_062fda60 (argument unread).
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

    // Only a zero get_type return with a ship-class bit reaches get_behavior_id.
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

    // DAT_063a227c = 25.0f; unordered gives EVAL_BLOCKED.
    Vector const velocity = target->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x
                         + (double)velocity.y * velocity.y
                         + (double)velocity.z * velocity.z;
    return (speedSq > 25.0) ? EVAL_SKIP : EVAL_BLOCKED;
}

// Slot 21, FUN_062c6d30.
void CGotoBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const dest = WatchedObject(m_DestinationWatcher);
    if (dest != nullptr && dest->GetID() == leftID)
        m_DestinationWatcher.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher.m_Watcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher.m_Watcher.Set(nullptr);
}

// Slot 24, LAB_062c6db0.
IObjRW const* CGotoBehavior::GetTarget()
{
    return WatchedObject(m_DestinationWatcher);
}

// ============================================================================
// GotoBehavior::Update -- vtable slot 7, LAB_062fdb80 (jump table PTR_LAB_062fe658).
// Both `switch` statements dispatch on m_GotoKind (0 watch an object, 1 a point, 2 a spline).
// Clearance holds the FUN_062e4ea0 / FUN_062e4bb0 result in cases 1 / 0, then the
// FUN_062c2c70 speed cap in the tail.
// ============================================================================

// Helpers local to this file.
namespace
{
    // The negated third column of a frame's rotation, each component stored to float.
    Vector NegatedColumn2(Matrix const& rotation)
    {
        return Vector{ -rotation.e[0][2], -rotation.e[1][2], -rotation.e[2][2] };
    }

    // Summed in double; never stored.
    double LengthSquaredXyz(Vector const& v)
    {
        return (static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y) +
               static_cast<double>(v.z) * v.z;
    }
} // namespace

int CGotoBehavior::Update()
{
    // A pending disengage request finishes the tick with 2.
    if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) != 0)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (m_OwnerContext == nullptr || (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    IObjInspect const* const owner = m_OwnerContext;
    SystemManager* const sys = m_SysMgr;
    AITarget* const elem = &sys->m_SelfTarget;

    // Nothing reads bOwnerCruise; retail issues the call anyway.
    bool ownerCruise = false;
    int result = BEHAVIOR_UPDATE_ABORTED;
    owner->IsCruiseActive(ownerCruise);

    elem->RefreshPos();

    // The lead point starts as our own cached position.
    m_ActiveTargetPos = elem->m_CachedPos;

    float throttle = m_MaxThrottle;
    float clearance = 0.0f;
    if (elem->m_Iface->IsPlayer())
    {
        if (m_UserCruise != 0 && m_GotoNoCruise == 0)
            throttle = 1.0f;
        else
            throttle = m_UserThrottle;
    }

    // Everything but kinds 0 and 1 goes straight to the tail.
    if (m_GotoKind == GOTO_KIND_POINT)
    {
        clearance = static_cast<float>(GetSignedRadialClearanceToPoint(elem, m_Destination));

        if (m_SteerAxisSet != 0)
        {
            Vector const dir = NegatedColumn2(elem->m_Iface->GetTransform().rotation);

            elem->RefreshPos();

            // Ahead = m_CachedPos + Dir * 1750.0f (DAT_063a22f0). x and y round the product
            // before the add; z adds the unrounded product.
            float const scaledX = dir.x * 1750.0f;
            float const scaledY = dir.y * 1750.0f;
            Vector const ahead{
                scaledX + elem->m_CachedPos.x,
                scaledY + elem->m_CachedPos.y,
                static_cast<float>(static_cast<double>(dir.z) * 1750.0f + elem->m_CachedPos.z) };

            // A non-zero steering triple makes the FaceIdea face that axis, otherwise it
            // faces the point ahead.
            Vector const& steer = m_SteerAxis;
            if (LengthSquaredXyz(steer) > 0.0)
                m_Face.SetAxis(steer);
            else
                m_Face.SetPosition(ahead);

            m_Move.SetField44(MOVE_STOP_FLY_THROUGH);
            m_Move.SetDirection(dir);

            // m_FlyThrough is stored between the load and the compare.
            m_FlyThrough = 1;
            if (clearance < m_ArrivalRange)
            {
                // Arrived.
                m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
                m_Cruising = 0;
                OnDisengage();
                m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_COMPLETED);
                m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
                return BEHAVIOR_UPDATE_FINISHED;
            }
        }
        else
        {
            m_Face.SetPosition(m_Destination);
            m_Move.SetPosition(m_Destination);
        }

        m_ActiveTargetPos = m_Destination;
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT)
    {
        if (WatchedObject(m_DestinationWatcher) == nullptr)
        {
            // The watched object is gone. Retail disengages and reports twice.
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
            OnDisengage();
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);

            if (elem->m_Iface->IsPlayer())
                ObjAffectOf(m_OwnerContext)->Slot6C(3, 0);

            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
            m_Cruising = 0;
            OnDisengage();
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);
            m_UpdateResult = result;
            return result;
        }

        // For the player, a watched object moving faster than 5 m/s ends the goto
        // (DAT_063a227c = 25.0f).
        if (elem->m_Iface->IsPlayer())
        {
            Vector const velocity = WatchedObject(m_DestinationWatcher)->GetVelocity();
            if (LengthSquaredXyz(velocity) > 25.0)
            {
                ObjAffectOf(m_OwnerContext)->Slot6C(2, 0);
                m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
                m_Cruising = 0;
                OnDisengage();
                m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);
                m_UpdateResult = result;
                return result;
            }
        }

        Vector watchedPos;
        GetIfacePositionOrZero(&watchedPos, WatchedObject(m_DestinationWatcher));
        m_ActiveTargetPos = watchedPos;
        clearance = static_cast<float>(GetInterceptClearanceOfIface(elem, WatchedObject(m_DestinationWatcher)));

        if (m_SteerAxisSet != 0)
        {
            // Here the FaceIdea faces the steering triple unconditionally.
            Vector const dir = NegatedColumn2(elem->m_Iface->GetTransform().rotation);
            m_Face.SetAxis(m_SteerAxis);
            m_Move.SetDirection(dir);

            if (clearance < m_ArrivalRange)
            {
                m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
                m_Cruising = 0;
                OnDisengage();
                m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_COMPLETED);
                m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
                return BEHAVIOR_UPDATE_FINISHED;
            }
        }
        else
        {
            m_Move.SetWatchObject(WatchedObject(m_DestinationWatcher));
            m_Face.SetWatchObject(WatchedObject(m_DestinationWatcher));
        }
    }

    // The proximity watcher at +0x370.
    ProximityWatcher* const proxWatcher = &m_ProxWatcher;
    proxWatcher->RecomputeZoneFlags(m_SysMgr, m_ActiveTargetPos);
    proxWatcher->NotifyZoneChange(m_SysMgr, m_BehaviorMgr, m_ActiveTargetPos);

    if (m_GotoKind == GOTO_KIND_SPLINE)
    {
        // The lead point is the spline's end point (+0x330).
        m_ActiveTargetPos = m_Spline.GetP2();
        m_SplineMove.SetBankBlendCap(throttle);

        if (WatchedObject(m_ProxWatcher.m_Watcher) != nullptr)
        {
            // Clearance is reused for the speed cap.
            clearance = static_cast<float>(
                proxWatcher->ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, m_MaxThrottle));
            if (Behavior_GetSpeed(owner, throttle, THRUST_EQUIP_ENGINE) > clearance)
                m_SplineMove.SetThrottleScale(clearance);
        }

        int const splineResult = m_SplineMove.Update(m_DeltaTime);
        if (splineResult == IDEA_RESULT_RUNNING)
        {
            result = BEHAVIOR_UPDATE_RUNNING;
            m_UpdateResult = result;
            return result;
        }
        if (splineResult != IDEA_RESULT_DONE)
        {
            result = BEHAVIOR_UPDATE_ABORTED;
        }
        else
        {
            // Done with the spline: keep going while the watcher still has an object outside
            // zone 2 and m_FlyThrough is clear.
            if (WatchedObject(m_ProxWatcher.m_Watcher) != nullptr && (m_ProxWatcher.m_ZoneFlags & PROX_ZONE_NEAR) == 0 && m_FlyThrough == 0)
            {
                result = BEHAVIOR_UPDATE_RUNNING;
                m_UpdateResult = result;
                return result;
            }
            result = BEHAVIOR_UPDATE_FINISHED;
        }
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT || m_GotoKind == GOTO_KIND_POINT)
    {
        m_Move.SetField44(m_FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);

        // Once per goto (m_CruiseRangePending); unordered gives 0.
        if (m_CruiseRangePending != 0)
        {
            m_FarEnoughToCruise = (clearance > 1750.0f) ? 1 : 0;
            m_CruiseRangePending = 0;
        }

        // For the player, m_FarEnoughToCruise only while m_UserCruise is set; a non-zero value is then
        // confirmed by the pathfinder when there is one (FUN_062de160). m_GotoCruise forces it on,
        // m_GotoNoCruise forces it off.
        unsigned char cruise;
        if (elem->m_Iface->IsPlayer())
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

        // FUN_062ebf50. Retail zeroes only the out-struct's first four dwords; the flag byte
        // is value-initialised here too (the callee writes it on every path returning true).
        FormationFollowerEnvelope envelope{};
        if (sys->m_FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
        {
            m_Move.SetAngle38(3.14159274f);
            if (envelope.throttle < throttle)
                throttle = envelope.throttle;
            m_Move.SetScale40(throttle);

            // A clear envelope flag cancels cruise.
            m_Face.SetThrottleScale(envelope.angularSpeed);
            if (envelope.cruiseAllowed == 0)
                cruise = 0;
        }
        else
        {
            m_Face.SetScale94(1.0f);                            // FUN_062d9490
        }

        unsigned char targetCruise = 0;
        if (WatchedObject(m_ProxWatcher.m_Watcher) != nullptr)
        {
            bool watchedCruise = false;
            WatchedObject(m_ProxWatcher.m_Watcher)->IsCruiseActive(watchedCruise);
            targetCruise = watchedCruise ? 1 : 0;
        }

        // Unless forced, a watched object that is not cruising and is not one of our formation
        // followers (FUN_062c2ab0, FUN_062ec520) cancels cruise.
        if (m_GotoCruise == 0 && WatchedObject(m_ProxWatcher.m_Watcher) != nullptr && targetCruise == 0)
        {
            if (!sys->m_FormationLeaders.IsIDAmongOwnerFormationFollowers(m_ProxWatcher.m_Watcher.GetWatchedID()))
                cruise = 0;
        }

        if (cruise != m_Cruising)
        {
            if (cruise != 0)
            {
                m_Move.SetMode(MOVE_MODE_CRUISE);
                m_Cruising = 1;
            }
            else
            {
                // SetRange3c is the DeviceTRC::bind_to_dc ICF fold.
                m_Move.SetRange3c(m_ArrivalRange);
                m_Move.SetMode(MOVE_MODE_ENGINE);
                m_Cruising = 0;
            }
        }

        // Speed cap from the proximity watcher (selector 4 in cruise, else 1). The query type
        // is cruise only while both we and the watched object cruise.
        if (WatchedObject(m_ProxWatcher.m_Watcher) != nullptr)
        {
            clearance = static_cast<float>(proxWatcher->ComputeSpeedCap(m_OwnerContext, m_SysMgr, m_Cruising != 0 ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE, m_MaxThrottle));
            ThrustEquipType const queryType =
                (m_Cruising != 0 && targetCruise != 0) ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
            if (Behavior_GetSpeed(owner, throttle, queryType) > clearance)
                throttle = Behavior_GetProjectedThrottle(owner, clearance, queryType);
        }

        int const faceResult = m_Face.Update(m_DeltaTime);

        // For the player, m_BrakeReverse sets throttle -1.0f (FUN_062e89a0) and a clear m_UserEngineOn
        // deactivates the engine (FUN_062e91d0), both dispatching index 0. Otherwise the
        // MoveIdea's own Update picks the index.
        unsigned int index = 0;
        bool runMove = true;
        if (elem->m_Iface->IsPlayer())
        {
            if (m_BrakeReverse != 0)
            {
                sys->m_Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
                runMove = false;
            }
            else if (m_UserEngineOn == 0)
            {
                sys->m_Thrust.SetEngineActive(false);
                runMove = false;
            }
        }
        if (runMove)
        {
            m_Move.SetScale40(throttle);
            index = (unsigned int)m_Move.Update(m_DeltaTime);
        }

        // Jump table PTR_LAB_062fe658; an index above IDEA_RESULT_NO_TARGET keeps ABORTED.
        if (index == IDEA_RESULT_RUNNING)
        {
            result = BEHAVIOR_UPDATE_RUNNING;
            m_UpdateResult = result;
            return result;
        }
        if (index == IDEA_RESULT_DONE)
        {
            // The face counts as done while m_WaitForFace is clear. The player keeps going when
            // neither cruise nor the face is pending.
            bool faceDone = (faceResult == IDEA_RESULT_DONE);
            if (m_WaitForFace == 0)
                faceDone = true;
            if (owner->IsPlayer() && cruise == 0 && !faceDone)
            {
                result = BEHAVIOR_UPDATE_RUNNING;
                m_UpdateResult = result;
                return result;
            }

            // Same keep-going test as the spline arm.
            if (WatchedObject(m_ProxWatcher.m_Watcher) != nullptr && (m_ProxWatcher.m_ZoneFlags & PROX_ZONE_NEAR) == 0 && m_FlyThrough == 0)
            {
                result = BEHAVIOR_UPDATE_RUNNING;
                m_UpdateResult = result;
                return result;
            }
            result = BEHAVIOR_UPDATE_FINISHED;
        }
        else if (index <= IDEA_RESULT_NO_TARGET)
        {
            result = BEHAVIOR_UPDATE_ABORTED;
        }
    }

    // LAB_062fe5ea: finish and report to the manager.
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_Cruising = 0;
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    if (result == BEHAVIOR_UPDATE_FINISHED)
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    else
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);
    m_UpdateResult = result;
    return result;
}

// Slot 10, LAB_062fe670: apply a pub::AI::DirectiveGotoOp.
bool CGotoBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    // The whole op (0x1c dwords, vptr included).
    std::memcpy(static_cast<void*>(&m_GotoOp), directiveOp, sizeof(m_GotoOp));
    pub::AI::CDirectiveGotoOp const& op = *static_cast<pub::AI::CDirectiveGotoOp const*>(directiveOp);
    SystemManagerTimerTable const* const objDB = &m_SysMgr->m_Timers;
    m_GotoKind = op.m_GotoKind;

    switch (op.m_GotoKind)
    {
    case GOTO_KIND_OBJECT:
    {
        // FUN_062e74a0: watch the object Op.TargetId names.
        IObjRW* const dest = static_cast<IObjRW*>(
            objDB->FindVerifiedObject(reinterpret_cast<unsigned const*>(&m_GotoOp.m_TargetID)));
        m_DestinationWatcher.Set(dest != nullptr ? static_cast<CWatchable const*>(dest) : nullptr);
        m_Move.SetRange3c(m_ArrivalRange);
        IObjRW* const watched = WatchedObject(m_DestinationWatcher);
        m_Move.SetWatchObject(watched);
        m_Face.SetWatchObject(watched);
        break;
    }
    case GOTO_KIND_POINT:
        m_Destination = op.m_Destination;
        m_Move.SetPosition(m_Destination);
        m_Face.SetPosition(m_Destination);
        break;
    case GOTO_KIND_SPLINE:
        // The op holds the control points as float bits, copied unchanged.
        BitCopy(m_Spline.GetMutableP0().x, op.m_SplineP0X);
        BitCopy(m_Spline.GetMutableP0().y, op.m_SplineP0Y);
        BitCopy(m_Spline.GetMutableP0().z, op.m_SplineP0Z);
        BitCopy(m_Spline.GetMutableP1().x, op.m_SplineP1X);
        BitCopy(m_Spline.GetMutableP1().y, op.m_SplineP1Y);
        BitCopy(m_Spline.GetMutableP1().z, op.m_SplineP1Z);
        BitCopy(m_Spline.GetMutableP2().x, op.m_SplineP2X);
        BitCopy(m_Spline.GetMutableP2().y, op.m_SplineP2Y);
        BitCopy(m_Spline.GetMutableP2().z, op.m_SplineP2Z);
        BitCopy(m_Spline.GetMutableP3().x, op.m_SplineP3X);
        BitCopy(m_Spline.GetMutableP3().y, op.m_SplineP3Y);
        BitCopy(m_Spline.GetMutableP3().z, op.m_SplineP3Z);
        m_Spline.CalculateArclength();
        m_SplineMove.SetSpline(&m_Spline);                              // FUN_062da380
        m_SplineMove.SetWideMode(op.m_GotoCruise);                        // FUN_062da410 (raw byte)
        m_ActiveTargetPos = m_Spline.GetP2();
        break;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    m_ArrivalRange = op.m_ArrivalRange;
    m_Move.SetRange3c(m_ArrivalRange);
    m_MaxSpeed = op.m_MaxSpeed;
    // DAT_0639f418 = 1.0e-5 (double); greater or unordered takes the projected throttle.
    if (!(static_cast<double>(op.m_MaxSpeed) <= 1.0e-5))
        m_MaxThrottle = Behavior_GetProjectedThrottle(m_OwnerContext, op.m_MaxSpeed,
                                                IObject::THRUST_EQUIP_ENGINE);
    else
        m_MaxThrottle = 1.0f;
    m_Flag367 = op.m_Field59;
    m_Move.SetField58(m_Flag367);                                 // raw byte
    m_FlyThrough = op.m_FlyThrough;
    m_Move.SetField44(op.m_FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);
    m_SplineMove.SetStopStyle(op.m_FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);               // FUN_062da400
    SetAvoidanceAllowed(op.m_DisableAvoidance == 0 ? 1 : 0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoCruise = op.m_GotoCruise;
    m_GotoNoCruise = op.m_GotoNoCruise;

    // Only a nonzero op+0x5c is looked up, and only then are op+0x60/+0x64/+0x68 passed;
    // otherwise all four arguments are zero.
    IObjRW* proxTarget = nullptr;
    float proxNear = 0.0f;
    float proxFar = 0.0f;
    float proxRatio = 0.0f;
    if (op.m_TetherObjectID != 0)
    {
        proxTarget = objDB->FindVerifiedObject(&m_GotoOp.m_TetherObjectID);
        proxNear = op.m_TetherNearRange;
        proxFar = op.m_TetherFarRange;
        proxRatio = *reinterpret_cast<float const*>(&op.m_TetherCruiseRatio);
    }
    m_ProxWatcher.Init(m_SysMgr, proxTarget,
                    proxNear, proxFar, proxRatio);                  // FUN_062c29f0

    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxisSet = 0;
    return true;
}

// FUN_062fe940: copies the 0x70-byte op back out (the inverse of OnApplyDirective's copy),
// vptr included, and returns StateFlags bit 0x2.
bool CGotoBehavior::CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const
{
    std::memcpy(static_cast<void*>(out), static_cast<void const*>(&m_GotoOp), sizeof(m_GotoOp));
    return ((m_StateFlags >> 1) & 1) != 0;
}

// Helpers local to this file.
namespace
{
    // Retail's clamp to [-1, 1] (062fea1a, again for +0x2dc): NaN becomes -1.0f.
    float GotoClampUnit(float value)
    {
        if (!(value > -1.0f))
            return -1.0f;
        if (!(value < 1.0f))
            return 1.0f;
        return value;
    }
} // namespace

// Slot 12, FUN_062fe970.
void CGotoBehavior::SetDirection(Vector const& dir)
{
    // Kind 1 always proceeds; kind 0 only on a strictly positive |Dir|^2.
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

// Slot 13, LAB_062feae0.
void CGotoBehavior::SetThrottle(float throttle)
{
    m_Flag2eb = 1;
    m_UserThrottle = throttle;
    m_UserEngineOn = 1;
}

// Slot 14, LAB_062feb00.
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
    m_SysMgr->m_Thrust.EngageCruise(false);
    m_UserCruise = 0;
    m_UserEngineOn = 1;
}

// Slot 18, LAB_062feb60.
void CGotoBehavior::BrakeReverse(bool on)
{
    m_BrakeReverse = on ? 1 : 0;
}

