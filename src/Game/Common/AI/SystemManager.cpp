// SystemManager, the per-ship AI system block behind IBehaviorManager::Sys: construction,
// SystemManager::Init, the per-tick SystemManager::Update, and the helpers and personality hook
// the AI parts use.
//
// The timer table and gun groups it holds are in SystemManagerTimerTable.cpp and
// SystemManagerGunGroups.cpp, RepairManager and ThrustManager in RepairManager.cpp and
// ThrustManager.cpp. The class is declared in SystemManager.h.
//
// Retail: Common.dll, class SystemManager.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"   // SustainedThresholdTimer, RefreshWeaponFireControlConfig
#include "Behavior.h"
#include "Common/CmnMisc.h"      // SUBOBJ_ID_NONE
#include "Common/IObjInspectImpl.h"     // IBehaviorManager::Pathfind, IObjInspect, ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager::IsCruiseUnobstructed (FUN_062de160)
#include "AITargetList.h" // ClearAITargetVector, SystemManagerTimerTable::BuildAITargetList (ScanGunGroupTargets)
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"     // IObjDB::FindByID (SystemManagerTimerTable::AppendTimerListEntry)
#include "DACOM/DACOM.h"             // DACOM_API

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>


// ============================================================================
// SystemManager
// ============================================================================
SystemManager::SystemManager()
    : OwnerObjectID(0)
    , Owner(nullptr)
    , Watcher()
    , ObjectDB(nullptr)
    , LeaderParamsBorrowed(0)
    , TractorOwner(nullptr)
    , TractorTargetWatcher()
    , TractorEquipID(SUBOBJ_ID_NONE)
    , Repair()
    , PersonalityData()
{
    // FUN_062e6260. Retail order: Watcher zeroed, Thrust.Owner = 0, Timers (FUN_062e6af0),
    // gunGroups (FUN_062e9330), formationLeaders (FUN_062ebbc0), Targeting
    // (FUN_062ed570), the +0x1498 tractor record's watcher and id, the RepairManager,
    // selfTarget's guards and interface pointers, Personality, then Owner/m_ObjectDB/leaderParamsBorrowed
    // zeroed last. Owner gets its real value from SystemManager::Init (FUN_062e6490), called by
    // IBehaviorManager's ctor right after this one.
    //
    // Deviation (determinism only): ownerObjectID, the rest of the ThrustManager after its
    // Owner (ThrustManager::Init fills it), tractorOwner, RepairManager::Owner/CheckTimer and
    // selfTarget's cached slices are not written by retail's ctor; zeroed here.
    std::memset(&Thrust, 0, sizeof(Thrust));

    Timers.Construct();
    GunGroups.Construct();
    // formationLeaders (+0x1364) and Targeting (+0x142C) are built as member
    // initializers.


    // Retail writes only selfTarget's four guards and two interface pointers.
    std::memset(&SelfTarget, 0, sizeof(SelfTarget));
}

// Retail has no out-of-line SystemManager destructor: FUN_062d2530 (IBehaviorManager's dtor)
// inlines it, and then frees the block. Thrust, gunGroups' arrays, TargetManager, the
// RepairManager and Personality have no destructor work in retail.
//
// The sub-objects with destructor work are RAII members (retail's ctor unwind funclets call
// their out-of-line destructors FUN_062d2700 / FUN_062d27d0), so they unwind in reverse
// declaration order, which is retail's inlined order: tractorTargetWatcher, the +0x1364 record
// (+0x14 then +0x0C), gunGroups' target watcher (Sys+0x134), Timers, Watcher.
SystemManager::~SystemManager()
{
}

