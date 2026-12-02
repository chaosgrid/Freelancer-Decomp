// The Dock behavior: the state machine that flies an NPC ship to a base, ship or trade lane and
// docks with it.
//
// The class is declared in common_dockbehavior.h. States run from the goto leg and the approach
// through the dock request and reply to the final move onto the dock hardpoints (EnterState,
// UpdateApproachTail); the request reply arrives through the IObjAffect::RequestCB base.
//
// Retail: Common.dll, class DockBehavior.

#include "AI/Behaviors/common_dockbehavior.h"
#include "Common/CmnMisc.h"   // SinglePlayer() -- UpdateApproachTail()'s case 0xb calls it
#include "Common/SystemManager.h"  // SystemManagerGunGroupManager::SetShieldActive -- FUN_062e9a60
#include "AI/Behaviors/common_gotobehavior.h"   // ComputeFormationFollowerEnvelope / ProximityWatcher::ComputeSpeedCap
#include "Common/AISteer.h"        // FindObjectDockingAtBase (FUN_062e7400) -- CheckClearanceProgress
#include "Common/Csys.h"           // Transform, Acquire3DMathEngine -- SetContext's hpmount offset
#include "X86Math/X86Math.h"               // CI3DMathEngine::TransposeTransform, Vector, Matrix
#include "Common/Object.h"        // CObject, CShip::request_exit_tradelane -- Disengage
#include "Server/Pub.h"         // DOCK_HOST_RESPONSE
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>   // rand -- EnterState(2)'s spread
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// Retail pushes float parameters to the MoveIdea/FaceIdea setters as raw dword
// bit patterns (`PUSH 0x3eb2b8c3`), so the call sites below reinterpret rather
// than convert (BitCast) -- the same convention common_idea.cpp uses.

// DockBehavior; layout notes are in common_dockbehavior.h. Ghidra misreads register reuse in
// this neighbourhood, so the raw listing is the source.

// ----------------------------------------------------------------------------
// FUN_062c2e60, in retail's order:
//   FUN_062d2020(TypeId)               Behavior's field initialisation
//   FUN_062d4e60 on +0x30              MoveIdea        Move
//   FUN_062d6750 on +0xa8              FaceIdea        Face
//   FUN_062d9bf0 on +0x168             SplineMoveIdea  m_SplineMove
//   FUN_062da500 on +0x2dc             AfterburnerIdea m_GotoDirective.Idea
//   DirectiveDockOp ctor on +0x2f4     m_DockOp
//   +0x324 = +0x328 = 0                m_Watcher324
//   ICRSplineSegment ctor on +0x348    Spline
//   +0x450 = +0x454 = 0                m_ProxWatcher450.Watcher
//   +0x45c = +0x458 = 0                m_ProxWatcher450.m_FarDistance / m_NearDistance
//   +0x320 = 0, +0x32c = 0, byte +0x39b = 0
// Nothing else is written: m_GotoDirective.navPilotPtr (+0x2f0) is first stored by
// RecomputeApproach, the rest by SetContext / EnterState / RefreshApproachState.
CDockBehavior::CDockBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_SplineMove()
    , m_DockOp()
    , m_ModeState320(0)
    , m_Watcher324()
    , m_StateFlags32c(0)
    , m_Spline()
    , m_LaneDisruptedNotified(0)
{
    m_ProxWatcher450.m_FarDistance = 0.0f;
    m_ProxWatcher450.m_NearDistance = 0.0f;
}

// FUN_062c30d0 (FUN_062c3020 is the scalar-deleting wrapper). Retail is the member teardown
// in reverse declaration order (inlined ~BaseWatcher on +0x450, +0x324, m_SplineMove's
// +0x208/+0x190, +0xbc, +0x44), then FUN_062d2080; the compiler-generated sequence matches.
CDockBehavior::~CDockBehavior()
{
}

// Slot 5, LAB_062c35c0. RET 4: the manager's float argument is not read.
int CDockBehavior::SetModeFromFlags()
{
    int mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? 1 : 2;
    if (m_Disabled != 0)
        mode = 3;
    m_Readiness = mode;
    return mode;
}

// Slots 13/14 (LAB_062c5650 / LAB_062c5670): forward to the nav pilot when present.
void CDockBehavior::SetThrottle(float throttle)
{
    CBehavior* const pilot = m_GotoDirective.navPilotPtr;
    if (pilot != nullptr)
        pilot->SetThrottle(throttle);
}

void CDockBehavior::SetCruise(bool on)
{
    CBehavior* const pilot = m_GotoDirective.navPilotPtr;
    if (pilot != nullptr)
        pilot->SetCruise(on);
}

// Slots 16/17 (LAB_062c5690 / LAB_062c56b0): when a nav pilot is set, Behavior's own bodies
// (FUN_062d2110 / FUN_062d21b0) on this object, not the pilot.
void CDockBehavior::SetAfterburner(bool on)
{
    if (m_GotoDirective.navPilotPtr != nullptr)
        CBehavior::SetAfterburner(on);
}

void CDockBehavior::SlideStrafeBurst(StrafeDir dir)
{
    if (m_GotoDirective.navPilotPtr != nullptr)
        CBehavior::SlideStrafeBurst(dir);
}

// Slot 11, LAB_062c3000.
bool CDockBehavior::IsClearanceState() const
{
    int mode = m_ModeState320;
    return mode != 6 && mode != 7 && mode != DOCK_STATE_SPLINE && mode != 10;
}

// Slots 24/26, LAB_062c2fe0.
IObjRW* CDockBehavior::GetWatchedRawBlock() const
{
    return WatchedObject(m_Watcher324);
}

