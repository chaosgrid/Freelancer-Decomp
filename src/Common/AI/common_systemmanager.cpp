// SystemManager, the per-ship AI system block behind IBehaviorManager::Sys: construction,
// SystemManager::Init, the per-tick SystemManager::Update, and the helpers and personality hook
// the AI parts use.
//
// The timer table, gun groups, RepairManager and ThrustManager it holds are in
// common_sysmgr_*.cpp, common_repairmanager.cpp and common_thrustmanager.cpp. The class is
// declared in common_systemmanager.h.
//
// Retail: Common.dll, class SystemManager.

#include "common_systemmanager.h"
#include "AI/common_systemmanager_internal.h" // CmnSysMgr:: -- IsWatcherLive / WatchedObject
#include "common_aisteer.h"   // SustainedThresholdTimer, RefreshWeaponFireControlConfig
#include "AI/common_behavior.h"
#include "common_misc.h"      // SUBOBJ_ID_NONE
#include "common_iface.h"     // IBehaviorManager::Pathfind, IObjInspect, ObjRwFromWatchable
#include "common_pathfind.h"  // PathfindManager::IsCruiseUnobstructed (FUN_062de160)
#include "AI/common_aitargetlist.h" // ClearAITargetVector, SystemManagerTimerTable::BuildAITargetList (ScanGunGroupTargets)
#include "common_cobject.h"    // CEqObj::m_EquipManager / get_behavior_interface (ScanGunGroupTargets)
#include "common_cequip.h"     // CELauncher::cast / GetBarrelPosWS (ScanGunGroupTargets)
#include "common_cobjdb.h"     // IObjDB::FindByID (SystemManagerTimerTable::AppendTimerListEntry)
#include "dacom.h"             // DACOM_API

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

using CmnSysMgr::IsWatcherLive;

// ============================================================================
// SystemManager
// ============================================================================
SystemManager::SystemManager()
    : m_OwnerObjectID(0)
    , m_Owner(nullptr)
    , m_Watcher()
    , m_ObjectDB(nullptr)
    , m_LeaderParamsBorrowed(0)
    , m_TractorOwner(nullptr)
    , m_TractorTargetWatcher()
    , m_TractorEquipID(SUBOBJ_ID_NONE)
    , m_Repair()
    , m_PersonalityData()
{
    // FUN_062e6260. Retail order: Watcher zeroed, Thrust.Owner = 0, Timers (FUN_062e6af0),
    // m_GunGroups (FUN_062e9330), m_FormationLeaders (FUN_062ebbc0), Targeting
    // (FUN_062ed570), the +0x1498 tractor record's watcher and id, the RepairManager,
    // m_SelfTarget's guards and interface pointers, Personality, then Owner/m_ObjectDB/m_LeaderParamsBorrowed
    // zeroed last. Owner gets its real value from SystemManager::Init (FUN_062e6490), called by
    // IBehaviorManager's ctor right after this one.
    //
    // Deviation (determinism only): m_OwnerObjectID, Pad15, the rest of the ThrustManager after its
    // Owner (InitThrustManager fills it), m_TractorOwner, RepairManager::Owner/CheckTimer and
    // m_SelfTarget's cached slices are not written by retail's ctor; zeroed here.
    std::memset(Pad15, 0, sizeof(Pad15));
    std::memset(&m_Thrust, 0, sizeof(m_Thrust));

    m_Timers.Construct();
    m_GunGroups.Construct();
    // m_FormationLeaders (+0x1364) and Targeting (+0x142C) are built as member
    // initializers.

    std::memset(Pad14A6, 0, sizeof(Pad14A6));

    // Retail writes only m_SelfTarget's four guards and two interface pointers.
    std::memset(&m_SelfTarget, 0, sizeof(m_SelfTarget));
}

// Retail has no out-of-line SystemManager destructor: FUN_062d2530 (IBehaviorManager's dtor)
// inlines it, and then frees the block. Thrust, m_GunGroups' arrays, TargetManager, the
// RepairManager and Personality have no destructor work in retail.
//
// The sub-objects with destructor work are RAII members (retail's ctor unwind funclets call
// their out-of-line destructors FUN_062d2700 / FUN_062d27d0), so they unwind in reverse
// declaration order, which is retail's inlined order: m_TractorTargetWatcher, the +0x1364 record
// (+0x14 then +0x0C), m_GunGroups' target watcher (Sys+0x134), Timers, Watcher.
SystemManager::~SystemManager()
{
}

// FUN_062d27d0: the member destructors of m_FollowLeaderWatcher (+0x14) then
// m_FormationLeaderWatcher (+0x0C).
FormationLeaderState::~FormationLeaderState()
{
}