// FUN_062e6990, thiscall on the SystemManager, RET 4: drops either leader watcher
// (Sys+0x1370 / +0x1378) that watches TargetId.
void SystemManager::ClearFormationLeaderWatcherIfTarget(int targetID)
{
    BaseWatcher* const watchers[2] =
    {
        &FormationLeaders.GetFormationLeaderWatcher(), // Sys + 0x1370
        &FormationLeaders.GetFollowLeaderWatcher(), // Sys + 0x1378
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
    ObjectDB = newHead;
    Timers.SetObjectDB(newHead);

    // Timers.Owner is dereferenced with no null test, as in retail.
    SystemManager* ownerObject = Timers.GetOwner();
    if (!IsWatcherLive(ownerObject->Watcher) || newHead == nullptr)
        return;

    // Empty the cached AI target list so the next SystemManagerTimerTable::BuildAITargetList rebuilds it (retail
    // inlines a zero-iteration vector::erase(begin, end)).
    Timers.ResetAITargetList();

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
    (void)GunGroups.RefreshFromPersonality();

    // FUN_062e72d0
    (void)Timers.RefreshTimerThresholdsFromPersonality();

    // FUN_062ecfb0
    (void)Repair.RefreshFromPersonality();

    // jobParams.bForceAttackFormation (+0x1958) copied to Sys+0x1427; SystemManager::Update
    // makes the same copy.
    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetFlagC3(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}

// ============================================================================
// SystemManager initialisation and per-tick update.
// ============================================================================
// SystemManager::Init's gun-group initialiser block.
void SystemManagerGunGroupManager::Init(SystemManager* owner)
{
    m_Owner = owner;
    m_GunCount = 0;
    Field_0x834 = -1;
    (void)ResolveHardpoints();
    for (int index = 0; index < m_GunCount; ++index)        // count re-read each pass
        RandomizeSlotTiming(&m_Guns[index]);
    // 1.0f is DAT_063a07a4.
    float const period = 1.0f;
    m_ScanPeriod = period;
    m_ScanTimer = (float)rand() * (1.0f / 32768.0f) * period;
}

// FUN_062e6490, RET 8. Every "if live" below is its own re-read of the watcher in retail.
bool SystemManager::Init(IObjRW* object, IBehaviorManager* manager)
{
    Watcher.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);

    Owner = manager;

    // The object is dereferenced without a test.
    OwnerObjectID = (int)OwnerObject()->GetID();

    (void)Timers.Arm(this);

    if (IsWatcherLive(Watcher))
    {
        // AITarget::Init inlined. Timers.Owner (just set by SystemManagerTimerTable::Arm, which
        // succeeds on this branch) is dereferenced blind.
        IObjRW* const own = OwnerObject();
        IObjRW* const timersOwnerObject = Timers.GetOwner()->OwnerObject();
        SelfTarget.Init(timersOwnerObject, own);
    }

    if (IsWatcherLive(Watcher))
        Thrust.Init(this);

    if (IsWatcherLive(Watcher))
        GunGroups.Init(this);

    if (IsWatcherLive(Watcher))
    {
        FormationLeaders.SetOwner(this);
    }

    (void)Targeting.Attach(this);

    if (IsWatcherLive(Watcher))
    {
        TractorOwner = this;
        (void)OwnerObject()
            ->FindEquipment(&TractorEquipID, 1, EQUIP_TYPE_TRACTOR);
    }

    if (IsWatcherLive(Watcher))
    {
        Repair.Attach(this);
        (void)OwnerObject()->EnumerateCargo(&Repair);
    }

    // FUN_062eb9d0 on Sys+0x1344.
    (void)GunGroups.BindCmDroppers(this);

    return true;
}

// FUN_062e66c0, RET 4.
void SystemManager::Update(float dt)
{
    // Clear the per-tick cache latches while the watcher is live; Timers.Owner is
    // dereferenced blind.
    if (IsWatcherLive(Watcher))
    {
        IObjRW* const own = OwnerObject();
        IObjRW* const timersOwnerObject = Timers.GetOwner()->OwnerObject();
        SelfTarget.Init(timersOwnerObject, own);          // AITarget::Init inlined
    }

    // Retail inlines m_Built = 0 and a vector::erase(begin, end) that is ClearAITargetVector.
    Timers.ClearAITargetList();

    Targeting.UpdateCommitTimer(dt);
    GunGroups.UpdateTimers(dt);
    GunGroups.UpdateCmDroppers(dt);

    // FUN_062de160 -- the cruise gate engage_cruise reads.
    Thrust.SetCruiseUnobstructed(Thrust.GetOwner()->Owner->GetPathfind()->IsCruiseUnobstructed() ? 1 : 0);

    // In cruise with the gate closed: disengage. The watched object is dereferenced blind.
    bool cruise = false;
    (void)Thrust.GetOwner()->OwnerObject()->IsCruiseActive(cruise);
    if (cruise && !Thrust.IsCruiseUnobstructed())
        Thrust.EngageCruise(false);

    Timers.Update(dt);

    Repair.Update(dt);

    FormationLeaders.Update(dt);

    // The personality-refresh latch. leaderParamsBorrowed is set by
    // RepairManager::RefreshFromPersonality / RefreshWeaponFireControlConfig when they copied
    // another ship's parameters; it is consumed here once that borrowing no longer applies.
    if (LeaderParamsBorrowed == 0)
        return;
    if (SelfTarget.Iface->IsPlayer())
        return;
    if (PersonalityData.FormationParams.LeaderMakesMeTougher == 0)   // byte +0x1820
        return;
    if (!FormationLeaders.IsLeaderSuppressed())
    {
        // A live formation leader keeps the borrowed parameters.
        if (IsWatcherLive(FormationLeaders.GetFormationLeaderWatcher()))
            return;
    }

    LeaderParamsBorrowed = 0;
    PersonalityData.FormationParams.LeaderMakesMeTougher = 0;
    (void)GunGroups.RefreshFromPersonality();
    (void)Timers.RefreshTimerThresholdsFromPersonality();
    (void)this->Repair.RefreshFromPersonality();

    // The same copy SystemManager::NotifyPersonalityChanged makes.
    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetFlagC3(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}