// Slot 7, LAB_062c3b70.
int CDockBehavior::Update()
{
    if (m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // No owner or no watched object -> result 3. Retail also tests the object (Watched - 8) for
    // null, which cannot be true once Watched is not.
    void const* watched = m_Watcher324.Target();
    if (m_OwnerContext == nullptr || watched == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    IObjRW* const owner = m_OwnerContext;

    // Player owner with m_StateFlags32c bit 7: a dock target whose status is not strictly
    // positive (unordered included) fires the owner's IObjAffect Slot6C(1, 0) once.
    if (owner->IsPlayer() && (signed char)(m_StateFlags32c & 0xff) < 0)
    {
        IObjRW* const target = WatchedObject(m_Watcher324);
        float health = 1.0f;
        target->GetStatus(health);
        if (health > 0.0f)
        {
            m_LaneDisruptedNotified = 0;
        }
        else if (m_LaneDisruptedNotified == 0)
        {
            m_LaneDisruptedNotified = 1;
            static_cast<IObjAffect*>(owner)->Slot6C(SHIP_VOICE_TRADE_LANE_DISRUPTED, 0);
        }
    }

    // Target speed squared, on the x87 stack, against 0.3f (DAT_0639f484).
    {
        IObjRW* const target = WatchedObject(m_Watcher324);
        Vector const velocity = target->GetVelocity();
        double const speedSq = ((double)velocity.x * velocity.x +
                                (double)velocity.y * velocity.y) +
                               (double)velocity.z * velocity.z;
        if (speedSq > (double)0.3f)
        {
            // The target is moving: release both Ideas.
            m_Face.Commit();
            m_Move.SetField44(MOVE_STOP_THROTTLE_CUT);     // FUN_062d88b0
            m_Move.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    // The target's position is re-read for each call.
    ProximityWatcher* const proxWatcher = &m_ProxWatcher450;
    proxWatcher->RecomputeZoneFlags(m_SysMgr,
        WatchedObject(m_Watcher324)->GetPosition());
    proxWatcher->NotifyZoneChange(m_SysMgr, m_BehaviorMgr,
        WatchedObject(m_Watcher324)->GetPosition());

    return UpdateApproachTail();   // FUN_062c4900
}

// FUN_062c3590. A raw 11-dword copy (REP MOVSD), vptr included; DirectiveDockOp's operator=
// is deleted.
bool CDockBehavior::CopyDockOp(pub::AI::CDirectiveDockOp* out) const
{
    std::memcpy(static_cast<void*>(out), static_cast<void const*>(&m_DockOp), 0xb * 4);
    return ((m_StateFlags >> 1) & 1) != 0;
}

// IObjAffect::RequestCB override on the secondary vtable, LAB_062c53f0. Retail's `this` is the
// secondary base (outer - 0x2c).
bool CDockBehavior::OnResult(int param1, int param2, int param3)
{
    if (param1 == REQUEST_EVENT_DOCK)
    {
        if (param2 == DOCK_HOST_RESPONSE_BUSY)
            return true;

        m_DockPortIndex = param3;   // outer+0x43c

        CWatchable const* watched = m_Watcher324.Target();
        bool const invalidBlock = (watched == nullptr);

        if (invalidBlock || param3 == -1)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestPending = 0;
            return false;
        }

        RefreshApproachState();   // FUN_062c50e0

        if (m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE))
            EnterState(6);
        else
            EnterState(DOCK_STATE_APPROACH);
        return false;
    }

    if (param1 != REQUEST_EVENT_TRADELANE)
        return false;

    if (param2 == 4)
    {
        if (param3 == -1)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestPending = 0;
            return false;
        }
        m_DockPointRadius = 16.0f;
        EnterState(6);
        return false;
    }
    if (param2 == 1)
    {
        EnterState(DOCK_STATE_FAILED);
        m_RequestPending = 0;
        return false;
    }
    return false;

}

// Slot 1, LAB_062c31c0.
bool CDockBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    bool const ok = BindContext(param1, param2, param3);          // FUN_062d2090
    if (!ok)
        return false;

    m_AbortFlag398 = 0;
    m_LaneDisruptedNotified = 0;

    // Each Idea's slot 0 gets (owner, m_SysMgr, Param2); retail passes the still-live
    // Param2, not a reload of m_BehaviorMgr (same value).
    m_Move.SetContext(m_OwnerContext, m_SysMgr, param2);
    m_Move.SetMode(MOVE_MODE_ENGINE);                                          // FUN_062d5980
    m_GotoDirective.idea.SetContext(m_OwnerContext, m_SysMgr, param2);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, param2);

    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, param2);

    // Zeroes +0x444..+0x44c only; m_TerminalType (+0x440) and m_RequestedDockPortIndex (+0x330)
    // are not touched here.
    m_DestPointOffset.x = 0.0f;
    m_DestPointOffset.y = 0.0f;
    m_DestPointOffset.z = 0.0f;
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);

    // get_hardpoint (IObjInspect +0xc0) returns non-zero when there is no such hardpoint;
    // then the +0x430 offset is zeroed.
    Vector hpPos;   // left uninitialised by retail
    if (m_OwnerContext->GetHardpoint("hpmount", &hpPos, nullptr) != 0)
    {
        m_HPMountOffset.x = 0.0f;
        m_HPMountOffset.y = 0.0f;
        m_HPMountOffset.z = 0.0f;
        return ok;
    }

    // Inlined physical-radius cache refresh (SystemManager+0x14fc block).
    SystemManager* const sys = m_SysMgr;
    if (sys->m_SelfTarget.m_PosValid == 0)
    {
        sys->m_SelfTarget.m_PosValid = 1;
        sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                              sys->m_SelfTarget.m_CachedPos);
    }

    // Hardpoint minus cached centre, stored to +0x430 and kept in a local.
    Vector delta;
    delta.x = hpPos.x - sys->m_SelfTarget.m_CachedPos.x;
    delta.y = hpPos.y - sys->m_SelfTarget.m_CachedPos.y;
    delta.z = hpPos.z - sys->m_SelfTarget.m_CachedPos.z;
    m_HPMountOffset = delta;

    // Into the own ship's local frame: CI3DMathEngine (DAT_063fc528, via FUN_06391cf0)
    // TransposeTransform with +0x430 as source and the local as destination, then copied back.
    Transform const& ownerXform = sys->m_SelfTarget.m_Iface->GetTransform();
    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector source;
    source = m_HPMountOffset;
    math->TransposeTransform(delta, ownerXform.rotation, source);
    m_HPMountOffset = delta;
    return ok;
}

// Slot 3, LAB_062c3720.
void CDockBehavior::RecomputeApproach()
{
    // navPilotPtr is zeroed raw, without its release sequence.
    m_TradeLaneExited = 0;
    m_RequestPending = 0;
    m_LaneDisruptedNotified = 0;
    m_GotoDirective.navPilotPtr = nullptr;

    CBehavior::OnEngage();   // FUN_062d20d0

    CWatchable const* watched = m_Watcher324.Target();
    bool const invalidBlock = (watched == nullptr);
    if (invalidBlock)
    {
        EnterState(DOCK_STATE_FAILED);
        return;
    }

    m_DockPortIndex = -1;
    m_CombatFlag344 = 0;

    // FUN_062e5af0 (engine speed) rounded to float, FUN_062e5ab0 (coast distance), times
    // 1.4f (DAT_0639f510).
    {
        float const speed = Behavior_GetSpeed(m_OwnerContext, 1.0f,
                                                         IObject::THRUST_EQUIP_ENGINE);
        m_BrakingDistance = (float)(
            (double)Behavior_GetCoastDistance(m_OwnerContext, speed) * 1.4f);
    }

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);   // FUN_062d21d0

    // Bit 7 of the low byte set.
    if ((signed char)m_StateFlags32c < 0)
    {
        // IObjInspect +0x138 on the watched object (target - 8, or null).
        IObjInspect const* const watchedObj = ObjRwFromWatchable(watched);
        m_OwnerContext->GetLaneStart(
            watchedObj, m_LaneNextRing,
            m_DestPoint3cc, m_Facing38c);
        m_OrientMatrix3d8 = LookMatrixYup(m_Facing38c);
        // FUN_062d4e50 with the re-read watched object's id; on a null target retail calls
        // through a null pointer, reproduced literally.
        CWatchable const* const watched2 = m_Watcher324.Target();
        IObjRW const* const obj2 = ObjRwFromWatchable(watched2);
        m_Move.PublishTargetID(obj2->GetID());
    }
    else if ((m_StateFlags32c & OBJ_JUMP_GATE) != 0)
    {
        // Retail resets the -1 written above to 0 on this branch only.
        m_DockPortIndex = 0;

        RefreshApproachState();                                      // FUN_062c50e0
    }

    // DAT_063fc518 is built at startup by the CRT initializer LAB_062c2e40 as
    // DAT_0639f48c (10000.0f) squared; retail compares squared distances. Strictly closer
    // continues the approach (state 1); farther or unordered aborts (0xd).
    float const APPROACH_RANGE_SQ = 10000.0f * 10000.0f;   // DAT_063fc518 == 1e8f exactly

    int nextState = DOCK_STATE_GOTO;
    IObjInspect const* const threatObject = m_OwnerContext;
    if (threatObject->IsPlayer())
    {
        // Owner position first, then the object's (target - 8, or null, no test).
        CWatchable const* const watched3 = m_Watcher324.Target();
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
            ObjAffectOf(m_OwnerContext)->Slot6C(SHIP_VOICE_DOCK_TOO_FAR, 0);
            nextState = DOCK_STATE_FAILED;
        }
    }
    EnterState(nextState);

    // FUN_062d5a80 (m_Offset4c = 0), then SetAngle38(pi).
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    m_Move.m_Offset4c = zero;
    m_Move.SetAngle38(3.14159274f);
    m_MaxApproachSpeed46c = 1000.0f;   // DAT_0639f47c
}

