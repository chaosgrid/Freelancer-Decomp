// The Goto behavior: flies the ship to a point or an object with the Move, Face and m_SplineMove
// ideas.
//
// The class is declared in common_gotobehavior.h and is the base of FreeFlightBehavior.
// OnApplyDirective takes a DirectiveGotoOp. The proximity-watcher helpers (ProxWatcher*) that
// the Dock behavior shares are also defined here.
//
// Retail: Common.dll, class GotoBehavior.

#include "AI/Behaviors/common_gotobehavior.h"
#include "common_iface.h"   // IObjInspect / IObjRW, ObjInspectOf, ObjRwFromWatchable
#include "common_csys.h"          // Transform, Matrix, Acquire3DMathEngine
#include "common_systemmanager.h" // SystemManager: CachedPhysicalCenter/Radius, Flags1578, ExternalIface
#include "x86math.h"              // CI3DMathEngine::TransformMatrix, Vector, Matrix
#include "common_pathfind.h"      // PathfindManager::IsCruiseUnobstructed (FUN_062de160)

#include <cmath>
#include <cstdint>
#include <cstring> // std::memcpy -- the m_GotoOp copy in OnApplyDirective (LAB_062fe670)

// FUN_062fd620. Behavior's ctor FUN_062d2020 runs first. The sub-ideas are FUN_062d4e60 (MoveIdea), FUN_062d6750 (FaceIdea) and
// FUN_062d9bf0 (SplineMoveIdea); m_Watcher370 opens the FUN_062c29b0 POD.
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
    , Pad2ed{}
    , m_Field2f0(1.5f)
    , m_GotoKind(GOTO_KIND_NONE)
    , m_ActiveTargetPos{}    // not written by retail's ctor; value-initialised (OnApplyDirective/Update write it first)
    , m_Destination{}
    , m_Watcher310()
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
    , Pad36d{}
    , m_Watcher370()
    , m_ProxNearDistance(0.0f)
    , m_ProxFarDistance(0.0f)
    // m_ProxCruiseSpeedRatio/m_ProxZoneFlags/m_SavedFlags388 are the tail of the shared 0x1c-byte
    // proximity-watcher struct. Deviation: retail's FUN_062c29b0 zeroes only its first four
    // dwords and leaves these three uninitialised (as DockBehavior's ctor does at
    // +0x460/+0x464/+0x468); they are zeroed here because Update reads m_ProxZoneFlags (062fe1c4) on
    // a path reachable before FUN_062c2af0 writes it.
    , m_ProxCruiseSpeedRatio(0.0f)
    , m_ProxZoneFlags(0)
    , m_SavedFlags388(0)
    , m_GotoOp()
{
}

// FUN_062fd7a0 (scalar deleting FUN_062fd780). Retail unwatches six watchers in this order:
// +0x370, +0x310, +0x204 (m_SplineMove.Face), +0x18c (m_SplineMove.Move), +0xb8 (Face),
// +0x40 (Move). ~Behavior (FUN_062d2080) chains after.
CGotoBehavior::~CGotoBehavior()
{
    m_Watcher370.Set(nullptr);
    m_Watcher310.Set(nullptr);
    m_SplineMove.m_Face.m_Watcher.Set(nullptr);
    m_SplineMove.m_Move.m_Watcher.Set(nullptr);
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);
}

// ============================================================================
// The shared 0x1c-byte proximity-watcher struct (+0x00 BaseWatcher, +0x08 near, +0x0c far,
// +0x10 cruise multiplier, +0x14 zone flags, +0x18 saved flags). The near/far thresholds
// are multiplied by +0x10 exactly while the watched object reports cruise engaged.
// FPU compare polarity below comes from the raw listing, not the decompilation.
// ============================================================================