// FUN_062e6990, thiscall on the SystemManager, RET 4: drops either leader watcher
// (Sys+0x1370 / +0x1378) that watches TargetId.
void SystemManager::ClearFormationLeaderWatcherIfTarget(int targetID)
{
    BaseWatcher* const watchers[2] =
    {
        &m_FormationLeaders.m_FormationLeaderWatcher, // Sys + 0x1370
        &m_FormationLeaders.m_FollowLeaderWatcher,    // Sys + 0x1378
    };

    for (int index = 0; index < 2; ++index)
    {
        BaseWatcher* const w = watchers[index];
        IObjRW* const watched = WatchedObject(*w);
        if (watched == nullptr)
            continue;
        if ((int)watched->GetID() != targetID)
            continue;
        w->Set(nullptr);
    }
}

// FUN_062e68e0
void SystemManager::SetSharedListHead(IObjDB* newHead)
{
    m_ObjectDB = newHead;
    m_Timers.m_ObjectDB = newHead;

    // Timers.Owner is dereferenced with no null test, as in retail.
    SystemManager* owner = m_Timers.m_Owner;
    CWatchable const* watcherTarget = owner->m_Watcher.Target();
    if (watcherTarget == nullptr || reinterpret_cast<std::uintptr_t>(watcherTarget) == 8 || newHead == nullptr)
        return;

    // Empty the cached AI target list so the next SystemManagerTimerTable::BuildAITargetList rebuilds it (retail
    // inlines a zero-iteration vector::erase(begin, end)).
    m_Timers.m_Built = 0;
    m_Timers.m_Targets.m_End = m_Timers.m_Targets.m_Begin;

    // Retail then tail-jumps to a TargetManager member (0x062ed730) whose body is an
    // ICF-folded `RET 4`; it writes nothing.
}

// ============================================================================
// FUN_062e6950 -- SystemManager's "personality changed" hook. Sole caller is
// IBehaviorManager::set_personality.
// ============================================================================
void SystemManager::NotifyPersonalityChanged()
{
    // FUN_062eb6c0
    (void)m_GunGroups.RefreshFromPersonality();

    // FUN_062e72d0
    (void)m_Timers.RefreshTimerThresholdsFromPersonality();

    // FUN_062ecfb0
    (void)m_Repair.RefreshFromPersonality();

    // m_JobParams.bForceAttackFormation (+0x1958) copied to Sys+0x1427; SystemManager::Update
    // makes the same copy.
    SystemManager* const stateOwner = m_FormationLeaders.m_Owner;
    if (stateOwner != nullptr)
        m_FormationLeaders.m_ForceAttackFormation = stateOwner->m_PersonalityData.m_JobParams.forceAttackFormation;
}

// ============================================================================
// SystemManager initialisation and per-tick update.
// ============================================================================
// FUN_062e6490, RET 8. Every "if live" below is its own re-read of the watcher in retail.
bool SystemManager::Init(IObjRW* object, IBehaviorManager* manager)
{
    m_Watcher.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);

    m_Owner = manager;

    // The object is dereferenced without a test.
    m_OwnerObjectID = (int)WatchedObject(m_Watcher)->GetID();

    (void)m_Timers.Arm(this);

    if (IsWatcherLive(m_Watcher))
    {
        // AITarget::Init inlined. Timers.Owner (just set by SystemManagerTimerTable::Arm, which
        // succeeds on this branch) is dereferenced blind.
        IObjRW* const own = WatchedObject(m_Watcher);
        IObjRW* const timersOwnerObject = WatchedObject(m_Timers.m_Owner->m_Watcher);
        m_SelfTarget.Init(timersOwnerObject, own);
    }

    if (IsWatcherLive(m_Watcher))
        InitThrustManager(&m_Thrust, this);

    if (IsWatcherLive(m_Watcher))
    {
        SystemManagerGunGroupManager& g = m_GunGroups;
        g.m_Owner = this;
        g.m_GunCount = 0;
        g.Field_0x834 = -1;
        (void)g.ResolveHardpoints();
        for (int index = 0; index < g.m_GunCount; ++index)        // count re-read each pass
            g.RandomizeSlotTiming(&g.m_Guns[index]);
        // 1.0f is DAT_063a07a4.
        float const period = 1.0f;
        g.m_ScanPeriod = period;
        g.m_ScanTimer = (float)rand() * (1.0f / 32768.0f) * period;
    }

    if (IsWatcherLive(m_Watcher))
    {
        m_FormationLeaders.m_Owner = this;
    }

    (void)m_Targeting.Attach(this);

    if (IsWatcherLive(m_Watcher))
    {
        m_TractorOwner = this;
        (void)WatchedObject(m_Watcher)
            ->FindEquipment(&m_TractorEquipID, 1, EQUIP_TYPE_TRACTOR);
    }

    if (IsWatcherLive(m_Watcher))
    {
        m_Repair.m_Owner = this;
        m_Repair.m_CheckTimer = 0.0f;
        m_Repair.m_Hull.m_Count = 0;
        m_Repair.m_Shield.m_Count = 0;
        (void)WatchedObject(m_Watcher)->EnumerateCargo(&m_Repair);
    }

    // FUN_062eb9d0 on Sys+0x1344.
    (void)m_GunGroups.m_CmDroppers.Bind(this);

    return true;
}