// Slot 4, LAB_062c3910.
void CDockBehavior::Disengage()
{
    // With m_ModeState320 == 0 retail takes a short, separate tail (LAB_062c3afc).
    if (m_ModeState320 == DOCK_STATE_IDLE)
    {
        if (m_ApproachClearedFlag334 == 0)
            return;

        m_TerminalType = TERM_NONE;
        m_RequestedDockPortIndex = -1;
        m_ApproachClearedFlag334 = 0;
        CancelOwnerRequest(REQUEST_EVENT_DOCK);
        return;
    }

    m_BehaviorMgr->LockManeuvers(false);

    if (m_GotoDirective.navPilotPtr != nullptr)
    {
        m_GotoDirective.navPilotPtr->OnDisengage();
        m_GotoDirective.navPilotPtr->ReleaseDirectiveTarget();  // FUN_062d21c0
        m_GotoDirective.navPilotPtr = nullptr;
    }

    if ((signed char)m_StateFlags32c < 0)
    {
        m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                                    // FUN_062d88b0

        // Retail calls request_exit_tradelane on a possibly-null CShip (a fault, 062c399d);
        // the port calls it only for a ship.
        if (m_AbortFlag398 != 0 && m_TradeLaneExited == 0)
        {
            CObject const* const obj = m_OwnerContext->Cobject(); // +0x150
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
        int const level = (sys->m_SelfTarget.m_Iface->IsPlayer() && m_ModeState320 == DOCK_STATE_GOTO) ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT;
        m_Move.SetField44(level);                                // FUN_062d88b0

        if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) == 0)
        {
            m_TerminalType = TERM_NONE;
            m_RequestedDockPortIndex = -1;
            m_ApproachClearedFlag334 = 0;
            CancelOwnerRequest(REQUEST_EVENT_DOCK);
        }
    }

    // LAB_062c3a9e, the shared tail.
    m_RequestPending = 0;
    m_AbortFlag398 = 0;
    m_GotoDirective.idea.Commit();
    m_Face.Commit();
    m_Move.Commit();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                             // FUN_062d21d0
    m_SysMgr->m_GunGroups.SetShieldActive(1);         // FUN_062e9a60
    CBehavior::OnDisengage();                                               // FUN_062d20f0
    m_ModeState320 = DOCK_STATE_IDLE;
}

// The three IObjAffect RequestCancel (+0x60) sites in Disengage. Id is the watched object's
// get_id, or 0 without a target; the re-read is not null-tested, as retail.
void CDockBehavior::CancelOwnerRequest(int requestType)
{
    unsigned int id = 0;
    CWatchable const* const watched = m_Watcher324.Target();
    if (watched != nullptr)
    {
        CWatchable const* const again = m_Watcher324.Target();
        IObjRW const* const obj = ObjRwFromWatchable(again);
        id = obj->GetID();
    }
    ObjAffectOf(m_OwnerContext)->RequestCancel(requestType, &id, 0);
}