// FUN_062c29f0. Only caller is GotoBehavior::OnApplyDirective.
void ProxWatcherInit(ProximityWatcher* watcher, SystemManager* sysMgr, void* target, float nearValue, float farValue,
                     float cruiseRatio)
{
    BaseWatcher* const w = &watcher->watcher;
    watcher->nearDistance = nearValue;
    watcher->farDistance = farValue;
    IObjRW* const targetObj = static_cast<IObjRW*>(target);
    w->Set(targetObj != nullptr ? static_cast<CWatchable const*>(targetObj) : nullptr);
    watcher->zoneFlags = 0;
    watcher->savedFlags18 = 0;
    IObjRW* const watched = WatchedObject(*w);
    if (watched == nullptr)
        return;
    float* const ratio = &watcher->cruiseSpeedRatio;
    // DAT_0639c430 = 0.0 (double); NaN takes the speed quotient.
    if (cruiseRatio > 0.0)
    {
        *ratio = cruiseRatio;
    }
    else
    {
        // Own cruise speed (stored to float) over the watched object's engine speed; the
        // quotient is stored to float.
        IObjRW* const self = WatchedObject(sysMgr->m_Watcher);
        float const ownSpeed = Behavior_GetSpeed(
            self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
        double const watchedSpeed = Behavior_GetSpeed(
            watched, 1.0f, IObject::THRUST_EQUIP_ENGINE);
        *ratio = (float)(ownSpeed / watchedSpeed);
    }
    // Unordered keeps the value.
    if (*ratio < 1.0f)
        *ratio = 1.0f;
}

// FUN_062c2af0.
void ProxWatcherRecomputeZoneFlags(ProximityWatcher* watcher, SystemManager* sysMgr, Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(watcher->watcher);
    if (obj == nullptr)
        return;

    unsigned* const zoneFlags = &watcher->zoneFlags;
    unsigned* const savedFlags = &watcher->savedFlags18;

    // Snapshot last tick's zones; the hysteresis bands below OR it back in.
    *savedFlags = *zoneFlags;

    Vector const& pos = obj->GetPosition();
    float const dx = pos.x - refPoint.x;
    float const dy = pos.y - refPoint.y;
    float const dz = pos.z - refPoint.z;

    AITarget* const steerElem = &sysMgr->m_SelfTarget;
    // Unrounded ST0 return.
    double const radialClearance = GetSignedRadialClearanceToPoint(steerElem, refPoint); // FUN_062e4ea0

    // (z*z + x*x) + y*y of the float differences, square-rooted unrounded; unordered
    // leaves bit 1 clear.
    *zoneFlags = 0;
    double const distance = std::sqrt(((double)dz * dz + (double)dx * dx) +
                                      (double)dy * dy);
    if (radialClearance > distance)
        *zoneFlags = PROX_ZONE_OVERLAP;

    // Retail re-reads the watcher before each of the next two calls and re-guards neither.
    IObjRW* const clearanceObj = WatchedObject(watcher->watcher);
    // Rounded to float (stored into the RefPoint argument's home slot).
    float const interceptClearance = (float)GetInterceptClearanceOfIface(steerElem, clearanceObj); // FUN_062e4bb0

    IObjRW* const cruiseObj = WatchedObject(watcher->watcher);
    bool cruiseActive = false;
    cruiseObj->IsCruiseActive(cruiseActive);

    // The limits are re-derived on the x87 stack for each compare and never stored.
    float const cruiseScale = watcher->cruiseSpeedRatio;
    double const nearLimit = cruiseActive
        ? (double)watcher->nearDistance * cruiseScale
        : (double)watcher->nearDistance;
    double const farLimit = cruiseActive
        ? (double)watcher->farDistance * cruiseScale
        : (double)watcher->farDistance;

    // DAT_0639e6d4 = 50.0f, the half-width of the hysteresis band around each limit.
    double const hysteresisBand = 50.0;
    double const clearance = interceptClearance;

    // Greater or unordered skips each test. Inside the band the previous tick's zone bits
    // are OR'd back in.
    if (clearance <= nearLimit - hysteresisBand)
        *zoneFlags |= PROX_ZONE_NEAR;
    else if (clearance <= nearLimit + hysteresisBand)
        *zoneFlags |= *savedFlags;

    // Same on the far limit, but retail returns right after setting bit 0x4.
    if (clearance <= farLimit - hysteresisBand)
    {
        *zoneFlags |= PROX_ZONE_FAR;
        return;
    }
    if (clearance <= farLimit + hysteresisBand)
        *zoneFlags |= *savedFlags;
}

// FUN_062c2c70.
double ProxWatcherComputeSpeedCap(ProximityWatcher* watcher, IObjRW* ownerContext, SystemManager* sysMgr,
                                  int selector, float selectorValue)
{
    IObjRW* const obj = WatchedObject(watcher->watcher);
    if (obj == nullptr)
        return 0.0f;

    ThrustEquipType const thrustType = (ThrustEquipType)selector;

    // The value argument is SelectorValue only for Selector 1, else 1.0f; the selector is
    // passed on unchanged.
    float const queryValue = (selector == 1) ? selectorValue : 1.0f;
    float const ownerSpeed =
        Behavior_GetSpeed(ownerContext, queryValue, thrustType); // FUN_062e5af0

    unsigned const zoneFlags = watcher->zoneFlags;
    double zoneSpeed;
    if ((zoneFlags & (PROX_ZONE_OVERLAP | PROX_ZONE_NEAR)) != 0)
    {
        // Retail has two identical arms (one re-reads the watcher, one passes a null
        // receiver); collapsed, since Behavior_GetSpeed returns 0.0f on null.
        zoneSpeed = Behavior_GetSpeed(
            WatchedObject(watcher->watcher), 1.0f, thrustType);
    }
    else if ((zoneFlags & PROX_ZONE_FAR) == 0)
    {
        zoneSpeed = 0.0f;
    }
    else
    {
        // Linear blend of the clearance across the two thresholds, unscaled here (unlike
        // ProxWatcherRecomputeZoneFlags, which cruise-scales them). Only Blend is rounded.
        float const nearThreshold = watcher->nearDistance;
        float const farThreshold = watcher->farDistance;
        AITarget* const steerElem = &sysMgr->m_SelfTarget;
        double const clearance = GetInterceptClearanceOfIface(steerElem, obj); // FUN_062e4bb0
        float const blend = (float)(
            1.0 - ((clearance - nearThreshold) / ((double)farThreshold - nearThreshold))); // DAT_0639a1d0 = 1.0f

        // Retail really multiplies by Blend twice (a square), unrounded until the caller's
        // store.
        float const fullSpeed = Behavior_GetSpeed(
            WatchedObject(watcher->watcher), 1.0f, thrustType);
        zoneSpeed = ((double)fullSpeed * blend) * blend;

        // DAT_0639e884 = 10.0f; unordered keeps the value.
        if (zoneSpeed < 10.0)
            zoneSpeed = 0.0;
    }

    // `!(a > b)` so NaN returns the zone speed, as retail does.
    return !(zoneSpeed > (double)ownerSpeed) ? zoneSpeed : (double)ownerSpeed;
}

// FUN_062c2d90.
void ProxWatcherNotifyZoneChange(ProximityWatcher* watcher, SystemManager* sysMgr, IBehaviorManager* behaviorMgr,
                                 Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(watcher->watcher);
    if (obj == nullptr)
        return;

    // Three recognised transitions between last tick's snapshot (+0x18) and this tick's
    // zones (+0x14); anything else returns without notifying.
    unsigned const saved = watcher->savedFlags18;
    unsigned const zoneFlags = watcher->zoneFlags;

    int code;
    if ((saved & PROX_ZONE_FAR) != 0 && (saved & PROX_ZONE_NEAR) == 0 && (zoneFlags & PROX_ZONE_NEAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_NEAR;
    else if ((saved & PROX_ZONE_FAR) == 0 && (zoneFlags & PROX_ZONE_FAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_FAR;
    else if ((saved & PROX_ZONE_FAR) != 0 && (zoneFlags & PROX_ZONE_FAR) == 0)
        code = pub::AI::CContentCallback::TETHER_EXIT_FAR;
    else
        return;

    unsigned const ownerID = sysMgr->m_SelfTarget.m_Iface->GetID();

    unsigned const watchedID = obj->GetID();

    // FUN_062d2a10.
    (void)behaviorMgr->NotifyTetherEvent(
        ownerID, watchedID, (pub::AI::CContentCallback::TetherStatusType)code, refPoint);
}

// ============================================================================
// FUN_062ebf50 -- ComputeFormationFollowerEnvelope. Translated from the raw listing; the
// Ghidra decompile is unusable here (MSVC reuses several frame slots). See
// common_gotobehavior.h for the call shape and the out-struct field table.
//
// x87 compares are written as plain `<` / `>`: false on NaN, the same branch retail takes.
//
// Retail constants (.rdata):
//   DAT_0639fe30 = 0x43960000 = 300.0f   non-cruise projection divisor
//   DAT_063a0608 = 0x447a0000 = 1000.0f  cruise projection divisor
//   DAT_063a0800 = 0xc1a00000 = -20.0f   "formation has any cohesion" gate
//   DAT_0639b21c = 0x41a00000 = 20.0f    squared-blend / tightness threshold
//   DAT_0639e6b8 = 0x3c23d70a = 0.01f    blend floor-to-zero epsilon
//   DAT_06399408 = 0x00000000 = 0.0f     the family's null-receiver fallback
//   DAT_0639df88 = 0x3fe0000000000000 = 0.5  (double) speed/angular floor
//   DAT_0639fa50 = 0x3fc999999999999a = 0.2  (double) wide-angle scale
//   DAT_063a07f8 = 0x3fefd70a3d70a3d7 = 0.99 (double) alignment threshold
// The three doubles are kept as double literals rather than float ones: retail
// really does widen the float operand and compare/multiply in the wider type,
// and 0.2 and 0.99 are not representable in float.
// ============================================================================

namespace
{
    // The SystemManager's Watcher (+0x08) target, `-8` downcast. Retail re-walks this chain at
    // all seven sites that need the owner, hence a function rather than a hoisted local.
    IObjRW* OwnerObjOf(SystemManager* sys)
    {
        return WatchedObject(sys->m_Watcher);
    }

    // Once-per-tick physical-bounds cache (latch +0x157a), inlined twice (062ec05c,
    // 062ec154). Retail sets the latch first and does not null-test the interface.
    void RefreshCachedPhysicalExtents(SystemManager* sys)
    {
        if (sys->m_SelfTarget.m_PosValid != 0)
            return;
        sys->m_SelfTarget.m_PosValid = 1;
        sys->m_SelfTarget.m_Iface
            ->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius, sys->m_SelfTarget.m_CachedPos);
    }
}

bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out)
{
    SystemManager* const sys = m_Owner;
    if (OwnerObjOf(sys) == nullptr)
        return false;

    // The one-argument is_cruise_active overload (+0x60), not the (bool&, bool&) one at +0x5c.
    bool cruise = false;
    OwnerObjOf(sys)->IsCruiseActive(cruise);

    // FLT_MAX sentinel for the per-follower minimum (an immediate store, not .rdata).
    float minFollowerAngularSpeed = 3.402823466e+38f; // 0x7f7fffff

    ThrustEquipType const thrustType = cruise ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float minFollowerSpeed =
        Behavior_GetSpeed(OwnerObjOf(sys), 1.0f, thrustType); // FUN_062e5af0

    // Four of the five out fields are written before the follower-count early-out, so a
    // `false` return still leaves this partial result for the caller.
    out->speed = minFollowerSpeed;
    out->throttle = 1.0f;
    out->angularThrottle = 1.0f;
    out->cruiseAllowed = 1;

    // 0x503 is the "is a CShip" mask. Retail calls CShip::get_formation_followers
    // non-virtually even when the mask misses (this == 0, a fault at 062b4ac0; 062ec04d); the
    // port counts no followers for a non-ship owner.
    CObject const* const obj = OwnerObjOf(sys)->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    // The receiver's embedded 32-entry scratch array (+0x1c..+0x9c).
    IObjRW** const followers = m_FollowerScratch;
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, 0x20) : 0;

    // Retail's `TEST; JBE` rejects only an exactly-zero count, hence unsigned.
    if (count == 0)
        return false;

    RefreshCachedPhysicalExtents(sys);

    // Retail calls get_transform once and reads through the pointer for the whole loop.
    IObjInspect const* const ext = sys->m_SelfTarget.m_Iface;
    Transform const* const hoistedXform = &ext->GetTransform();

    Vector ownerFacing = { 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&ownerFacing, OwnerObjOf(sys));

    float maxProjection = -10000.0f;
    float maxDistance = -10000.0f;
    float minAlignCos = 1.0f;

    for (unsigned index = 0; index < count; ++index)
    {
        IObjRW* const follower = followers[index];
        if (follower == nullptr)
            continue;

        // Running minimum seeded from the owner's own speed.
        float const followerSpeed = follower->GetSpeed(1.0f, thrustType);
        if (followerSpeed < minFollowerSpeed)
            minFollowerSpeed = followerSpeed;

        // Called directly rather than through FUN_062e5b20 (no null case in the loop).
        float const followerAngularSpeed = follower->GetAngularSpeedXY(1.0f, 0.0f);
        if (followerAngularSpeed < minFollowerAngularSpeed)
            minFollowerAngularSpeed = followerAngularSpeed;

        // The follower's own station, in the leader's local frame.
        Vector formationOffset = { 0.0f, 0.0f, 0.0f };
        follower->GetFormationOffset(formationOffset);

        RefreshCachedPhysicalExtents(sys);

        // Retail passes the Transform where an Matrix is expected: rotate only.
        Vector rotatedOffset;
        Acquire3DMathEngine()->TransformMatrix(rotatedOffset, hoistedXform->rotation, formationOffset);

        Vector const desiredPos = { rotatedOffset.x + sys->m_SelfTarget.m_CachedPos.x,
                                    rotatedOffset.y + sys->m_SelfTarget.m_CachedPos.y,
                                    rotatedOffset.z + sys->m_SelfTarget.m_CachedPos.z };

        Vector followerPos = { 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&followerPos, follower);
        Vector const delta = { desiredPos.x - followerPos.x,
                               desiredPos.y - followerPos.y,
                               desiredPos.z - followerPos.z };

        // A second, fresh get_transform() call (the hoisted pointer is not reused here);
        // the owner's backward axis.
        Matrix const& r = ext->GetTransform().rotation;
        Vector const ownerBack = { -r.e[0][2], -r.e[1][2], -r.e[2][2] };

        // FUN_062e1680 / FUN_062e1630. VecNormalize3's port takes (Src, Out); retail pushes
        // (Out, Src).
        Vector deltaDir;
        VecNormalize3(&delta, &deltaDir);
        double const cosine = ClampedDot3(deltaDir, ownerBack);

        // The distance is stored rounded; the projection uses the unrounded one.
        double const distance = std::sqrt(((double)delta.z * delta.z +
                                           (double)delta.y * delta.y) +
                                          (double)delta.x * delta.x);
        float const distanceRounded = (float)distance;
        double const projection = cosine * distance;

        // Running maximum of the signed longitudinal offset (positive == the follower is
        // behind its station).
        if (projection > (double)maxProjection)
            maxProjection = (float)projection;

        if (distanceRounded > maxDistance)
            maxDistance = distanceRounded;

        // Running minimum of how well the formation is aligned (compared unrounded).
        Vector followerFacing;
        GetNegatedIfaceDirection(&followerFacing, follower);
        double const alignCos = ClampedDot3(ownerFacing, followerFacing);
        if (alignCos < (double)minAlignCos)
            minAlignCos = (float)alignCos;
    }

    // Retail computes the widest follower distance and never reads it.
    (void)maxDistance;

    // Uses the cruise flag sampled at the top, not re-queried.
    float const projectionDivisor = cruise ? 1000.0f : 300.0f; // DAT_063a0608 / DAT_0639fe30

    // <= -20.0f (or unordered): every follower is already well ahead of its station and
    // there is nothing for the leader to wait for.
    if (maxProjection > -20.0f)
    {
        // The blend stays on the x87 stack throughout.
        double blend = (double)maxProjection / projectionDivisor;
        // Squared only below 20.0f; at or above it the linear ratio is used as-is.
        if (maxProjection < 20.0f)
        {
            blend = blend * blend;
            if (blend < (double)0.01f)
                blend = 0.0;
        }

        // Speed - Blend*Speed, rounded, then floored at half the speed (rounded target
        // against the unrounded floor).
        float targetSpeed = (float)((double)minFollowerSpeed -
                                               blend * minFollowerSpeed);
        double const speedFloor = (double)minFollowerSpeed * 0.5;
        if ((double)targetSpeed < speedFloor)
            targetSpeed = (float)speedFloor;
        out->speed = targetSpeed;

        // FUN_062e5b70.
        out->throttle =
            Behavior_GetProjectedThrottle(OwnerObjOf(sys), targetSpeed, thrustType);

        // The first compare uses the unrounded angle, the second the rounded copy.
        double const angleExact = std::acos((double)minAlignCos);
        float const angle = (float)angleExact;

        // +0x9c / +0xa0; the ctor seeds them with 0.1f and 0.2f radians.
        float const narrowAngle = m_FormationNarrowAngle;
        float const wideAngle = m_FormationWideAngle;

        float angularTarget;
        if (angleExact < (double)narrowAngle)
        {
            // The FLT_MAX sentinel: the clamp below turns it into "no angular limit".
            angularTarget = 3.402823466e+38f;
        }
        else if (angle < wideAngle)
        {
            // Floored at half the minimum angular speed. With retail's 0.1/0.2 seeds the ramp
            // peaks at exactly that half, so the whole band collapses to the floor; other
            // seeds make the ramp live.
            angularTarget = (float)(
                ((double)wideAngle - angle) *
                ((double)minFollowerAngularSpeed / wideAngle));
            double const angularFloor = (double)minFollowerAngularSpeed * 0.5;
            if ((double)angularTarget < angularFloor)
                angularTarget = (float)angularFloor;
        }
        else
        {
            // DAT_0639fa50 = 0.2 (double).
            angularTarget = (float)((double)minFollowerAngularSpeed * 0.2);
        }

        // Clamp down to the slowest follower's turn rate.
        if (angularTarget > minFollowerAngularSpeed)
            angularTarget = minFollowerAngularSpeed;
        out->angularSpeed = angularTarget;

        // FUN_062e5ba0.
        out->angularThrottle = Behavior_GetProjectedAxisThrottleXY(OwnerObjOf(sys), angularTarget);
    }
    else
    {
        // Nothing to hold back for: the owner's own full speed and turn rate.
        out->speed = Behavior_GetSpeed(OwnerObjOf(sys), 1.0f, thrustType);
        out->throttle = 1.0f;
        // FUN_062e5b20 with both arguments 1.0f, unlike the in-loop (1.0f, 0.0f).
        out->angularSpeed = Behavior_GetAngularSpeedXY(OwnerObjOf(sys), 1.0f, 1.0f);
        out->angularThrottle = 1.0f;
    }

    // While cruising the flag keeps the 1 stored above. Otherwise it means "the formation
    // is tight"; NaN in either test writes 0.
    if (!cruise)
        out->cruiseAllowed = (maxProjection < 20.0f && (double)minAlignCos > 0.99) ? 1 : 0;

    return true;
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
    int result = 2;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
        result = (m_Disabled != 0) ? 3 : 1;
    else if (m_Disabled != 0)
        result = 3;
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
void CGotoBehavior::OnObjectLeftSystem(void* arg)
{
    unsigned int const leftID = (unsigned int)reinterpret_cast<uintptr_t>(arg);
    IObjRW* const dest = WatchedObject(m_Watcher310);
    if (dest != nullptr && dest->GetID() == leftID)
        m_Watcher310.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_Watcher370);
    if (prox != nullptr && prox->GetID() == leftID)
        m_Watcher370.Set(nullptr);
}

// Slot 24, LAB_062c6db0.
IObjRW const* CGotoBehavior::GetTarget()
{
    return WatchedObject(m_Watcher310);
}

// ============================================================================
// GotoBehavior::Update -- vtable slot 7, LAB_062fdb80 (jump table PTR_LAB_062fe658).
// Both `switch` statements dispatch on m_GotoKind (0 watch an object, 1 a point, 2 a spline).
// Clearance holds the FUN_062e4ea0 / FUN_062e4bb0 result in cases 1 / 0, then the
// FUN_062c2c70 speed cap in the tail.
// ============================================================================

namespace
{
    // The IObjRW behind a BaseWatcher; a raw value of 8 also counts as "nothing watched".
    IObjRW* GotoWatchedObject(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher);
    }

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
}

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
    int result = 3;
    owner->IsCruiseActive(ownerCruise);

    // PosValid refill (flag set before the call).
    if (elem->m_PosValid == 0)
    {
        elem->m_PosValid = 1;
        elem->m_Iface->GetPhysicalRadius(elem->m_CachedRadius, elem->m_CachedPos);
    }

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

            if (elem->m_PosValid == 0)
            {
                elem->m_PosValid = 1;
                elem->m_Iface->GetPhysicalRadius(elem->m_CachedRadius, elem->m_CachedPos);
            }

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
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 0);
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
        if (GotoWatchedObject(m_Watcher310) == nullptr)
        {
            // The watched object is gone. Retail disengages and reports twice.
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
            OnDisengage();
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 2);

            if (elem->m_Iface->IsPlayer())
                ObjAffectOf(m_OwnerContext)->Slot6C(3, 0);

            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
            m_Cruising = 0;
            OnDisengage();
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 2);
            m_UpdateResult = result;
            return result;
        }

        // For the player, a watched object moving faster than 5 m/s ends the goto
        // (DAT_063a227c = 25.0f).
        if (elem->m_Iface->IsPlayer())
        {
            Vector const velocity = GotoWatchedObject(m_Watcher310)->GetVelocity();
            if (LengthSquaredXyz(velocity) > 25.0)
            {
                ObjAffectOf(m_OwnerContext)->Slot6C(2, 0);
                m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
                m_Cruising = 0;
                OnDisengage();
                m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 2);
                m_UpdateResult = result;
                return result;
            }
        }

        Vector watchedPos;
        GetIfacePositionOrZero(&watchedPos, GotoWatchedObject(m_Watcher310));
        m_ActiveTargetPos = watchedPos;
        clearance = static_cast<float>(GetInterceptClearanceOfIface(elem, GotoWatchedObject(m_Watcher310)));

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
                m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 0);
                m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
                return BEHAVIOR_UPDATE_FINISHED;
            }
        }
        else
        {
            m_Move.SetWatchObject(GotoWatchedObject(m_Watcher310));
            m_Face.SetWatchObject(GotoWatchedObject(m_Watcher310));
        }
    }

    // The proximity watcher at +0x370.
    ProximityWatcher* const proxWatcher = reinterpret_cast<ProximityWatcher*>(&m_Watcher370);
    ProxWatcherRecomputeZoneFlags(proxWatcher, m_SysMgr, m_ActiveTargetPos);
    ProxWatcherNotifyZoneChange(proxWatcher, m_SysMgr, m_BehaviorMgr, m_ActiveTargetPos);

    if (m_GotoKind == GOTO_KIND_SPLINE)
    {
        // The lead point is the spline's end point (+0x330).
        m_ActiveTargetPos = m_Spline.m_P2;
        m_SplineMove.SetBankBlendCap(throttle);

        if (GotoWatchedObject(m_Watcher370) != nullptr)
        {
            // Clearance is reused for the speed cap.
            clearance = static_cast<float>(
                ProxWatcherComputeSpeedCap(proxWatcher, m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, m_MaxThrottle));
            if (Behavior_GetSpeed(owner, throttle, THRUST_EQUIP_ENGINE) > clearance)
                m_SplineMove.SetThrottleScale(clearance);
        }

        int const splineResult = m_SplineMove.Update(m_DeltaTime);
        if (splineResult == 0)
        {
            result = 1;
            m_UpdateResult = result;
            return result;
        }
        if (splineResult != 1)
        {
            result = 3;
        }
        else
        {
            // Done with the spline: keep going while the watcher still has an object outside
            // zone 2 and m_FlyThrough is clear.
            if (GotoWatchedObject(m_Watcher370) != nullptr && (m_ProxZoneFlags & PROX_ZONE_NEAR) == 0 && m_FlyThrough == 0)
            {
                result = 1;
                m_UpdateResult = result;
                return result;
            }
            result = 2;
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
        if (cruise != 0 && m_BehaviorMgr->m_Pathfind != nullptr)
            cruise = m_BehaviorMgr->m_Pathfind->IsCruiseUnobstructed() ? 1 : 0;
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
        if (GotoWatchedObject(m_Watcher370) != nullptr)
        {
            bool watchedCruise = false;
            GotoWatchedObject(m_Watcher370)->IsCruiseActive(watchedCruise);
            targetCruise = watchedCruise ? 1 : 0;
        }

        // Unless forced, a watched object that is not cruising and is not one of our formation
        // followers (FUN_062c2ab0, FUN_062ec520) cancels cruise.
        if (m_GotoCruise == 0 && GotoWatchedObject(m_Watcher370) != nullptr && targetCruise == 0)
        {
            if (!sys->m_FormationLeaders.IsIDAmongOwnerFormationFollowers(m_Watcher370.GetWatchedID()))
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
        if (GotoWatchedObject(m_Watcher370) != nullptr)
        {
            clearance = static_cast<float>(ProxWatcherComputeSpeedCap(
                proxWatcher, m_OwnerContext, m_SysMgr, m_Cruising != 0 ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE, m_MaxThrottle));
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

        // Jump table PTR_LAB_062fe658; an index above 3 keeps Result 3.
        if (index == 0)
        {
            result = 1;
            m_UpdateResult = result;
            return result;
        }
        if (index == 1)
        {
            // The face counts as done while m_WaitForFace is clear. The player keeps going when
            // neither cruise nor the face is pending.
            bool faceDone = (faceResult == 1);
            if (m_WaitForFace == 0)
                faceDone = true;
            if (owner->IsPlayer() && cruise == 0 && !faceDone)
            {
                result = 1;
                m_UpdateResult = result;
                return result;
            }

            // Same keep-going test as the spline arm.
            if (GotoWatchedObject(m_Watcher370) != nullptr && (m_ProxZoneFlags & PROX_ZONE_NEAR) == 0 && m_FlyThrough == 0)
            {
                result = 1;
                m_UpdateResult = result;
                return result;
            }
            result = 2;
        }
        else if (index <= 3)
        {
            result = 3;
        }
    }

    // LAB_062fe5ea: finish and report to the manager.
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_Cruising = 0;
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    if (result == 2)
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 0);
    else
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, 2);
    m_UpdateResult = result;
    return result;
}

