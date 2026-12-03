// ProximityWatcher's members: arming the watcher, the per-tick zone flags, the speed cap and
// the tether notification on a zone change. Declared in ProximityWatcher.h.
//
// Retail: Common.dll (062c29f0..062c2d90).

#include "AI/Behaviors/ProximityWatcher.h"
#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"
#include "AI/Behavior.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// ============================================================================
// The shared 0x1c-byte proximity-watcher struct (+0x00 BaseWatcher, +0x08 near, +0x0c far,
// +0x10 cruise multiplier, +0x14 zone flags, +0x18 saved flags). The near/far thresholds
// are multiplied by +0x10 exactly while the watched object reports cruise engaged.
// FPU compare polarity below comes from the raw listing, not the decompilation.
// ============================================================================

// FUN_062c29f0. Only caller is GotoBehavior::OnApplyDirective.
void ProximityWatcher::Init(SystemManager* sysMgr, void* target, float nearValue, float farValue,
                            float cruiseRatio)
{
    BaseWatcher* const w = &m_Watcher;
    m_NearDistance = nearValue;
    m_FarDistance = farValue;
    IObjRW* const targetObj = static_cast<IObjRW*>(target);
    w->Set(targetObj != nullptr ? static_cast<CWatchable const*>(targetObj) : nullptr);
    m_ZoneFlags = 0;
    m_SavedFlags18 = 0;
    IObjRW* const watched = WatchedObject(*w);
    if (watched == nullptr)
        return;
    float* const ratio = &m_CruiseSpeedRatio;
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
void ProximityWatcher::RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(m_Watcher);
    if (obj == nullptr)
        return;

    // Snapshot last tick's zones; the hysteresis bands below OR it back in.
    m_SavedFlags18 = m_ZoneFlags;

    Vector const& pos = obj->GetPosition();
    float const dx = pos.x - refPoint.x;
    float const dy = pos.y - refPoint.y;
    float const dz = pos.z - refPoint.z;

    AITarget* const steerElem = &sysMgr->m_SelfTarget;
    // Unrounded ST0 return.
    double const radialClearance = GetSignedRadialClearanceToPoint(steerElem, refPoint); // FUN_062e4ea0

    // (z*z + x*x) + y*y of the float differences, square-rooted unrounded; unordered
    // leaves bit 1 clear.
    m_ZoneFlags = 0;
    double const distance = std::sqrt(((double)dz * dz + (double)dx * dx) +
                                      (double)dy * dy);
    if (radialClearance > distance)
        m_ZoneFlags = PROX_ZONE_OVERLAP;

    // Retail re-reads the watcher before each of the next two calls and re-guards neither.
    IObjRW* const clearanceObj = WatchedObject(m_Watcher);
    // Rounded to float (stored into the RefPoint argument's home slot).
    float const interceptClearance = (float)GetInterceptClearanceOfIface(steerElem, clearanceObj); // FUN_062e4bb0

    IObjRW* const cruiseObj = WatchedObject(m_Watcher);
    bool cruiseActive = false;
    cruiseObj->IsCruiseActive(cruiseActive);

    // The limits are re-derived on the x87 stack for each compare and never stored.
    float const cruiseScale = m_CruiseSpeedRatio;
    double const nearLimit = cruiseActive
        ? (double)m_NearDistance * cruiseScale
        : (double)m_NearDistance;
    double const farLimit = cruiseActive
        ? (double)m_FarDistance * cruiseScale
        : (double)m_FarDistance;

    // DAT_0639e6d4 = 50.0f, the half-width of the hysteresis band around each limit.
    double const hysteresisBand = 50.0;
    double const clearance = interceptClearance;

    // Greater or unordered skips each test. Inside the band the previous tick's zone bits
    // are OR'd back in.
    if (clearance <= nearLimit - hysteresisBand)
        m_ZoneFlags |= PROX_ZONE_NEAR;
    else if (clearance <= nearLimit + hysteresisBand)
        m_ZoneFlags |= m_SavedFlags18;

    // Same on the far limit, but retail returns right after setting bit 0x4.
    if (clearance <= farLimit - hysteresisBand)
    {
        m_ZoneFlags |= PROX_ZONE_FAR;
        return;
    }
    if (clearance <= farLimit + hysteresisBand)
        m_ZoneFlags |= m_SavedFlags18;
}

