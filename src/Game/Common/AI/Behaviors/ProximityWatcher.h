// ProximityWatcher, the 0x1c-byte proximity watcher the Goto and Dock behaviors embed
// (GotoBehavior+0x370, DockBehavior+0x450), and ProxWatcherZone, the zone flags it computes.
// Implemented in ProximityWatcher.cpp.
//
// Retail: Common.dll (062c29b0..062c2d90).

#pragma once

#include "Common/Watchable.h"     // BaseWatcher

#include <cstddef>

class SystemManager;
struct IObjRW;
class IBehaviorManager;
class Vector;

// The 0x1c-byte proximity watcher that FUN_062c29b0 builds and FUN_062c29f0 / FUN_062c2af0 /
// FUN_062c2c70 / FUN_062c2d90 operate on (ECX = GotoBehavior+0x370, DockBehavior+0x450). A
// BaseWatcher (ctor zeroes it, dtor clears it) followed by two distances, a speed ratio and
// two flag dwords. The near/far thresholds are multiplied by CruiseSpeedRatio exactly while
// the watched object reports IObjInspect::is_cruise_active.
struct ProximityWatcher
{
private:
    BaseWatcher m_Watcher;    // +0x00 (Watchable* + chain link)
public:
    float NearDistance;     // +0x08 near threshold. Ctor zeroes as a raw dword.
    float FarDistance;      // +0x0c far threshold. Ctor zeroes as a raw dword.
    float CruiseSpeedRatio; // +0x10 cruise multiplier. Not ctor-zeroed.
    unsigned ZoneFlags;     // +0x14 ProxWatcherZone bits, recomputed by ProximityWatcher::RecomputeZoneFlags (FUN_062c2af0)
    unsigned PrevZoneFlags;  // +0x18 previous-tick snapshot of ZoneFlags

    // Default construction builds only the watcher (DockBehavior sets the distances itself).
    // AllZero is CGotoBehavior's: the watcher and the two distances, as FUN_062c29b0 does, and
    // the three tail fields, which the port zeroes too (see CGotoBehavior's constructor).
    struct AllZero
    {
    };
    ProximityWatcher() = default;
    explicit ProximityWatcher(AllZero)
        : m_Watcher(), NearDistance(0.0f), FarDistance(0.0f), CruiseSpeedRatio(0.0f),
          ZoneFlags(0), PrevZoneFlags(0)
    {
    }

    // FUN_062c29f0 (RET 0x14). Re-arms the watcher:
    // +0x08 = Near, +0x0c = Far, watch Target (Target+8, deduplicated), clear +0x14/+0x18; then,
    // when something is watched, +0x10 = CruiseRatio if it is > 0.0, else own ship's
    // get_speed(1.0f, cruise) / Target's get_speed(1.0f, engine), clamped up to 1.0f.
    // `sysMgr` is the SystemManager whose +0x08 Watcher names the own ship. GotoBehavior's
    // OnApplyDirective calls it; DockBehavior::OnApplyDirective inlines the same sequence.
    void Init(SystemManager* sysMgr, void* target, float nearValue, float farValue, float cruiseRatio);

    // FUN_062c2af0. Recomputes the +0x14 zone flags for this tick. `sysMgr` is the Behavior
    // family's SysMgr; retail only ever uses `SysMgr + 0x14FC`, the AI steering element
    // AISteerInternal.h's GetSignedRadialClearanceToPoint / GetInterceptClearanceOfIface operate
    // on. `refPoint` is the world point the zones are measured against (GotoBehavior passes
    // its m_ActiveTargetPos).
    void RecomputeZoneFlags(SystemManager* sysMgr, Vector const& refPoint);

    // FUN_062c2c70. Returns a speed cap: the lesser of the zone-derived speed and the owner's
    // own IObjInspect::get_speed(SelectorValue-or-1.0f, Selector). `ownerContext` is the
    // Behavior family's OwnerContext, `sysMgr` its SysMgr. Retail returns 0.0f when nothing is
    // watched. The result is left unrounded in ST0 (DockBehavior::AdvancePreamble FCOMPs it
    // directly at .text:062c489d), hence double.
    double ComputeSpeedCap(IObjRW* ownerContext, SystemManager* sysMgr, int selector, float selectorValue);

    // FUN_062c2d90. Compares this tick's +0x14 flags against the +0x18 snapshot and, on one of
    // three recognised transitions, raises notification code 1/2/3 through the behavior
    // manager's own dispatcher (FUN_062d2a10). Does nothing otherwise.
    void NotifyZoneChange(SystemManager* sysMgr, IBehaviorManager* behaviorMgr, Vector const& refPoint);

    BaseWatcher const& GetWatcher() const { return m_Watcher; }
    BaseWatcher& GetWatcher() { return m_Watcher; }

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

// The proximity watcher's zone flags (struct +0x14, ProximityWatcher::ZoneFlags; +0x18 holds
// last tick's copy), set by ProximityWatcher::RecomputeZoneFlags (FUN_062c2af0).
enum ProxWatcherZone
{
    PROX_ZONE_OVERLAP = 0x1,   // the intercept clearance of the reference point exceeds its distance to the watched object
    PROX_ZONE_NEAR = 0x2,      // intercept clearance within the near limit (minus the 50.0f hysteresis band)
    PROX_ZONE_FAR = 0x4,       // intercept clearance within the far limit; its entry / exit raise tether events 2 / 3
};