// Slot 10, LAB_062fe670: apply a pub::AI::DirectiveGotoOp.
bool CGotoBehavior::OnApplyDirective(void* directiveOp)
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
        m_Watcher310.Set(dest != nullptr ? static_cast<CWatchable const*>(dest) : nullptr);
        m_Move.SetRange3c(m_ArrivalRange);
        IObjRW* const watched = WatchedObject(m_Watcher310);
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
        // The spline's control points come from op+0x38/+0x20/+0x2c/+0x44, in that order.
        m_Spline.m_P0 = *reinterpret_cast<Vector const*>(&op.m_SplineP0X);
        m_Spline.m_P1 = *reinterpret_cast<Vector const*>(&op.m_SplineP1X);
        m_Spline.m_P2 = *reinterpret_cast<Vector const*>(&op.m_SplineP2X);
        m_Spline.m_P3 = *reinterpret_cast<Vector const*>(&op.m_SplineP3X);
        m_Spline.CalculateArclength();
        m_SplineMove.SetSpline(&m_Spline);                              // FUN_062da380
        m_SplineMove.SetWideMode(op.m_GotoCruise);                        // FUN_062da410 (raw byte)
        m_ActiveTargetPos = m_Spline.m_P2;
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
    ProxWatcherInit(reinterpret_cast<ProximityWatcher*>(&m_Watcher370), m_SysMgr, proxTarget,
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

// Retail's clamp to [-1, 1] (062fea1a, again for +0x2dc): NaN becomes -1.0f.
static float GotoClampUnit(float value)
{
    if (!(value > -1.0f))
        return -1.0f;
    if (!(value < 1.0f))
        return 1.0f;
    return value;
}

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