// FUN_062c2c70.
double ProximityWatcher::ComputeSpeedCap(IObjRW* ownerContext, SystemManager* sysMgr, int selector,
                                         float selectorValue)
{
    IObjRW* const obj = WatchedObject(m_Watcher);
    if (obj == nullptr)
        return 0.0f;

    ThrustEquipType const thrustType = (ThrustEquipType)selector;

    // The value argument is SelectorValue only for Selector 1, else 1.0f; the selector is
    // passed on unchanged.
    float const queryValue = (selector == 1) ? selectorValue : 1.0f;
    float const ownerSpeed =
        Behavior_GetSpeed(ownerContext, queryValue, thrustType); // FUN_062e5af0

    unsigned const flags = m_ZoneFlags;
    double zoneSpeed;
    if ((flags & (PROX_ZONE_OVERLAP | PROX_ZONE_NEAR)) != 0)
    {
        // Retail has two identical arms (one re-reads the watcher, one passes a null
        // receiver); collapsed, since Behavior_GetSpeed returns 0.0f on null.
        zoneSpeed = Behavior_GetSpeed(
            WatchedObject(m_Watcher), 1.0f, thrustType);
    }
    else if ((flags & PROX_ZONE_FAR) == 0)
    {
        zoneSpeed = 0.0f;
    }
    else
    {
        // Linear blend of the clearance across the two thresholds, unscaled here (unlike
        // RecomputeZoneFlags, which cruise-scales them). Only Blend is rounded.
        float const nearThreshold = m_NearDistance;
        float const farThreshold = m_FarDistance;
        AITarget* const steerElem = &sysMgr->m_SelfTarget;
        double const clearance = GetInterceptClearanceOfIface(steerElem, obj); // FUN_062e4bb0
        float const blend = (float)(
            1.0 - ((clearance - nearThreshold) / ((double)farThreshold - nearThreshold))); // DAT_0639a1d0 = 1.0f

        // Retail really multiplies by Blend twice (a square), unrounded until the caller's
        // store.
        float const fullSpeed = Behavior_GetSpeed(
            WatchedObject(m_Watcher), 1.0f, thrustType);
        zoneSpeed = ((double)fullSpeed * blend) * blend;

        // DAT_0639e884 = 10.0f; unordered keeps the value.
        if (zoneSpeed < 10.0)
            zoneSpeed = 0.0;
    }

    // `!(a > b)` so NaN returns the zone speed, as retail does.
    return !(zoneSpeed > (double)ownerSpeed) ? zoneSpeed : (double)ownerSpeed;
}

// FUN_062c2d90.
void ProximityWatcher::NotifyZoneChange(SystemManager* sysMgr, IBehaviorManager* behaviorMgr,
                                        Vector const& refPoint)
{
    IObjRW* const obj = WatchedObject(m_Watcher);
    if (obj == nullptr)
        return;

    // Three recognised transitions between last tick's snapshot (+0x18) and this tick's
    // zones (+0x14); anything else returns without notifying.
    unsigned const saved = m_SavedFlags18;
    unsigned const current = m_ZoneFlags;

    int code;
    if ((saved & PROX_ZONE_FAR) != 0 && (saved & PROX_ZONE_NEAR) == 0 && (current & PROX_ZONE_NEAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_NEAR;
    else if ((saved & PROX_ZONE_FAR) == 0 && (current & PROX_ZONE_FAR) != 0)
        code = pub::AI::CContentCallback::TETHER_ENTER_FAR;
    else if ((saved & PROX_ZONE_FAR) != 0 && (current & PROX_ZONE_FAR) == 0)
        code = pub::AI::CContentCallback::TETHER_EXIT_FAR;
    else
        return;

    unsigned const ownerID = sysMgr->m_SelfTarget.m_Iface->GetID();

    unsigned const watchedID = obj->GetID();

    // FUN_062d2a10.
    (void)behaviorMgr->NotifyTetherEvent(
        ownerID, watchedID, (pub::AI::CContentCallback::TetherStatusType)code, refPoint);
}