// Slot 6 (evaluate), LAB_062c35f0. RET 4: the manager's context dword is not read.
int CDockBehavior::CheckClearanceProgress()
{
    if (m_AbortFlag398 != 0)
        return 1;

    IObjRW* candidate = nullptr;
    m_OwnerContext->GetTarget(candidate);
    if (candidate == nullptr)
        return 2;

    unsigned int type = 0;   // retail leaves this unset; get_type always writes it
    candidate->GetType(type);
    if ((type & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
    {
        if ((type & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0)
        {
            if ((type & (OBJ_DOCKING_RING | OBJ_STATION)) == 0)
                return 2;
            if (!candidate->HasDockHardpoints())
                return 2;
        }
    }
    else
    {
        if ((type & (OBJ_MOON | OBJ_PLANET)) == 0)
            return 2;
        unsigned int base = 0;
        candidate->GetBase(base);
        if (base == 0)
            return 2;
        if (m_SysMgr->m_Timers.FindObjectDockingAtBase(candidate) == nullptr)   // FUN_062e7400
            return 2;
    }

    // Go on only when strictly > 0 (unordered fails).
    float health = 1.0f;
    candidate->GetStatus(health);
    if (!(health > 0.0f))
        return 2;

    // Speed squared on the x87 stack, strictly below 0.3f (DAT_0639f484).
    Vector const velocity = candidate->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x +
                           (double)velocity.y * velocity.y +
                           (double)velocity.z * velocity.z;
    return (speedSq < 0.3f) ? 1 : 2;
}

// Slot 12, LAB_062c5540. navPilotPtr (+0x2f0) is the manager's Goto behavior (EnterState
// case 1 loads it), so its +0x30 / +0x28 calls are SetDirection / OnApplyDirective.
void CDockBehavior::SubmitGotoDirective(Vector const& referencePoint)
{
    CBehavior* const pilot = m_GotoDirective.navPilotPtr;
    if (pilot == nullptr)
        return;

    // TEST AH,0x44 / JP equality idiom: anything but exactly zero (unordered included)
    // forwards the direction unchanged.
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
    op.m_ArrivalRange = 1000.0f;                       // .data:DAT_063ebdb4
    op.m_FlyThrough = 1;
    IObjRW const* const proxObj = WatchedObject(m_ProxWatcher450.m_Watcher);
    if (proxObj != nullptr)
        op.m_TetherObjectID = proxObj->GetID();
    else
        op.m_TetherObjectID = 0;
    op.m_TetherNearRange = m_ProxWatcher450.m_NearDistance;
    op.m_TetherFarRange = m_ProxWatcher450.m_FarDistance;

    if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
    {
        op.m_GotoKind = GOTO_KIND_POINT;
        op.m_Destination = m_DestPoint3cc;
    }
    else
    {
        // The watched object (target - 8) is not null-tested.
        op.m_GotoKind = GOTO_KIND_OBJECT;
        CWatchable const* const watched = m_Watcher324.Target();
        IObjRW const* const obj = ObjRwFromWatchable(watched);
        op.m_TargetID = (int32_t)obj->GetID();
    }

    pilot->OnApplyDirective(&op);
}

// Slot 22, LAB_062c54b0. The argument is a two-dword message {TypeCode, Payload}.
void CDockBehavior::OnWatchedObjectDestroyed(void* message)
{
    BehaviorManagerEvent const* const event = static_cast<BehaviorManagerEvent const*>(message);
    int const typeCode = event->type;
    void const* const payload = event->data;

    if (typeCode == BehaviorManagerEvent::EVENT_TRADELANE)
    {
        // No null test on the payload or on the watched object.
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(payload);
        if (lane->enteringLane != 0)
            return;
        if (m_OwnerContext->GetID() !=
            lane->shipID)
            return;
        CWatchable const* const watched = m_Watcher324.Target();
        IObjRW const* const obj = ObjRwFromWatchable(watched);
        if (obj->GetID() != lane->entranceID)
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
    if (left->shipID !=
        sys->m_SelfTarget.m_Iface->GetID())
        return;
    EnterState(DOCK_STATE_DONE);
}

// FUN_062c3d10, the dock state machine's state-entry function. Non-virtual; called with an
// unadjusted `this` from RecomputeApproach(), OnWatchedObjectDestroyed() and OnResult().
// Radii set per state: 64.0f / 10.0f / 15.0f / 25.0f and m_DockPointRadius * DAT_0639f518;
// approach speed caps 10.0f and 18.0f (.data:DAT_063ebdb8), otherwise 1000.0f.
void CDockBehavior::EnterState(int newState)
{
    if (newState != DOCK_STATE_GOTO && m_ModeState320 == DOCK_STATE_GOTO)
    {
        // No null test on the pilot in retail.
        m_GotoDirective.navPilotPtr->OnDisengage();
        m_GotoDirective.navPilotPtr->ReleaseDirectiveTarget();   // FUN_062d21c0
        m_GotoDirective.navPilotPtr = nullptr;
        m_SysMgr->m_Thrust.EngageCruise(false);
        m_GotoDirective.idea.Commit();   // AfterburnerIdea at +0x2dc
    }

    m_MaxApproachSpeed46c = 1000.0f;   // .rdata:DAT_0639f47c, unconditional
    m_ModeState320 = newState;

    switch (newState)
    {
    case DOCK_STATE_GOTO:
    {
        // Manager+0x17c is m_BehaviorDispatchTable[2], the Goto behavior; no null test.
        m_GotoDirective.navPilotPtr = m_BehaviorMgr->m_BehaviorDispatchTable[2];

        pub::AI::CDirectiveGotoOp op;
        op.m_ArrivalRange = 1000.0f;   // .data:DAT_063ebdb4
        op.m_FlyThrough = 1;

        IObjRW* proxObj = WatchedObject(m_ProxWatcher450.m_Watcher);
        if (proxObj != nullptr)
        {
            op.m_TetherObjectID = proxObj->GetID();
        }
        else
        {
            op.m_TetherObjectID = 0;
        }

        // FUN_062c2ad0(this+0x450, 0) is the far threshold unscaled.
        op.m_TetherNearRange = m_ProxWatcher450.m_NearDistance;
        op.m_TetherFarRange = QueryHandleRange(&m_ProxWatcher450, 0);

        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            op.m_GotoKind = GOTO_KIND_POINT;
            op.m_Destination = m_DestPoint3cc;
        }
        else
        {
            op.m_GotoKind = GOTO_KIND_OBJECT;
            // The watched object is not null-tested, as retail.
            op.m_TargetID = (int32_t)(
                WatchedObject(m_Watcher324)->GetID());
        }

        // All on [this+0x2f0] with no null test.
        CGotoBehavior* const pilot = static_cast<CGotoBehavior*>(
            m_GotoDirective.navPilotPtr);
        pilot->OnApplyDirective(&op);
        pilot->OnEngage();
        pilot->m_WaitForFace = 0;
        return;
    }
    case DOCK_STATE_APPROACH:
    {
        SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);   // FUN_062d21d0

        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            // Each FSTP to a float is a float below; everything kept on the x87 stack is double.
            NavHelperRefreshLeadPoint();
            SystemManager* const sys = m_SysMgr;

            Vector delta;
            delta.x = (float)((double)sys->m_SelfTarget.m_CachedPos.x - m_DestPoint3cc.x);
            delta.y = (float)((double)sys->m_SelfTarget.m_CachedPos.y - m_DestPoint3cc.y);
            delta.z = (float)((double)sys->m_SelfTarget.m_CachedPos.z - m_DestPoint3cc.z);

            // The watched object is not null-tested; FUN_062e6010 gives its size.
            IObjRW* const watched = WatchedObject(m_Watcher324);
            Matrix const& rot0 = watched->GetTransform().rotation;
            float const col0X = rot0.e[0][0];
            float const col0Y = rot0.e[1][0];
            float const col0Z = rot0.e[2][0];
            double const size = Behavior_GetIfaceMaxScalarAttribute(watched);

            // Offset = column0 * Size * 2 * (1/3) (DAT_0639f520). x stays on the x87 stack; y and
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

            // Spread = lerp(-128, 128, rand() / 32768) (DAT_0639f490, DAT_063997d0); the rand()
            // product is stored as a double, the result as a float.
            float const spreadHalf = 128.0f;
            float const spreadLow = -spreadHalf;
            double const randUnit = (double)rand() * 3.0517578125e-05;
            float const spread = (float)(
                ((double)spreadHalf - spreadLow) * randUnit + spreadLow);

            // Column 1 of a second get_transform() call, times Spread, plus Offset. x goes
            // through a float temporary first; z stays on the x87 stack.
            Matrix const& rot1 = watched->GetTransform().rotation;
            float const col1X = rot1.e[0][1];
            float const col1Y = rot1.e[1][1];
            float const col1Z = rot1.e[2][1];
            float const spreadX = (float)((double)col1X * spread);
            float const jitterX = (float)((double)spreadX + offset.x);
            float const jitterY = (float)((double)col1Y * spread + offset.y);
            double const jitterZ = (double)col1Z * spread + offset.z;

            // m_InterceptPoint39c = m_DestPoint3cc + (64 - 200) * m_Facing38c + jitter (DAT_0639f480,
            // DAT_0639f488). x stays on the x87 stack; y and z are rounded after the multiply,
            // z once more after adding Dest.z.
            double const back = 64.0 - 200.0;
            double const backX = back * m_Facing38c.x;
            float const backY = (float)(back * m_Facing38c.y);
            float const backZ = (float)(back * m_Facing38c.z);
            double const baseX = backX + m_DestPoint3cc.x;
            double const baseY = (double)backY + m_DestPoint3cc.y;
            float const baseZ = (float)((double)backZ + m_DestPoint3cc.z);
            m_InterceptPoint39c.x = (float)(baseX + jitterX);
            m_InterceptPoint39c.y = (float)(baseY + jitterY);
            m_InterceptPoint39c.z = (float)((double)baseZ + jitterZ);

            // m_StandOffRadius from the watched object's size: times 0.5f (DAT_0639c13c) for
            // 0x80, times 1/3 for 0x40 only, otherwise unchanged.
            unsigned int const typeBits = m_StateFlags32c;
            if ((typeBits & OBJ_TRADELANE_RING) != 0)
                m_StandOffRadius = (float)(
                    (double)Behavior_GetIfaceMaxScalarAttribute(watched) * 0.5);
            else if ((typeBits & OBJ_JUMP_GATE) != 0)
                m_StandOffRadius = (float)(
                    (double)Behavior_GetIfaceMaxScalarAttribute(watched) * oneThird);
        }

        // LAB_062c4151, reached from both branches.
        m_Move.SetMode(MOVE_MODE_ENGINE);                           // FUN_062d5980
        m_Move.SetRange3c(64.0f);                    // bind_to_dc fold, .rdata:DAT_0639f480
        m_Move.SetPosition(m_InterceptPoint39c);       // FUN_062d5840
        m_Face.SetPosition(m_InterceptPoint39c);       // FUN_062d7560
        m_Move.SetField44(MOVE_STOP_THROTTLE_CUT);                        // FUN_062d88b0
        return;
    }
    case DOCK_STATE_AWAIT_REPLY:
        m_Move.SetField44(MOVE_STOP_THROTTLE_CUT);                        // FUN_062d88b0
        m_Move.Commit();
        m_Face.Commit();
        return;
    case 6:
        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetAngleWeight8c(BitCast<float>(0x3ec90fdbu)); // FUN_062d93c0, pi/8
            m_Face.SetPosition(m_DestPoint3cc);           // FUN_062d7560
            m_Move.SetPosition(m_DestPoint3cc);           // FUN_062d5840
            m_Move.SetRange3c(10.0f);                   // bind_to_dc fold
            m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                       // FUN_062d88b0
            m_MaxApproachSpeed46c = 10.0f;
            return;
        }
        if ((m_StateFlags32c & OBJ_JUMP_HOLE) != 0)
            break;

        m_Face.SetBasis(m_Orient3a8);                     // FUN_062d75c0
        m_Move.SetPosition(m_InterceptPoint39c);          // FUN_062d5840
        m_Move.SetRange3c(10.0f);                       // bind_to_dc fold, .data:DAT_063ebdbc
        m_Move.SetMode(MOVE_MODE_TRADELANE);                              // FUN_062d5980
        m_MaxApproachSpeed46c = 18.0f;                   // .data:DAT_063ebdb8
        // FUN_062d5a80 copies three dwords into MoveIdea::m_Offset4c.
        m_Move.m_Offset4c = m_HPMountOffset;
        return;
    case 7:
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                           // FUN_062d88b0
        m_Move.m_Offset4c = m_HPMountOffset; // FUN_062d5a80
        if (m_CombatFlag344 != 0)
        {
            m_Face.SetPosition(m_SavedPosition3fc);       // FUN_062d7560
            m_Move.SetMode(MOVE_MODE_ENGINE);                          // FUN_062d5980
            m_Move.SetPosition(m_SavedPosition3fc);       // FUN_062d5840
            m_Move.SetRange3c(25.0f);                   // bind_to_dc fold, .data:DAT_063ebdc4
            return;
        }
        m_Face.SetBasis(m_OrientMatrix3d8);               // FUN_062d75c0
        m_Move.SetPosition(m_DestPoint3cc);               // FUN_062d5840
        m_Move.SetRange3c(15.0f);                       // bind_to_dc fold, .data:DAT_063ebdc0
        m_Move.SetMode(MOVE_MODE_TRADELANE);                              // FUN_062d5980
        m_MaxApproachSpeed46c = 18.0f;                   // .data:DAT_063ebdb8
        return;
    case DOCK_STATE_SPLINE:
        BuildFinalApproachSpline();                         // FUN_062c56d0
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_SplineMove.SetStopStyle(MOVE_STOP_FLY_THROUGH);                          // FUN_062da400
        return;
    case 9:
    {
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetPosition(m_SavedPosition3fc);           // FUN_062d5840
        m_Move.m_Offset4c = m_HPMountOffset; // FUN_062d5a80
        // Float radius times double DAT_0639f518 (0.6), rounded once.
        m_Move.SetRange3c((float)(
            (double)m_DockPointRadius * ENTER_STATE9_RADIUS_SCALE));

        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetDirection(m_Facing38c);             // FUN_062d7590
            m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                       // FUN_062d88b0
            return;
        }
        if ((m_StateFlags32c & OBJ_JUMP_HOLE) != 0)
        {
            m_Move.SetMode(MOVE_MODE_ENGINE);                          // FUN_062d5980
            // FUN_062d5a70 writes MoveIdea+0x59, not the +0x58 SetField58() writes.
            m_Move.SetField59(0);
            m_Move.SetAngle38(BitCast<float>(0x3eb2b8c3u)); // set_origin_h fold
            m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                       // FUN_062d88b0
            m_Face.SetPosition(m_SavedPosition3fc);       // FUN_062d7560
            return;
        }
        // No null test on m_BehaviorMgr.
        m_BehaviorMgr->LockManeuvers(true);
        m_Move.SetField44(MOVE_STOP_THROTTLE_CUT);                           // FUN_062d88b0
        if (m_CombatFlag344 != 0)
        {
            m_Face.SetPosition(m_SavedPosition3fc);       // FUN_062d7560
            m_Move.SetMode(MOVE_MODE_ENGINE);                          // FUN_062d5980
            return;
        }
        // +0x40c is a 3x3 Matrix: FUN_062d75c0 copies nine dwords.
        m_Face.SetBasis(m_Orient40c);
        m_Move.SetMode(MOVE_MODE_TRADELANE);                              // FUN_062d5980
        m_MaxApproachSpeed46c = 18.0f;                   // .data:DAT_063ebdb8
        if ((m_StateFlags32c & OBJ_DOCKING_RING) != 0)
            break;
        m_SysMgr->m_GunGroups.SetShieldActive(0);   // FUN_062e9a60
        return;
    }
    case DOCK_STATE_COOLDOWN:
        m_StateTimer340 = 0.0f;
        return;
    case DOCK_STATE_DONE:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, 0);   // FUN_062d29a0
        return;
    case DOCK_STATE_FAILED:
        // Same sequence, result 2.
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, 2);   // FUN_062d29a0
        return;
    default:
        // States 3, 5, 0xa and out-of-range values only get the writes above.
        break;
    }
}

