// ProximityWatcher, the proximity watcher CGotoBehavior and CDockBehavior embed, and
// ProxWatcherZone, the zone flags it computes. Implemented in ProximityWatcher.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Common/Watchable.h"

#include <cstddef>

class SystemManager;
struct IObjRW;
class IBehaviorManager;
class Vector;

// A BaseWatcher followed by two distances, a speed ratio and two flag words. The near/far
// thresholds are multiplied by CruiseSpeedRatio exactly while the watched object reports
// IObjInspect::IsCruiseActive.
struct ProximityWatcher
{
    BaseWatcher TargetWatcher;    // +0x00
    float NearDistance;     // +0x08 near threshold. The original constructor zeroes it.
    float FarDistance;      // +0x0c far threshold. The original constructor zeroes it.
    float CruiseSpeedRatio; // +0x10 cruise multiplier. The original constructor leaves it unset.
    unsigned ZoneFlags;     // +0x14 ProxWatcherZone bits, recomputed by RecomputeZoneFlags
    unsigned PrevZoneFlags;  // +0x18 previous-tick snapshot of ZoneFlags

    // Default construction builds only the watcher (CDockBehavior sets the distances itself).
    // AllZero is CGotoBehavior's: the watcher and the two distances, as the original
    // constructor does, and the three tail fields, which the original leaves unset; here they
    // start at zero (see CGotoBehavior's constructor).
    struct AllZero
    {
    };
    ProximityWatcher() = default;
    explicit ProximityWatcher(AllZero)
        : TargetWatcher(), NearDistance(0.0f), FarDistance(0.0f), CruiseSpeedRatio(0.0f),
          ZoneFlags(0), PrevZoneFlags(0)
    {
    }

    // Re-arms the watcher: NearDistance = nearValue, FarDistance = farValue, watch target
    // (deduplicated), clear ZoneFlags/PrevZoneFlags; then, when something is watched,
    // CruiseSpeedRatio = cruiseRatio if it is > 0.0, else the own ship's GetSpeed(1.0f,
    // cruise) / the target's GetSpeed(1.0f, engine), clamped up to 1.0f. sysMgr names the own
    // ship. CGotoBehavior::OnApplyDirective calls it; CDockBehavior::OnApplyDirective inlines
    // the same sequence.
    void Init(SystemManager* sysMgr, void* target, float nearValue, float farValue, float cruiseRatio);

    // Recomputes ZoneFlags for this tick. Of sysMgr only SelfTarget is used, the AI steering
    // element AISteerInternal.h's GetSignedRadialClearanceToPoint /
    // GetInterceptClearanceOfIface operate on. refPoint is the world point the zones are
    // measured against (CGotoBehavior passes its m_ActiveTargetPos).
    void RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint);

    // Returns a speed cap: the lesser of the zone-derived speed and the owner's own
    // IObjInspect::GetSpeed(selectorValue or 1.0f, selector). ownerContext is the behavior's
    // m_OwnerContext, sysMgr its m_SysMgr. Returns 0.0f when nothing is watched. The result
    // stays unrounded (CDockBehavior::AdvancePreamble compares it directly), hence double.
    double ComputeSpeedCap(IObjRW* ownerContext, SystemManager* sysMgr, int selector, float selectorValue);

    // Compares this tick's ZoneFlags against the PrevZoneFlags snapshot and, on one of three
    // recognised transitions, raises TETHER_ENTER_NEAR, TETHER_ENTER_FAR or TETHER_EXIT_FAR
    // through IBehaviorManager::NotifyTetherEvent. Does nothing otherwise.
    void NotifyZoneChange(SystemManager* sysMgr, IBehaviorManager* behaviorMgr, Vector const& refPoint);

private:
    struct LayoutCheck;
};
struct ProximityWatcher::LayoutCheck
{
    static_assert(offsetof(ProximityWatcher, NearDistance) == 0x08, "FProximityWatcher::NearDistance offset");
    static_assert(offsetof(ProximityWatcher, FarDistance) == 0x0c, "FProximityWatcher::FarDistance offset");
    static_assert(offsetof(ProximityWatcher, CruiseSpeedRatio) == 0x10, "FProximityWatcher::CruiseSpeedRatio offset");
    static_assert(offsetof(ProximityWatcher, ZoneFlags) == 0x14, "FProximityWatcher::ZoneFlags offset");
    static_assert(offsetof(ProximityWatcher, PrevZoneFlags) == 0x18, "FProximityWatcher::SavedFlags18 offset");
};
static_assert(sizeof(ProximityWatcher) == 0x1c, "FProximityWatcher size");

// The proximity watcher's zone flags (ProximityWatcher::ZoneFlags; PrevZoneFlags holds last
// tick's copy), set by ProximityWatcher::RecomputeZoneFlags.
enum ProxWatcherZone
{
    PROX_ZONE_OVERLAP = 0x1,   // the intercept clearance of the reference point exceeds its distance to the watched object
    PROX_ZONE_NEAR = 0x2,      // intercept clearance within the near limit (minus the 50.0f hysteresis band)
    PROX_ZONE_FAR = 0x4,       // intercept clearance within the far limit; entry / exit raise TETHER_ENTER_FAR / TETHER_EXIT_FAR
};
