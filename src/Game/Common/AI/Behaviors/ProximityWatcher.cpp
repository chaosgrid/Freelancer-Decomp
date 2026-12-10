// ProximityWatcher's members: arming the watcher, the per-tick zone flags, the speed cap and
// the tether notification on a zone change. Declared in ProximityWatcher.h.
//
// Retail: Common.dll.

#include "ProximityWatcher.h"
#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"
#include "AI/Behavior.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// ============================================================================
// The near/far thresholds are multiplied by CruiseSpeedRatio exactly while the watched object
// reports cruise engaged. The compare polarity below (which way NaN goes) is the original's.
// ============================================================================

// Only caller is CGotoBehavior::OnApplyDirective.
// Retail: 0x062c29f0
void ProximityWatcher::Init(SystemManager* sysMgr, void* target, float nearValue, float farValue,
                            float cruiseRatio)
{
    BaseWatcher* const w = &TargetWatcher;
    NearDistance = nearValue;
    FarDistance = farValue;
    IObjRW* const targetObj = static_cast<IObjRW*>(target);
    w->Set(targetObj != nullptr ? static_cast<CWatchable const*>(targetObj) : nullptr);
    ZoneFlags = 0;
    PrevZoneFlags = 0;
    IObjRW* const watched = WatchedObject(*w);
    if (watched == nullptr)
        return;
    float* const ratio = &CruiseSpeedRatio;
    // Compared with 0.0 as a double; NaN takes the speed quotient.
    if (cruiseRatio > 0.0)
    {
        *ratio = cruiseRatio;
    }
    else
    {
        // Own cruise speed (stored to float) over the watched object's engine speed; the
        // quotient is stored to float.
        IObjRW* const self = sysMgr->OwnerObject();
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

// Retail: 0x062c2af0
void ProximityWatcher::RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    // Snapshot last tick's zones; the hysteresis bands below OR it back in.
    PrevZoneFlags = ZoneFlags;

    Vector const& pos = obj->GetPosition();
    float const dx = pos.x - refPoint.x;
    float const dy = pos.y - refPoint.y;
    float const dz = pos.z - refPoint.z;

    AITarget* const steerElem = &sysMgr->SelfTarget;
    // The unrounded double return.
    double const radialClearance = GetSignedRadialClearanceToPoint(steerElem, refPoint);

    // (z*z + x*x) + y*y of the float differences, square-rooted unrounded; unordered
    // leaves bit 1 clear.
    ZoneFlags = 0;
    double const distance = std::sqrt(((double)dz * dz + (double)dx * dx) +
                                      (double)dy * dy);
    if (radialClearance > distance)
        ZoneFlags = PROX_ZONE_OVERLAP;

    // As in the original, the watcher is re-read before each of the next two calls and
    // null-tested before neither.
    IObjRW* const clearanceObj = WatchedObject(TargetWatcher);
    // Rounded to float.
    float const interceptClearance = (float)GetInterceptClearanceOfIface(steerElem, clearanceObj);

    IObjRW* const cruiseObj = WatchedObject(TargetWatcher);
    bool cruiseActive = false;
    cruiseObj->IsCruiseActive(cruiseActive);

    // The limits stay unrounded (x87) for each compare.
    float const cruiseScale = CruiseSpeedRatio;
    double const nearLimit = cruiseActive
        ? (double)NearDistance * cruiseScale
        : (double)NearDistance;
    double const farLimit = cruiseActive
        ? (double)FarDistance * cruiseScale
        : (double)FarDistance;

    // The half-width of the hysteresis band around each limit.
    double const hysteresisBand = 50.0;
    double const clearance = interceptClearance;

    // Greater or unordered skips each test. Inside the band the previous tick's zone bits
    // are OR'd back in.
    if (clearance <= nearLimit - hysteresisBand)
        ZoneFlags |= PROX_ZONE_NEAR;
    else if (clearance <= nearLimit + hysteresisBand)
        ZoneFlags |= PrevZoneFlags;

    // Same on the far limit, but it returns right after setting PROX_ZONE_FAR, as in the
    // original.
    if (clearance <= farLimit - hysteresisBand)
    {
        ZoneFlags |= PROX_ZONE_FAR;
        return;
    }
    if (clearance <= farLimit + hysteresisBand)
        ZoneFlags |= PrevZoneFlags;
}

// Retail: 0x062c2c70
double ProximityWatcher::ComputeSpeedCap(IObjRW* ownerContext, SystemManager* sysMgr, int selector,
                                         float selectorValue)
{
    IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return 0.0f;

    ThrustEquipType const thrustType = (ThrustEquipType)selector;

    // The value argument is selectorValue only for selector 1, else 1.0f; the selector is
    // passed on unchanged.
    float const queryValue = (selector == 1) ? selectorValue : 1.0f;
    float const ownerSpeed =
        Behavior_GetSpeed(ownerContext, queryValue, thrustType);

    unsigned const flags = ZoneFlags;
    double zoneSpeed;
    if ((flags & (PROX_ZONE_OVERLAP | PROX_ZONE_NEAR)) != 0)
    {
        // The original has two arms here (one re-reads the watcher, one passes a null
        // receiver); they give the same result, since Behavior_GetSpeed returns 0.0f on null.
        zoneSpeed = Behavior_GetSpeed(
            WatchedObject(TargetWatcher), 1.0f, thrustType);
    }
    else if ((flags & PROX_ZONE_FAR) == 0)
    {
        zoneSpeed = 0.0f;
    }
    else
    {
        // Linear blend of the clearance across the two thresholds, unscaled here (unlike
        // RecomputeZoneFlags, which cruise-scales them). Only blend is rounded.
        float const nearThreshold = NearDistance;
        float const farThreshold = FarDistance;
        AITarget* const steerElem = &sysMgr->SelfTarget;
        double const clearance = GetInterceptClearanceOfIface(steerElem, obj);
        float const blend = (float)(
            1.0 - ((clearance - nearThreshold) / ((double)farThreshold - nearThreshold)));

        // Multiplied by blend twice (a square), as in the original; unrounded until the
        // caller's store.
        float const fullSpeed = Behavior_GetSpeed(
            WatchedObject(TargetWatcher), 1.0f, thrustType);
        zoneSpeed = ((double)fullSpeed * blend) * blend;

        // Unordered keeps the value.
        if (zoneSpeed < 10.0)
            zoneSpeed = 0.0;
    }

    // `!(a > b)` so NaN returns the zone speed, as in the original.
    return !(zoneSpeed > (double)ownerSpeed) ? zoneSpeed : (double)ownerSpeed;
}

// Retail: 0x062c2d90
void ProximityWatcher::NotifyZoneChange(SystemManager* sysMgr, IBehaviorManager* behaviorMgr,
                                        Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(TargetWatcher);
    if (obj == nullptr)
        return;

    // Three recognised transitions between last tick's snapshot (PrevZoneFlags) and this
    // tick's zones (ZoneFlags); anything else returns without notifying.
    unsigned const saved = PrevZoneFlags;
    unsigned const current = ZoneFlags;

    int code;
    if ((saved & PROX_ZONE_FAR) != 0 && (saved & PROX_ZONE_NEAR) == 0 && (current & PROX_ZONE_NEAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_NEAR;
    else if ((saved & PROX_ZONE_FAR) == 0 && (current & PROX_ZONE_FAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_FAR;
    else if ((saved & PROX_ZONE_FAR) != 0 && (current & PROX_ZONE_FAR) == 0)
        code = pub::AI::CContentCallback::TETHER_EXIT_FAR;
    else
        return;

    unsigned const ownerID = sysMgr->SelfTarget.Iface->GetID();

    unsigned const watchedID = obj->GetID();

    (void)behaviorMgr->NotifyTetherEvent(
        ownerID, watchedID, (pub::AI::CContentCallback::TetherStatusType)code, refPoint);
}