// FUN_062c50e0.
void CDockBehavior::RefreshApproachState()
{
    if (m_DockPortIndex < -1)   // signed
        return;
    CWatchable const* const watched = m_Watcher324.Target();
    if (watched == nullptr)
        return;

    // get_dock_hardpoints (IObjInspect +0xc8); the transforms are left uninitialised by retail.
    IObjInspect const* const obj = ObjInspectOf(reinterpret_cast<char const*>(watched) - 8);
    Transform xformA;
    Transform xformB;
    Transform xformC;
    obj->GetDockHardpoints(m_DockPortIndex, reinterpret_cast<TerminalType*>(&m_TerminalType),
                             &xformA, &xformB, &xformC, &m_DockPointRadius);
    m_SavedPosition3fc = xformA.translation;
    m_Orient40c = xformA.rotation;
    m_DestPoint3cc = xformB.translation;
    m_OrientMatrix3d8 = xformB.rotation;
    m_InterceptPoint39c = xformC.translation;
    m_Orient3a8 = xformC.rotation;

    m_CombatFlag344 = 0;
    if ((m_StateFlags32c & (OBJ_STATION | OBJ_CAPITAL)) == 0)
    {
        Vector d1;
        d1.x = m_DestPoint3cc.x - m_InterceptPoint39c.x;
        d1.y = m_DestPoint3cc.y - m_InterceptPoint39c.y;
        d1.z = m_DestPoint3cc.z - m_InterceptPoint39c.z;
        Vector d2;
        d2.x = m_SavedPosition3fc.x - m_DestPoint3cc.x;
        d2.y = m_SavedPosition3fc.y - m_DestPoint3cc.y;
        d2.z = m_SavedPosition3fc.z - m_DestPoint3cc.z;

        // D2 is normalized first. Strictly below DAT_0639f53c (pi/32).
        Vector n2;
        VecNormalize3(&d2, &n2);
        Vector n1;
        VecNormalize3(&d1, &n1);
        double const angle = std::acos(ClampedDot3(n1, n2));
        if (angle < 3.14159274f / 32.0f)
        {
            // Sum of the three z columns, each partial sum rounded to float.
            Vector sum1;
            sum1.x = m_Orient40c.e[0][2] + m_OrientMatrix3d8.e[0][2];
            sum1.y = m_Orient40c.e[1][2] + m_OrientMatrix3d8.e[1][2];
            sum1.z = m_Orient40c.e[2][2] + m_OrientMatrix3d8.e[2][2];
            Vector sum2;
            sum2.x = sum1.x + m_Orient3a8.e[0][2];
            sum2.y = sum1.y + m_Orient3a8.e[1][2];
            sum2.z = sum1.z + m_Orient3a8.e[2][2];
            // D2 un-normalized here; strictly above 0.9999f (DAT_0639f538).
            Vector negSum;
            negSum.x = -sum2.x;
            negSum.y = -sum2.y;
            negSum.z = -sum2.z;
            if (ClampedDot3(d2, negSum) > 0.9999f)
                m_CombatFlag344 = 1;
        }
    }

    if ((m_StateFlags32c & OBJ_JUMP_GATE) == 0)
        return;

    Vector d3;
    d3.x = m_SavedPosition3fc.x - m_DestPoint3cc.x;
    d3.y = m_SavedPosition3fc.y - m_DestPoint3cc.y;
    d3.z = m_SavedPosition3fc.z - m_DestPoint3cc.z;
    Vector n3;
    VecNormalize3(&d3, &n3);
    m_Facing38c = n3;
}