// FUN_062e66c0, RET 4.
void SystemManager::Update(float dt)
{
    // Clear the per-tick cache latches while the watcher is live; Timers.Owner is
    // dereferenced blind.
    if (IsWatcherLive(m_Watcher))
    {
        IObjRW* const own = WatchedObject(m_Watcher);
        IObjRW* const timersOwnerObject = WatchedObject(m_Timers.m_Owner->m_Watcher);
        m_SelfTarget.Init(timersOwnerObject, own);          // AITarget::Init inlined
    }

    // Retail inlines m_Built = 0 and a vector::erase(begin, end) that is ClearAITargetVector.
    m_Timers.m_Built = 0;
    ClearAITargetVector(&m_Timers.m_Targets);

    m_Targeting.UpdateCommitTimer(dt);
    m_GunGroups.UpdateTimers(dt);
    m_GunGroups.m_CmDroppers.Update(dt);

    // FUN_062de160 -- the cruise gate engage_cruise reads.
    m_Thrust.m_CruiseUnobstructed =m_Thrust.m_Owner->m_Owner->m_Pathfind->IsCruiseUnobstructed() ? 1 : 0;

    // In cruise with the gate closed: disengage. The watched object is dereferenced blind.
    bool cruise = false;
    (void)WatchedObject(m_Thrust.m_Owner->m_Watcher)->IsCruiseActive(cruise);
    if (cruise && m_Thrust.m_CruiseUnobstructed == 0)
        m_Thrust.EngageCruise(false);

    m_Timers.Update(dt);

    // Every three seconds (strictly past 3.0f, DAT_063a07b0) the cargo is re-tallied.
    CRepairManager& repair = this->m_Repair;
    double const checkTimer = (double)dt + (double)repair.m_CheckTimer;
    repair.m_CheckTimer = (float)checkTimer;
    if (checkTimer > 3.0)
    {
        repair.m_CheckTimer = 0.0f;
        repair.m_Hull.m_Count = 0;
        repair.m_Shield.m_Count = 0;
        (void)WatchedObject(repair.m_Owner->m_Watcher)->EnumerateCargo(&repair);
    }
    repair.m_Hull.Update(dt, WatchedObject(repair.m_Owner->m_Watcher));
    repair.m_Shield.Update(dt, WatchedObject(repair.m_Owner->m_Watcher));

    m_FormationLeaders.Update(dt);

    // The personality-refresh latch. m_LeaderParamsBorrowed is set by
    // RepairManager::RefreshFromPersonality / RefreshWeaponFireControlConfig when they copied
    // another ship's parameters; it is consumed here once that borrowing no longer applies.
    if (m_LeaderParamsBorrowed == 0)
        return;
    if (m_SelfTarget.m_Iface->IsPlayer())
        return;
    if (m_PersonalityData.m_FormationParams.leaderMakesMeTougher == 0)   // byte +0x1820
        return;
    if (m_FormationLeaders.m_LeaderSuppressed == 0)
    {
        // A live formation leader keeps the borrowed parameters.
        CWatchable const* const node = m_FormationLeaders.m_FormationLeaderWatcher.Target();
        if (node != nullptr && node != reinterpret_cast<CWatchable const*>(8))
            return;
    }

    m_LeaderParamsBorrowed = 0;
    m_PersonalityData.m_FormationParams.leaderMakesMeTougher = 0;
    (void)m_GunGroups.RefreshFromPersonality();
    (void)m_Timers.RefreshTimerThresholdsFromPersonality();
    (void)this->m_Repair.RefreshFromPersonality();

    // The same copy SystemManager::NotifyPersonalityChanged makes.
    SystemManager* const stateOwner = m_FormationLeaders.m_Owner;
    if (stateOwner != nullptr)
        m_FormationLeaders.m_ForceAttackFormation = stateOwner->m_PersonalityData.m_JobParams.forceAttackFormation;
}