// ----------------------------------------------------------------------------
// FUN_062c4900, Update()'s non-virtual tail: the per-state tick of the dock state machine.
// Case 0xb's threshold is 3.0f, or .rdata:DAT_0639e884 (10.0f) for a player owner outside
// single player.
int CDockBehavior::UpdateApproachTail()
{
    // Retail keeps the result in a stack local preset to 1 and stores it on every exit.
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    AdvancePreamble();  // FUN_062c47f0

    if (m_ModeState320 == DOCK_STATE_GOTO)
    {
        // Hand the tick delta to the Goto pilot, then its slot 7; anything but 2 leaves
        // through the default case. navPilotPtr is never null-tested.
        CBehavior* const pilot = m_GotoDirective.navPilotPtr;
        pilot->m_DeltaTime = m_DeltaTime;
        if (pilot->OnUpdate() != BEHAVIOR_UPDATE_FINISHED)
            return m_UpdateResult;

        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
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
    if (m_ModeState320 != DOCK_STATE_DONE)
    {
        // Aborts on not-greater or unordered. The watched object is not null-tested.
        float health = 1.0f;
        WatchedObject(m_Watcher324)->GetStatus(health);
        if (!(health > 0.0f))
            aborted = true;
    }

    {
        CWatchable const* proxWatched = m_ProxWatcher450.m_Watcher.Target();
        if (aborted ||
            ((proxWatched != nullptr) && (proxWatched != reinterpret_cast<CWatchable const*>(8)) &&
             ((m_ProxWatcher450.m_ZoneFlags & PROX_ZONE_NEAR) == 0)))
        {
            m_Move.SetField44(MOVE_STOP_THROTTLE_CUT);     // FUN_062d88b0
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

    switch (m_ModeState320)
    {
    case DOCK_STATE_APPROACH:
    {
        // In retail's order; m_OwnerContext is not null-tested.
        if ((m_LaneNextRing == nullptr) &&
            !m_OwnerContext->IsPlayer() &&
            ((char)m_StateFlags32c < 0))
        {
            EnterState(DOCK_STATE_DONE);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        bool pastDock = false;
        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            // ((Dz*Fz + Dy*Fy) + Dx*Fx) on the x87 stack; >= 0 or unordered falls to
            // LAB_062c4c04, < 0 exits to LAB_062c4c35.
            NavHelperRefreshLeadPoint();
            SystemManager* const sys = m_SysMgr;
            Vector delta;
            delta.x = sys->m_SelfTarget.m_CachedPos.x - m_DestPoint3cc.x;
            delta.y = sys->m_SelfTarget.m_CachedPos.y - m_DestPoint3cc.y;
            delta.z = sys->m_SelfTarget.m_CachedPos.z - m_DestPoint3cc.z;
            double const along = (double)delta.z * m_Facing38c.z
                               + (double)delta.y * m_Facing38c.y
                               + (double)delta.x * m_Facing38c.x;
            // Retail then compares against 200.0f (DAT_0639f488) and exits on not-greater,
            // always taken for a negative value, so 062c4b0e-062c4bfe is unreachable.
            pastDock = along < 0.0;
        }

        if (!pastDock)
        {
            // The FaceIdea's result is discarded; the MoveIdea's decides.
            (void)m_Face.Update(m_DeltaTime);
            if (m_Move.Update(m_DeltaTime) != 1)
                break;
        }

        EnterState(((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0) ? 6 : DOCK_STATE_REQUEST);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_REQUEST:
    {
        // The slot-0x5c mode and target id are filled in only on the sign-bit branch.
        int slotMode = REQUEST_EVENT_DOCK;
        int targetQuery = 0;
        if ((char)m_StateFlags32c < 0)
        {
            m_SavedPosition3fc = m_DestPoint3cc;
            // m_LaneNextRing is not null-tested.
            targetQuery = (int)m_LaneNextRing->GetID();
            slotMode = REQUEST_EVENT_TRADELANE;
        }
        if (m_ApproachClearedFlag334 != 0)
        {
            EnterState(6);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        EnterState(DOCK_STATE_AWAIT_REPLY);
        m_RequestPending = 1;

        // The docking object is not null-tested.
        int const engineQuery = (int)WatchedObject(m_Watcher324)->GetID();

        // IObjAffect slot 23 (+0x5c) with this+0x2c, our own RequestCB base, last; the shape
        // is fixed by Server.dll's Ship body .text:06d02670. Result unused; no null test on
        // m_OwnerContext.
        (void)ObjAffectOf(m_OwnerContext)->RequestEvent(
            slotMode, reinterpret_cast<unsigned const*>(&engineQuery),
            reinterpret_cast<unsigned const*>(&targetQuery), 0,
            this);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case 6:
        if ((m_StateFlags32c & OBJ_JUMP_HOLE) != 0)
        {
            EnterState(9);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        {
            int moveResult = m_Move.Update(m_DeltaTime);
            int faceResult = m_Face.Update(m_DeltaTime);
            if (((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0) && (faceResult == 1))
            {
                EnterState(DOCK_STATE_SPLINE);
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return m_UpdateResult;
            }
            if (moveResult != 1)
                break;
            EnterState((m_CombatFlag344 != 0) ? 9 : 7);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
    case 7:
        // Only the MoveIdea's result is tested; falls into case 10's tail either way.
        (void)m_Face.Update(m_DeltaTime);
        if (m_Move.Update(m_DeltaTime) == 1)
            EnterState(9);
        [[fallthrough]];
    case 10:
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return m_UpdateResult;
    case DOCK_STATE_SPLINE:
    {
        if (m_SplineMove.Update(m_DeltaTime) == 1)
        {
            m_SplineMove.Commit();
            EnterState(9);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        // FUN_062da3f0 against .rdata:DAT_0639f534 (pi/16); unordered builds the spline.
        if (!(m_SplineMove.GetFaceAngle() < 0.19634955f))
        {
            BuildFinalApproachSpline();       // FUN_062c56d0
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        break;
    }
    case 9:
    {
        // Retail stores 0 into the result first; exits that do not set it again return 0.
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        (void)m_Face.Update(m_DeltaTime);
        int moveResult = m_Move.Update(m_DeltaTime);

        if ((char)m_StateFlags32c < 0)
        {
            if (moveResult != 1)
            {
                // m_SavedPosition3fc + m_Facing38c * .rdata:DAT_0639f530 (-25.0f). x and y stay on
                // the x87 stack until the add; z's product is rounded first.
                Vector retreatPoint;
                retreatPoint.x = (float)((double)m_Facing38c.x * -25.0 + m_SavedPosition3fc.x);
                retreatPoint.y = (float)((double)m_Facing38c.y * -25.0 + m_SavedPosition3fc.y);
                float const backZ = (float)((double)m_Facing38c.z * -25.0);
                retreatPoint.z = (float)((double)backZ + m_SavedPosition3fc.z);
                // FUN_062e53e0.
                if (!IsPointOutsideHeadingCone(retreatPoint, m_OwnerContext, 0.0f))
                    break;
            }

            m_Move.Commit();
            m_Face.Commit();
            // IObjAffect slot 18.
            (void)ObjAffectOf(m_OwnerContext)->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);

            // IObjAffect slot 25; a non-zero result enters state 0xd.
            IObjRW* engineObj = WatchedObject(m_Watcher324);
            if (ObjAffectOf(m_OwnerContext)->GoTradelane(engineObj, m_LaneNextRing, false, 0.0f) != 0)
            {
                EnterState(DOCK_STATE_FAILED);
                return m_UpdateResult;
            }
            // FUN_062d4520 on m_BehaviorMgr.
            m_BehaviorMgr->QueueNotification(
                m_OwnerContext, 0, 0.0f);
            m_Move.SetField44(MOVE_STOP_FLY_THROUGH);   // FUN_062d88b0
            EnterState(10);
            m_AbortFlag398 = 1;
            m_RequestPending = 1;
            return m_UpdateResult;
        }

        if (moveResult != 1)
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
        m_StateTimer340 += m_DeltaTime;
        float threshold = 3.0f;
        if (!SinglePlayer() && m_OwnerContext->IsPlayer())
        {
            // .rdata:DAT_0639e884 (00 00 20 41); the listing mis-slices it into a string.
            // No null test on m_OwnerContext.
            threshold = 10.0f;
        }
        // Strictly less; unordered stays.
        if (!(threshold < m_StateTimer340))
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

// FUN_062c4530. A jump table on m_ModeState320 - 2:
//   mode 2       -> the range test
//   modes 3, 6   -> the facing test, then the range test
//   mode 8       -> range test only when m_RequestPending or m_ApproachClearedFlag334
//   modes 4/5/7 and anything else -> true
// The range test is FUN_062e4500 (IsWithinInterceptRangeOfIface) on SystemManager+0x14fc and
// the watched object with float(1000.0f (.data DAT_063ebdb4) * 1.05 (double DAT_0639f528)).
bool CDockBehavior::CheckCanProceed()
{
    SystemManager* const sys = m_SysMgr;
    switch (m_ModeState320)
    {
    case DOCK_STATE_REQUEST:
    case 6:
    {
        if ((m_StateFlags32c & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) == 0)
            break;
        NavHelperRefreshLeadPoint();   // FUN_062c47c0
        Vector delta;
        delta.x = sys->m_SelfTarget.m_CachedPos.x - m_DestPoint3cc.x;
        delta.y = sys->m_SelfTarget.m_CachedPos.y - m_DestPoint3cc.y;
        delta.z = sys->m_SelfTarget.m_CachedPos.z - m_DestPoint3cc.z;
        // On the x87 stack; false on >= 0 or unordered.
        double const along = (double)delta.z * m_Facing38c.z
                           + (double)delta.y * m_Facing38c.y
                           + (double)delta.x * m_Facing38c.x;
        if (!(along < 0.0))
            return false;
        // Retail then compares against 200.0f (DAT_0639f488) and goes to the range test on
        // not-greater, always taken for a negative value, so 062c460e-062c46fc is unreachable
        // in retail and not reproduced.
        break;
    }
    case DOCK_STATE_SPLINE:
        if (m_RequestPending == 0 && m_ApproachClearedFlag334 == 0)
            return false;
        break;
    case DOCK_STATE_APPROACH:
        break;
    default:
        return true;
    }

    IObjRW* const watched = WatchedObject(m_Watcher324);
    float const range = (float)(1000.0 * 1.05);           // float times double
    return IsWithinInterceptRangeOfIface(&sys->m_SelfTarget, watched, range);
}

// ----------------------------------------------------------------------------
// FUN_062c47f0, run every tick: this tick's linear and angular speed caps for the three Ideas.
//
//   LinearCap  = m_MaxApproachSpeed46c
//   AngularCap = DAT_0639f47c (1000.0f)
//   if (ComputeFormationFollowerEnvelope(m_SysMgr + 0x1364, &Envelope))
//   {
//       LinearCap  = min(LinearCap,  Envelope.Speed);
//       AngularCap = min(AngularCap, Envelope.angularSpeed);
//   }
//   if (ObjRwFromWatchable(m_ProxWatcher450) != null)
//       LinearCap = min(LinearCap, ProximityWatcher::ComputeSpeedCap(...));
//   Move/C get LinearCap, Face (the FaceIdea) AngularCap.
//
// The min-clamps keep the incumbent only when it is strictly less (unordered takes the new
// value). Retail calls ProximityWatcher::ComputeSpeedCap twice with identical arguments (MSVC's
// min() with an ST0 return that FCOMP pops): the compare uses the unrounded first result, the
// store the rounded second, and only a strictly greater cap skips the store.
void CDockBehavior::AdvancePreamble()
{
    float linearCap = m_MaxApproachSpeed46c;
    float angularCap = 1000.0f;

    // Retail zeroes the first four dwords and lets the callee write the trailing byte, so
    // cruiseAllowed is left alone.
    FormationFollowerEnvelope envelope;
    envelope.speed = 0.0f;
    envelope.throttle = 0.0f;
    envelope.angularSpeed = 0.0f;
    envelope.angularThrottle = 0.0f;

    // This caller reads only +0x00 and +0x08; GotoBehavior::Update reads the other three.
    if (m_SysMgr->m_FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
    {
        if (!(linearCap < envelope.speed))
            linearCap = envelope.speed;
        if (!(angularCap < envelope.angularSpeed))
            angularCap = envelope.angularSpeed;
    }

    if (WatchedObject(m_ProxWatcher450.m_Watcher) != nullptr)
    {
        if (!(m_ProxWatcher450.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f) >
              (double)linearCap))
        {
            linearCap = (float)m_ProxWatcher450.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f);
        }
    }

    m_Move.SetThrottleScale(linearCap);
    m_Face.SetThrottleScale(angularCap);
    m_SplineMove.SetThrottleScale(linearCap);
}

// FUN_062c56d0. Builds the final-approach Catmull-Rom segment at +0x348 and gives it to
// m_SplineMove. Every component is one float operation (FUN_0628b030 Vec3Assign / FUN_062887d0
// Vector add); only the two lengths stay on the x87 stack through FSQRT and the scale, so double.
void CDockBehavior::BuildFinalApproachSpline()
{
    SystemManager* const sys = m_SysMgr;

    // Without a formation leader (FUN_062ecab0), the owner's formation offset rotated into
    // world space by the 3DMathEngine's TransformMatrix.
    Vector formationOffset;
    formationOffset.x = 0.0f;
    formationOffset.y = 0.0f;
    formationOffset.z = 0.0f;
    bool const hasLeader = sys->m_FormationLeaders.GetFormationLeader() != nullptr;
    if (!hasLeader)
    {
        m_OwnerContext->GetFormationOffset(formationOffset);
        Transform const& shipXform = sys->m_SelfTarget.m_Iface->GetTransform();
        Vector rotated;
        Acquire3DMathEngine()->TransformMatrix(rotated, shipXform.rotation, formationOffset);
        formationOffset = rotated;
    }

    NavHelperRefreshLeadPoint();   // FUN_062c47c0
    m_Spline.m_P1.x = sys->m_SelfTarget.m_CachedPos.x + formationOffset.x;
    m_Spline.m_P1.y = sys->m_SelfTarget.m_CachedPos.y + formationOffset.y;
    m_Spline.m_P1.z = sys->m_SelfTarget.m_CachedPos.z + formationOffset.z;

    Vector dockPoint;
    dockPoint.x = m_DestPoint3cc.x + m_DestPointOffset.x;
    dockPoint.y = m_DestPoint3cc.y + m_DestPointOffset.y;
    dockPoint.z = m_DestPoint3cc.z + m_DestPointOffset.z;
    m_Spline.m_P2.x = dockPoint.x + formationOffset.x;
    m_Spline.m_P2.y = dockPoint.y + formationOffset.y;
    m_Spline.m_P2.z = dockPoint.z + formationOffset.z;

    // Retail rebuilds the same difference twice; (z*z + y*y) + x*x, FSQRT, times 0.5f
    // (DAT_063ebdac) and 2.5f (DAT_063ebdb0).
    Vector span;
    span.x = m_Spline.m_P2.x - m_Spline.m_P1.x;
    span.y = m_Spline.m_P2.y - m_Spline.m_P1.y;
    span.z = m_Spline.m_P2.z - m_Spline.m_P1.z;
    double const spanLength = std::sqrt((double)span.z * span.z
                                        + (double)span.y * span.y
                                        + (double)span.x * span.x);
    float const leadIn = (float)(spanLength * 0.5);
    float const leadOut = (float)(spanLength * 2.5);

    // Rotation column 2; retail negates it (FUN_062c5a70) and back (FCHS), an exact identity.
    Transform const& xform = sys->m_SelfTarget.m_Iface->GetTransform();
    Vector forward;
    forward.x = xform.rotation.e[0][2];
    forward.y = xform.rotation.e[1][2];
    forward.z = xform.rotation.e[2][2];

    Vector ahead;
    ahead.x = forward.x * leadIn;
    ahead.y = forward.y * leadIn;
    ahead.z = forward.z * leadIn;
    Vector start;
    start.x = ahead.x + m_Spline.m_P1.x;
    start.y = ahead.y + m_Spline.m_P1.y;
    start.z = ahead.z + m_Spline.m_P1.z;
    m_Spline.m_P0.x = start.x + formationOffset.x;
    m_Spline.m_P0.y = start.y + formationOffset.y;
    m_Spline.m_P0.z = start.z + formationOffset.z;

    Vector behind;
    behind.x = leadOut * m_Facing38c.x;
    behind.y = leadOut * m_Facing38c.y;
    behind.z = leadOut * m_Facing38c.z;
    Vector end;
    end.x = behind.x + m_Spline.m_P2.x;
    end.y = behind.y + m_Spline.m_P2.y;
    end.z = behind.z + m_Spline.m_P2.z;
    m_Spline.m_P3.x = end.x + formationOffset.x;
    m_Spline.m_P3.y = end.y + formationOffset.y;
    m_Spline.m_P3.z = end.z + formationOffset.z;

    m_Spline.CalculateArclength();
    m_SplineMove.SetSpline(&m_Spline);                                   // FUN_062da380
}

// Inlined in retail (062c4a72, 062c4b0e, 062c3e97): the SystemManager's physical-radius cache,
// latch +0x157a, centre +0x1508, radius +0x1514. Neither pointer is null-tested.
void CDockBehavior::NavHelperRefreshLeadPoint()
{
    SystemManager* const sys = m_SysMgr;
    if (sys->m_SelfTarget.m_PosValid != 0)
        return;
    sys->m_SelfTarget.m_PosValid = 1;
    sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                          sys->m_SelfTarget.m_CachedPos);
}

// Idea setters used above (common_idea.h):
//   FUN_062d5840 -> MoveIdea::SetPosition       FUN_062d7560 -> FaceIdea::SetPosition
//   FUN_062d5980 -> MoveIdea::SetMode           FUN_062d7590 -> FaceIdea::SetDirection
//   .text:062a66b0 -> MoveIdea::SetRange3c      FUN_062d75c0 -> FaceIdea::SetBasis
//   .text:063275f0 -> MoveIdea::SetAngle38      FUN_062d5a80 -> MoveIdea::m_Offset4c store
//   FUN_062d93c0 -> FaceIdea::SetAngleWeight8c  FUN_062da400 -> SplineMoveIdea::SetStopStyle

// .rdata:DAT_0639f518, a double in retail.
double const CDockBehavior::ENTER_STATE9_RADIUS_SCALE = 0.6;
// FUN_062c2ad0, receiver the proximity watcher: its far threshold (+0x0c), times its cruise
// ratio (+0x10) when the byte argument is set. The caller rounds the result to float.
float CDockBehavior::QueryHandleRange(void* handleField, int mode)
{
    DockProximityWatcher const* const watcher = static_cast<DockProximityWatcher const*>(handleField);
    if ((unsigned char)mode != 0)
        return (float)((double)watcher->m_FarDistance * watcher->m_CruiseSpeedRatio);
    return watcher->m_FarDistance;
}

// Slot 10, FUN_062c3370. The argument is a pub::AI::DirectiveDockOp. Always returns true.
// FindVerifiedObject is FUN_062e74a0.
bool CDockBehavior::OnApplyDirective(void* directiveOp)
{
    SystemManagerTimerTable* const objDB = &m_SysMgr->m_Timers;
    // REP MOVSD of the whole op, vptr included.
    std::memcpy(static_cast<void*>(&m_DockOp), directiveOp, sizeof(m_DockOp));
    m_ModeState320 = DOCK_STATE_IDLE;
    m_StateFlags32c = 0;
    IObjRW* const dock = static_cast<IObjRW*>(
        objDB->FindVerifiedObject(&m_DockOp.m_DockObjectID));
    m_Watcher324.Set(dock != nullptr ? static_cast<CWatchable const*>(dock) : nullptr);
    IObjRW* const watched = WatchedObject(m_Watcher324);
    if (watched == nullptr)
    {
        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        return true;
    }

    // An object docking at that base replaces it (FUN_062e7400).
    IObjRW* const docking = objDB->FindObjectDockingAtBase(watched);
    if (docking != nullptr)
        m_Watcher324.Set(docking);

    m_StateFlags32c = GetObjectTypeOrZero(   // FUN_062e6200
        WatchedObject(m_Watcher324));
    m_LaneNextRing = objDB->FindVerifiedObject(reinterpret_cast<unsigned const*>(&m_DockOp.m_NextRingID));   // stored raw
    m_ApproachClearedFlag334 = m_DockOp.m_HasDockPortIndex;
    m_DockPointRadius = -1.0f;
    if (m_DockOp.m_HasDockPortIndex != 0)
    {
        m_RequestedDockPortIndex = m_DockOp.m_DockPortIndex;
        m_DockPortIndex = m_DockOp.m_DockPortIndex;
        RefreshApproachState();                                     // FUN_062c50e0
    }
    else
    {
        m_TerminalType = TERM_NONE;
        m_RequestedDockPortIndex = -1;
    }

    IObjRW* const prox = static_cast<IObjRW*>(
        objDB->FindVerifiedObject(reinterpret_cast<unsigned const*>(&m_DockOp.m_TetherObjectID)));
    m_ProxWatcher450.m_NearDistance = m_DockOp.m_TetherNearRange;
    m_ProxWatcher450.m_FarDistance = m_DockOp.m_TetherFarRange;
    m_ProxWatcher450.m_Watcher.Set(prox != nullptr ? static_cast<CWatchable const*>(prox) : nullptr);
    m_ProxWatcher450.m_ZoneFlags = 0;
    m_ProxWatcher450.m_SavedFlags18 = 0;
    IObjRW* const proxObj = WatchedObject(m_ProxWatcher450.m_Watcher);
    if (proxObj != nullptr)
    {
        // Op+0x28 as a float against double 0.0 (DAT_0639c430); not greater (or unordered)
        // derives the ratio from speeds.
        float const ratio = *reinterpret_cast<float const*>(&m_DockOp.m_TetherCruiseRatio);
        if (ratio > 0.0)
        {
            m_ProxWatcher450.m_CruiseSpeedRatio = ratio;
        }
        else
        {
            // Own cruise speed rounded to float, divided by the prox object's engine speed.
            SystemManager* const sys = m_SysMgr;
            IObjRW* const self = WatchedObject(sys->m_Watcher);
            float const ownSpeed = Behavior_GetSpeed(
                self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
            double const proxSpeed = Behavior_GetSpeed(
                proxObj, 1.0f, IObject::THRUST_EQUIP_ENGINE);
            m_ProxWatcher450.m_CruiseSpeedRatio = (float)(ownSpeed / proxSpeed);
        }
        // Kept on >= 1.0f or unordered.
        if (m_ProxWatcher450.m_CruiseSpeedRatio < 1.0f)
            m_ProxWatcher450.m_CruiseSpeedRatio = 1.0f;
    }
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Slot 21, FUN_062c2f60: release m_Watcher324, then the proximity watcher, when their object's
// id is the one leaving (passed by the manager's loop at .text:062d405c).
void CDockBehavior::OnObjectLeftSystem(void* arg)
{
    unsigned int const leftID = (unsigned int)reinterpret_cast<uintptr_t>(arg);
    IObjRW* const watched = WatchedObject(m_Watcher324);
    if (watched != nullptr && watched->GetID() == leftID)
        m_Watcher324.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher450.m_Watcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher450.m_Watcher.Set(nullptr);
}

// FUN_062c50c0: copies the offset into m_DestPointOffset (+0x444). Called only from
// BaseFollowerBehavior::OnUpdate (.text:062cbc3e) on its m_DockDelegate, m_BehaviorDispatchTable[7].
void CDockBehavior::SetDestPointOffset(Vector const& offset)
{
    m_DestPointOffset = offset;
}
