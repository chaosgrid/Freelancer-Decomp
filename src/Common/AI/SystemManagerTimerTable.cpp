// SystemManagerTimerTable: the AI's target list and threat timer table (SystemManager+0x34),
// with the sustained-threshold timers, the candidate scan, the missile-reaction tests and
// FindClosestObstacleToAvoid.
//
// The class is declared in common_systemmanager.h; the hostile candidate list it builds is in
// common_aitargetlist.cpp.
//
// Retail: Common.dll (062e6af0..062e8970).

#include "Common/SystemManager.h"
#include "Behavior.h" // SystemManagerTimerTable::MissileWithinReaction00/04/08 declarations
#include "Common/IObjInspectImpl.h"   // IObjRW, IObjInspect::get_id
#include "Common/IObjDB.h"  // IObjDB::FindByID
#include "Common/AISteer.h" // SustainedThresholdTimer
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "DACOM/DACOM.h"
#include "AISteerInternal.h" // CmnAiSteer helpers
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "Common/Equip.h"
#include "Common/PathfindManager.h"
#include "Common/Spatial.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// The six SustainedThresholdTimer Active bytes (Timers at +0x28, stride 0x10).

// FUN_062e8810 ([ECX+0x28])
bool SystemManagerTimerTable::IsTimer0Active() const
{
    return m_Timers[0].m_Active != 0;
}

// FUN_062e8820 ([ECX+0x38])
bool SystemManagerTimerTable::IsTimer1Active() const
{
    return m_Timers[1].m_Active != 0;
}

// FUN_062e8860 ([ECX+0x48])
bool SystemManagerTimerTable::IsTimer2Active() const
{
    return m_Timers[2].m_Active != 0;
}

// FUN_062e8830 ([ECX+0x58])
bool SystemManagerTimerTable::IsTimer3Active() const
{
    return m_Timers[3].m_Active != 0;
}

// FUN_062e8850 ([ECX+0x68])
bool SystemManagerTimerTable::IsTimer4Active() const
{
    return m_Timers[4].m_Active != 0;
}

// FUN_062e8840 ([ECX+0x78])
bool SystemManagerTimerTable::IsTimer5Active() const
{
    return m_Timers[5].m_Active != 0;
}

// FUN_062e7400, __thiscall, RET 4. ECX is SystemManager+0x34 (the timer table), whose
// first dword is its IObjDB*.
IObjRW* SystemManagerTimerTable::FindObjectDockingAtBase(IObjInspect const* baseIface) const
{
    if (baseIface == nullptr)
        return nullptr;

    // OBJ_MOON | OBJ_PLANET.
    if ((GetObjectTypeOrZero(baseIface) & 0x3) == 0)
        return nullptr;

    unsigned baseID = 0;
    baseIface->GetBase(baseID); // vtable +0x8c; retail ignores the result

    // The 3-dword {cursor, cursor, TypeMask} walk state IObjDB's slot 0 owns
    // and updates in place. Identical layout to ScanList::add_in_range's own
    // FIterState (common_cescanner.cpp) and CAsteroidSystem::update's.
    struct ObjDBIterState
    {
        unsigned cursor0;
        unsigned cursor1;
        unsigned typeMask;
    } iterState = { 0, 0, 0x20u }; // OBJ_DOCKING_RING

    IObjDB* const objDB = m_ObjectDB;

    IObjRW* candidate = objDB->GetNext(&iterState);
    while (candidate != nullptr)
    {
        unsigned dockTarget = 0; // retail re-zeroes this slot before every call
        candidate->GetDockTarget(dockTarget);
        if (dockTarget == baseID)
            return candidate;

        candidate = objDB->GetNext(&iterState);
    }
    return nullptr;
}

// FUN_062e74a0. Guard order as retail. 18 callers in the behaviours.
IObjRW* SystemManagerTimerTable::FindVerifiedObject(unsigned const* id) const
{
    if (*id == 0)
        return nullptr;

    IObjDB* const db = m_ObjectDB;
    if (db == nullptr)
        return nullptr;

    IObjRW* const found = db->FindByID(id);
    if (found == nullptr)
        return nullptr;

    if (found->GetID() != *id)
        return nullptr;

    return found;
}

// FUN_062e74e0, thiscall, RET 8. Ghidra's decompile of it is wrong (`unaff_ESI` is the
// get_equipment_status out-buffer, `unaff_retaddr` the second stack argument). Callers pass
// per-call filter masks (0xfd58 here, 0x7f0000 and 0x10000000 at 062ce790/062ce948).
// Callers: ClassifyShipObstaclePhase (common_obstacleavoidance.cpp) and LootBehavior.
bool SystemManagerTimerTable::GetOwnScanList(ScanList const*& outList, unsigned filterMask)
{
    // No test on Owner itself; the watched own ship (raw and raw - 8) is the only gate.
    CWatchable const* const listHandle = m_Owner->m_Watcher.Target();
    if (listHandle == nullptr)
        return false;
    IObjRW* const providerBase = ObjRwFromWatchable(listHandle);
    if (providerBase == nullptr)
        return false;

    // Retail masks bits of the uninitialised out-buffer before the call overwrites it;
    // harmless, not reproduced.
    EquipStatus scratch{};
    providerBase->GetEquipmentStatus(scratch, m_ScannerEquipID);

    if ((scratch.flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
        return false;

    // Retail re-derives the ProviderBase chain here with no null test (a null owner faults on
    // the vtable read in retail, as here).
    IObjRW* const providerBase2 = WatchedObject(m_Owner->m_Watcher);

    int const result = providerBase2->GetScanlist(outList, filterMask, m_KeepCache != 0);
    return result == 0;
}

// FUN_062e8910 / 062e8940 / 062e8970 -- see common_behavior.h. Each needs Best > 0, then is
// true on less or equal (false on greater or unordered).
bool SystemManagerTimerTable::MissileWithinReaction00() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->m_PersonalityData.m_MissileReaction.evadeBreakMissileReactionTime;   // +0x17b4
}

bool SystemManagerTimerTable::MissileWithinReaction04() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->m_PersonalityData.m_MissileReaction.evadeSlideMissileReactionTime;   // +0x17b8
}

bool SystemManagerTimerTable::MissileWithinReaction08() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->m_PersonalityData.m_MissileReaction.evadeAfterburnMissileReactionTime;   // +0x17bc
}

// ============================================================================
// SystemManagerTimerTable -- FUN_062e6af0.
// ============================================================================
void SystemManagerTimerTable::Construct()
{
    std::memset(this, 0, sizeof(*this));

    SustainedThresholdTimer* const timers = this->m_Timers;
    for (int i = 0; i < 11; ++i)
    {
        timers[i].m_Active = 0;
        timers[i].m_TriggerThreshold = 100.0f;
        timers[i].m_Duration = 1.0f;
        timers[i].m_Accumulator = 0.0f;
    }

    m_DecayScale = 0.5f;

    // An empty, self-referential circular-list sentinel head (operator new(0x10)).
    SystemManagerTimerListNode* const node =
        static_cast<SystemManagerTimerListNode*>(::operator new(0x10));
    node->next = node;
    node->prev = node;
    m_ListHeadNode = node;
    m_ListCount = 0;

    m_BestValueSoFar = 3.402823466e38f; // FLT_MAX
}

namespace
{
    // FUN_062d4c90, applied by IBehaviorManager's dtor to Timers+0xDC: a std::list whose node
    // is {Next, Prev, BaseWatcher}.
    void DestroySystemManagerTimerList(SystemManagerTimerTable* self)
    {
        SystemManagerTimerListNode* const head = self->m_ListHeadNode;
        SystemManagerTimerListNode* node = head->next;
        while (node != head)
        {
            SystemManagerTimerListNode* const next = node->next;
            SystemManagerTimerListNode* const prev = node->prev;
            prev->next = next;
            next->prev = prev;
            reinterpret_cast<BaseWatcher*>(node->watcher)->~BaseWatcher();
            ::operator delete(node);
            --self->m_ListCount;
            node = next;
        }
        ::operator delete(head);
        self->m_ListHeadNode = nullptr;
        self->m_ListCount = 0;
    }
}

// FUN_062d2700
SystemManagerTimerTable::~SystemManagerTimerTable()
{
    reinterpret_cast<BaseWatcher*>(m_BestCandidateWatcherBytes)->Set(nullptr);
    DestroySystemManagerTimerList(this);
    ::operator delete(m_Targets.m_Begin);
    m_Targets.m_Begin = nullptr;
    m_Targets.m_End = nullptr;
    m_Targets.m_Cap = nullptr;
}

// FUN_062e8720, thiscall (this = SystemManager+0x34), RET 4. Sole caller: IBehaviorManager::
// Slot00 case 6, with the event's Data -- the {OwnerId, missile id} block Server's
// StarSystem::CreateGuided sends. Data is not an object: the missile is looked up by id.
// Retail's SEH frame only tears down the scratch watcher on an exception; RAII does the same.
void SystemManagerTimerTable::AppendTimerListEntry(void* source)
{
    if (source == nullptr)
        return;

    // The m_ObjectDB set by SystemManager::SetSharedListHead (FUN_062e68e0); not null-tested, as
    // in retail.
    BehaviorMissileLaunchedEvent const* const launch = static_cast<BehaviorMissileLaunchedEvent const*>(source);
    IObjRW* const candidate = m_ObjectDB->FindByID(&launch->missileID);

    // Retail tests both Candidate and Candidate+8.
    BaseWatcher scratch;
    if (candidate != nullptr)
    {
        CWatchable* const target =
            reinterpret_cast<CWatchable*>(reinterpret_cast<unsigned char*>(candidate) + 8);
        if (target != nullptr)
            scratch.Set(target);
    }

    // std::list _Buynode(Head, Head->Prev): a null Prev means the new node itself.
    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* prev = head->prev;

    SystemManagerTimerListNode* const newNode =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    newNode->next = head;
    if (prev == nullptr)
        prev = newNode;
    newNode->prev = prev;
    head->prev = newNode;
    newNode->prev->next = newNode;

    // FUN_062ed070, the watcher copy-ctor overload reading Scratch's watched pointer.
    CWatchable* scratchTarget = const_cast<CWatchable*>(scratch.Target());
    new (newNode->watcher) BaseWatcher(&scratchTarget);

    ++m_ListCount;

    scratch.Set(nullptr);
}

// FUN_062e86d0. Candidate is the BehaviorDamageEvent of IBehaviorManager::Slot00 case 0.
void SystemManagerTimerTable::AccumulateTimerLevel(void* candidate)
{
    // Only the param is tested; Owner and its m_SelfTarget.Iface are dereferenced blind.
    if (candidate == nullptr)
        return;
    BehaviorDamageEvent const* const damage = static_cast<BehaviorDamageEvent const*>(candidate);

    int const currentID = (int)m_Owner->m_SelfTarget.m_Iface->GetID();

    int const candidateID = (int)damage->objID;
    int const candidateState = damage->cause;

    if (candidateID == currentID && 1 < candidateState && candidateState < 8)
    {
        float value;
        value = damage->damage;
        m_Level += value;
    }
}

// FUN_062e8870. Retail re-tests Best > 0 before each of the three compares; the answer cannot
// change, so one test suffices. Each compare is true on less or equal. Owner is read without
// a check.
bool SystemManagerTimerTable::HasMissileReactionTarget() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;

    pub::AI::Personality::MissileReactionStruct const& reaction = m_Owner->m_PersonalityData.m_MissileReaction;
    return best <= reaction.evadeBreakMissileReactionTime || best <= reaction.evadeSlideMissileReactionTime ||
           best <= reaction.evadeAfterburnMissileReactionTime;
}

// FUN_062e6c60, RET 4; this = &Sys->Timers. m_DecayRate is MaxShield + MaxHitPts.
bool SystemManagerTimerTable::Arm(SystemManager* owner)
{
    if (owner == nullptr)
        return false;

    CWatchable const* const watcherTarget = owner->m_Watcher.Target();
    if (watcherTarget == nullptr || reinterpret_cast<std::uintptr_t>(watcherTarget) == 8)
        return false;

    this->m_Owner = owner;

    // Retail re-reads the watcher here.
    IObjRW* const object = WatchedObject(owner->m_Watcher);
    // The scanner equipment id the AI target list rebuild is gated on.
    if (object->FindEquipment(&m_ScannerEquipID, 1, EQUIP_TYPE_SCANNER) != 0)
        return false;

    float hitPts = 0.0f;
    float maxHitPts = 0.0f;
    (void)object->GetStatus(hitPts, maxHitPts);

    float maxShield = 0.0f;
    bool shieldActive = false;
    (void)object->GetShieldStatus(hitPts, maxShield, shieldActive);

    m_Built = 0;
    m_KeepCache = 0;
    m_DecayRate = maxShield + maxHitPts;

    return true;
}

// ============================================================================
// FUN_062e72d0 -- rebuild the timer thresholds from Personality. `this` is
// &SystemManager::Timers, not the ThrustManager (see common_systemmanager.h).
// Each slot gets m_TriggerThreshold = <percent> * m_DecayRate and Duration = <time>
// (1.0f for slots 0-2); the slot index follows from the write offset.
// ============================================================================
bool SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality()
{
    SystemManager* const sys = m_Owner;
    if (sys == nullptr)
        return true;

    pub::AI::Personality const& p = sys->m_PersonalityData;
    pub::AI::Personality::DamageReactionStruct const& d = p.m_DamageReaction;
    pub::AI::Personality::FormationUseStruct const& f = p.m_FormationParams;

    float const scale = m_DecayRate;

    SustainedThresholdTimer* const timers = this->m_Timers;

    // Slot 0 (Personality +0x1770)
    timers[0].m_TriggerThreshold = d.evadeBreakDamageTriggerPercent * scale;
    timers[0].m_Duration = 1.0f;

    // Slot 1 (+0x1774)
    timers[1].m_TriggerThreshold = d.evadeDodgeMoreDamageTriggerPercent * scale;
    timers[1].m_Duration = 1.0f;

    // Slot 2 (+0x1798)
    timers[2].m_TriggerThreshold = d.brakeReverseDamageTriggerPercent * scale;
    timers[2].m_Duration = 1.0f;

    // Slot 3 (+0x1780 / +0x1784)
    timers[3].m_TriggerThreshold = d.engineKillFaceDamageTriggerPercent * scale;
    timers[3].m_Duration = d.engineKillFaceDamageTriggerTime;

    // Slot 4 (+0x1790 / +0x1794)
    timers[4].m_TriggerThreshold = d.afterburnerDamageTriggerPercent * scale;
    timers[4].m_Duration = d.afterburnerDamageTriggerTime;

    // Slot 5 (+0x1788 / +0x178c)
    timers[5].m_TriggerThreshold = d.rollDamageTriggerPercent * scale;
    timers[5].m_Duration = d.rollDamageTriggerTime;

    // Slot 6 (+0x17a4 / +0x17a8)
    timers[6].m_TriggerThreshold = d.fireGunsDamageTriggerPercent * scale;
    timers[6].m_Duration = d.fireGunsDamageTriggerTime;

    // Slot 7 (+0x1778 / +0x177c)
    timers[7].m_TriggerThreshold = d.dropMinesDamageTriggerPercent * scale;
    timers[7].m_Duration = d.dropMinesDamageTriggerTime;

    // Slot 8 (+0x179c / +0x17a0)
    timers[8].m_TriggerThreshold = d.fireMissilesDamageTriggerPercent * scale;
    timers[8].m_Duration = d.fireMissilesDamageTriggerTime;

    // Slot 9 (+0x17d4 / +0x17d8)
    timers[9].m_TriggerThreshold = f.breakFormationDamageTriggerPercent * scale;
    timers[9].m_Duration = f.breakFormationDamageTriggerTime;

    // Slot 10 (+0x17dc / +0x17e0)
    timers[10].m_TriggerThreshold = f.breakApartFormationDamageTriggerPercent * scale;
    timers[10].m_Duration = f.breakApartFormationDamageTriggerTime;

    return true;
}

// ============================================================================
// FUN_062e6d40 -- the missile-reaction candidate scan; `this` is &Timers.
// The nearest closing candidate within evadeMissileDistance wins; the tail then
// computes a time-to-impact estimate:
//     BestDistance / (|CandidateVel| - |OwnerVel| * dot(norm OwnerVel, norm CandidateVel))
// kept unrounded, and commits it to m_BestValueSoFar only when strictly less than
// the previous value and strictly greater than zero (unordered fails both).
// SystemManagerTimerTable::HasMissileReactionTarget compares that against three
// MissileReaction time thresholds. Retail calls get_velocity on the owner twice
// in the tail (no CSE); the values are identical.
// ============================================================================
void SystemManagerTimerTable::UpdateCandidateScan(float /*UnusedArg*/)
{
    BaseWatcher* const bestWatcher =
        reinterpret_cast<BaseWatcher*>(m_BestCandidateWatcherBytes);

    bestWatcher->Set(nullptr);

    float const NO_CANDIDATE = 3.402823466e38f;      // FLT_MAX

    // Only ListCount is tested; Owner is dereferenced unguarded inside the loop.
    if (m_ListCount == 0)
    {
        m_BestValueSoFar = NO_CANDIDATE;
        return;
    }

    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* cur = head->next;
    if (cur == head)
    {
        m_BestValueSoFar = NO_CANDIDATE;
        return;
    }

    bool found = false;
    float bestDistance = NO_CANDIDATE;
    Vector bestCandidateVelocity = { 0.0f, 0.0f, 0.0f };

    while (true)
    {
        BaseWatcher* const nodeWatcher = reinterpret_cast<BaseWatcher*>(cur->watcher);
        CWatchable const* const watched = nodeWatcher->Target();

        // A null (or literal 8) target is gone: unlink, destroy, free and keep walking --
        // the list's garbage collector.
        if (watched == nullptr || reinterpret_cast<std::uintptr_t>(watched) == 8)
        {
            SystemManagerTimerListNode* const next = cur->next;
            SystemManagerTimerListNode* const prev = cur->prev;
            prev->next = next;
            next->prev = prev;
            nodeWatcher->~BaseWatcher();             // FUN_062b57e0 with flag 0
            ::operator delete(cur);
            --m_ListCount;
            cur = next;
        }
        else
        {
            IObjRW* const candidate =
                ObjRwFromWatchable(watched);

            SystemManager* const owner = this->m_Owner;

            // Lazily cached centre/radius; Iface is not null-tested.
            if (owner->m_SelfTarget.m_PosValid == 0)
            {
                owner->m_SelfTarget.m_PosValid = 1;
                (void)owner->m_SelfTarget.m_Iface->GetPhysicalRadius(
                    owner->m_SelfTarget.m_CachedRadius, owner->m_SelfTarget.m_CachedPos);
            }

            Vector const& candidatePos = candidate->GetPosition();
            Vector delta;
            Vec3Assign(&delta,
                owner->m_SelfTarget.m_CachedPos.x - candidatePos.x,
                owner->m_SelfTarget.m_CachedPos.y - candidatePos.y,
                owner->m_SelfTarget.m_CachedPos.z - candidatePos.z);

            // Keep only candidates closing on the owner (strictly positive, unrounded dot).
            Vector const candidateVelocity = candidate->GetVelocity();
            double const along = ((double)delta.z * candidateVelocity.z +
                                  (double)delta.y * candidateVelocity.y) +
                                 (double)delta.x * candidateVelocity.x;

            if (along > 0.0)
            {
                // Unrounded for both strict compares.
                double const distance = std::sqrt(
                    ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                    (double)delta.x * delta.x);

                // Personality+0x23C.
                float const maxRange = owner->m_PersonalityData.m_MissileReaction.evadeMissileDistance;

                if (distance < maxRange && distance < bestDistance)
                {
                    bestDistance = (float)distance;
                    bestCandidateVelocity = candidate->GetVelocity();
                    bestWatcher->Set(watched);
                    found = true;
                }
            }

            cur = cur->next;
        }

        if (m_ListCount == 0 || cur == head)
            break;
    }

    // Owner and its Iface are dereferenced blind below.
    if (!found)
    {
        m_BestValueSoFar = NO_CANDIDATE;
        return;
    }

    // ---- the x87 tail (see the header comment) ----
    Vector ownerVelocity = this->m_Owner->m_SelfTarget.m_Iface->GetVelocity();

    Vector ownerDirection;
    Vector candidateDirection;
    (void)VecNormalize3(&ownerVelocity, &ownerDirection);
    (void)VecNormalize3(&bestCandidateVelocity, &candidateDirection);
    float const dot = ClampedDot3(ownerDirection, candidateDirection);

    // Retail calls get_velocity() a second time into the same slot.
    ownerVelocity = this->m_Owner->m_SelfTarget.m_Iface->GetVelocity();

    // Everything below stays on the x87 stack until the final store.
    double const candidateSpeed = std::sqrt(
        ((double)bestCandidateVelocity.y * bestCandidateVelocity.y +
         (double)bestCandidateVelocity.z * bestCandidateVelocity.z) +
        (double)bestCandidateVelocity.x * bestCandidateVelocity.x);
    double const ownerSpeed = std::sqrt(
        ((double)ownerVelocity.z * ownerVelocity.z +
         (double)ownerVelocity.y * ownerVelocity.y) +
        (double)ownerVelocity.x * ownerVelocity.x);

    double const closingRate = candidateSpeed - ownerSpeed * dot;
    double const estimate = bestDistance / closingRate;

    if (estimate < m_BestValueSoFar && estimate > 0.0)
        m_BestValueSoFar = (float)estimate;
}

// ============================================================================
// FUN_062e7010; `this` is &Timers. DeltaTime is passed through to the candidate
// scan, which does not read it.
// ============================================================================
void SystemManagerTimerTable::Update(float deltaTime)
{
    UpdateCandidateScan(deltaTime);

    // FUN_062e6a20 eleven times: slots 0-7 inlined, 8-10 as real calls; identical bodies.
    for (int slot = 0; slot < 11; ++slot)
        (void)m_Timers[slot].Update(deltaTime, m_Level);

    // Decay only while the old Level is positive. The unrounded difference is tested, so
    // only a strictly negative result clamps to 0.
    if (!(m_Level > 0.0f))
        return;

    double const newLevel = m_Level -
        (double)m_DecayScale * m_DecayRate * deltaTime;
    m_Level = (float)newLevel;
    if (newLevel < 0.0)
        m_Level = 0.0f;
}

using namespace CmnAiSteer;

// ============================================================================
// AITarget's two out-of-line methods, and the "pick the obstacle worth
// dodging" scan that uses them.
// ============================================================================


namespace
{
    // .data:DAT_063ec6b0 == 1.0f. Never written; read only by SystemManagerTimerTable::FindClosestObstacleToAvoid,
    // twice, to scale a radius before a collision test -- a tuning knob shipped at default.
    float const AI_OBSTACLE_RADIUS_SCALE = 1.0f;

    // get_scanlist's `Type` and the per-candidate type re-test; retail spells it twice.
    unsigned const AVOID_SCAN_TYPE_MASK = 0x207f8010;

    // SystemManager+0x14FC -- the owner's own AITarget. Duplicates common_aitargetlist.cpp's
    // OwnerElementOf(), which has internal linkage there.
    AITarget* AITargetOwnerElementOf(SystemManager* sys)
    {
        return &sys->m_SelfTarget;
    }

    // SystemManagerTimerTable::FindClosestObstacleToAvoid re-derives this nine times (once per candidate in the loop)
    // rather than caching it; reproduced, since the watcher target can go null in between.
    IObjRW* AIOwnerObjectOf(SystemManager* sys)
    {
        return WatchedObject(sys->m_Watcher);
    }

    // Lazily cached type flags, inlined three times in SystemManagerTimerTable::FindClosestObstacleToAvoid. Unlike
    // AITarget::RefreshPos, the guard is raised after the vcall (as in the copies in
    // common_largeshipbehavior.cpp and common_aitargetlist.cpp). No null test on Iface.
    void RefreshAITargetFlags(AITarget& self)
    {
        if (self.m_FlagsValid != 0)
            return;
        self.m_Iface->GetType(self.m_CachedFlags);
        self.m_FlagsValid = 1;
    }
}

// FUN_062e7a30. See common_aisteer.h for the receiver identification, the inverted reject
// tests and the swapped geometry arms.
IObjInspect* SystemManagerTimerTable::FindClosestObstacleToAvoid(unsigned excludeID,
                                                                 unsigned typeMask)
{
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = AITargetOwnerElementOf(sys);

    // ---- too slow to need to dodge anything ----
    Vector const ownerVelocity = ownerElem->m_Iface->GetVelocity();
    // The rounded Speed is used later, but the test compares the unrounded length
    // (unordered continues).
    double const speedExact = VectorLengthX87(ownerVelocity);
    float const speed = (float)(speedExact);
    if (speedExact < 5.0) // .rdata:063a078c
        return nullptr;

    // ---- the owner's frame and swept radius ----
    // Retail calls slot 4 (get_orientation), an /OPT:ICF fold of get_transform (see
    // common_iface.h), and reads the Transform off it.
    Transform const& ownerXform = ownerElem->m_Iface->GetTransform();
    ownerElem->RefreshPos(); // FUN_062c47c0
    float const ownerRadiusScaled = ownerElem->m_CachedRadius * AI_OBSTACLE_RADIUS_SCALE;

    // FUN_062e6150 returns the negated column 2 of the rotation -- this module's "forward",
    // so the dot test below reads as "is the candidate ahead".
    Vector heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&heading, AIOwnerObjectOf(sys));

    // ---- engine-readiness gate ----
    // 0.5 is the double at .rdata:0639df88, so the product is evaluated in double; a NaN
    // readiness goes on.
    double const readiness =
        (double)(Behavior_GetSpeed(AIOwnerObjectOf(sys), 1.0f,
                                                         THRUST_EQUIP_TRADELANE)) * 0.5;
    if (readiness <= 1.0) // .rdata:0639a1d0
        return nullptr;

    // ---- the look-ahead horizon ----
    // FUN_062e59b0. `stopping distance / speed + 6 seconds` is a time; Reach is how far the
    // ship travels in it. LookAheadTime is the rounded image, but ReachSq is built from the
    // unrounded time and rounded once.
    double const lookAheadTimeExact =
        (double)(Behavior_QueryChainedRadiusEffect(AIOwnerObjectOf(sys), 0.0f,
                                                              THRUST_EQUIP_TRADELANE)) / speed
        + 6.0; // .rdata:063a07e0
    float const lookAheadTime = (float)(lookAheadTimeExact);
    double const reach = lookAheadTimeExact * speed;
    float const reachSq = (float)(reach * reach);

    // ---- the owner's own archetype box, inflated ----
    // Interleaved {MinX, MaxX, MinY, MaxY, MinZ, MaxZ}, the Aabb layout
    // TransformedBoxesIntersect takes; 1.5f is .rdata:0639e6d0.
    // Deviation: retail leaves the six slots uninitialised when get_archetype_extents fails
    // (-5 without SurfaceExtentsPtr) and still uses them; the port zero-fills them. The
    // watcher target is not null-tested, as in retail.
    float ownerBox[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    {
        Vector ownerMin{ 0.0f, 0.0f, 0.0f };
        Vector ownerMax{ 0.0f, 0.0f, 0.0f };
        if (AIOwnerObjectOf(sys)->GetArchetypeExtents(ownerMin, ownerMax) == 0)
        {
            ownerBox[0] = ownerMin.x * 1.5f;
            ownerBox[1] = ownerMax.x * 1.5f;
            ownerBox[2] = ownerMin.y * 1.5f;
            ownerBox[3] = ownerMax.y * 1.5f;
            ownerBox[4] = ownerMin.z * 1.5f;
            ownerBox[5] = ownerMax.z * 1.5f;
        }
    }

    // ---- who the owner is flying formation with ----
    // No null test on the watcher target, as in retail.
    IObjRW* ownerFormationLeader = nullptr;
    AIOwnerObjectOf(sys)->GetFormationLeader(ownerFormationLeader);

    // ---- the scanner, and its scan list ----
    // The one watcher read retail guards.
    IObjRW* const scanner = AIOwnerObjectOf(sys);
    if (scanner == nullptr)
        return nullptr;

    // FUN_062e8270 (EquipStatus's inlined ctor) only masks bitfields of an uninitialised
    // local; only bit 0x02 of Flags is read and that mask clears it, so zero-init is
    // equivalent (as in SystemManagerTimerTable::BuildAITargetList).
    EquipStatus status = {};

    ScanList const* list = nullptr;
    scanner->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.flags & EQUIP_STATUS_FLAG_DESTROYED) == 0)
    {
        // A destroyed scanner leaves List null: "no obstacle". No null test on the watcher
        // target, as in retail.
        AIOwnerObjectOf(sys)->GetScanlist(list, AVOID_SCAN_TYPE_MASK, m_KeepCache != 0);
    }
    if (list == nullptr)
        return nullptr;

    // ---- one pass over the scanner's contacts ----
    // Count is compared unsigned and re-read every iteration, as in retail.
    IObjInspect* result = nullptr;
    float bestDistance = 1.0e12f;                   // 0x5368d4a5

    // Retail keeps one 0x88-byte scratch record on its frame and re-Init()s it per
    // candidate; zero-filled once here, as SystemManagerTimerTable::BuildAITargetList does.
    AITarget candidate;
    std::memset(&candidate, 0, sizeof(candidate));

    for (unsigned index = 0; index < (unsigned)list->m_Count; ++index)
    {
        // Retail also re-tests the adjusted pointer (dead: only a literal 0x8 entry hits it).
        IObjRW* const candidateObj =
            WatchedObject(list->m_Entries[index]);
        if (candidateObj == nullptr)
            continue;

        // The owner is the attitude reference (+0x80), the contact goes in +0x84.
        candidate.Init(AIOwnerObjectOf(sys), candidateObj);

        // The caller's own type filter.
        RefreshAITargetFlags(candidate);
        if ((candidate.m_CachedFlags & typeMask) == 0)
            continue;

        candidate.RefreshPos();

        // Is it ahead? Kept when in the forward half-space (reject on a strict dot < 0). The
        // sum stays unrounded in retail's operand order.
        Vector const toCandidate = Sub(candidate.m_CachedPos, ownerXform.translation);
        double const aheadDot =
            ((double)(heading.x) * toCandidate.x + (double)(heading.z) * toCandidate.z) +
            (double)(heading.y) * toCandidate.y;
        if (aheadDot < 0.0) // .rdata:06399408
            continue;

        // Inside the look-ahead? Reject on a strict LenSq > ReachSq (unrounded vs float).
        double const toCandidateLenSq =
            ((double)(toCandidate.x) * toCandidate.x + (double)(toCandidate.z) * toCandidate.z) +
            (double)(toCandidate.y) * toCandidate.y;
        if (toCandidateLenSq > reachSq)
            continue;

        if (candidate.m_Iface->GetID() == excludeID)
            continue;

        // Never dodge yourself. Retail asks the owner first, then the candidate; order kept
        // because both are virtual calls.
        {
            unsigned const ownerID = ownerElem->m_Iface->GetID();
            unsigned const candidateID = candidate.m_Iface->GetID();
            if (candidateID == ownerID)
                continue;
        }

        // The scan-list mask re-applied; the scanner can return contacts outside it.
        RefreshAITargetFlags(candidate);
        if ((candidate.m_CachedFlags & AVOID_SCAN_TYPE_MASK) == 0)
            continue;

        // Too big to dodge (planets, stations): reject on a strict radius > 1000.
        candidate.RefreshPos();
        if (candidate.m_CachedRadius > 1000.0f) // .rdata:063a0608
            continue;

        // ---- pick the geometry arm and the horizon ----
        RefreshAITargetFlags(candidate);
        float effectiveTime = lookAheadTime;
        // Bit 29 of the type flags.
        bool useBoxTest = ((candidate.m_CachedFlags >> 29) & 1) != 0;

        IObjRW* candidateLeader = nullptr;
        candidate.m_Iface->GetFormationLeader(candidateLeader);
        if (candidateLeader != nullptr && ownerFormationLeader != nullptr)
        {
            // Retail asks the candidate's leader first.
            unsigned const candidateLeaderID = candidateLeader->GetID();
            unsigned const ownerLeaderID = ownerFormationLeader->GetID();
            if (candidateLeaderID == ownerLeaderID)
            {
                // A wingman in the same formation gets the tight box test over
                // a much shorter horizon -- you are supposed to fly close to it.
                useBoxTest = true;
                effectiveTime = 0.3f; // 0x3e99999a
            }
        }

        // ---- both bodies' travel over the horizon ----
        candidate.RefreshPos();
        Vector const candidatePos = candidate.m_CachedPos;
        Vector const candidateVelocity = candidate.m_Iface->GetVelocity();
        float const ownerTravel = effectiveTime * speed;
        // The unrounded length times EffT, rounded once.
        float const candidateTravel =
            (float)(VectorLengthX87(candidateVelocity) * effectiveTime);
        // Retail stores both travels negated; kept positive here with the sign moved to the
        // use sites.

        bool wouldCollide = false;
        if (useBoxTest)
        {
            // ---- oriented-box sweep ----
            Vector candidateMin{ 0.0f, 0.0f, 0.0f };
            Vector candidateMax{ 0.0f, 0.0f, 0.0f };
            // Unlike the owner's extents, a failing query here rejects the candidate.
            if (candidate.m_Iface->GetArchetypeExtents(candidateMin, candidateMax) != 0)
                continue;

            // The box swept along its own local -Z. Retail does not apply the 1.5f inflation to
            // the candidate, only to the owner.
            float const candidateBox[6] = {
                candidateMin.x, candidateMax.x,
                candidateMin.y, candidateMax.y,
                candidateMin.z - candidateTravel, candidateMax.z
            };

            // The owner's swept Z minimum changes per candidate; retail saves and restores it.
            float const savedOwnerMinZ = ownerBox[4];
            ownerBox[4] = savedOwnerMinZ - ownerTravel;

            // Slot 4 again (folded with get_transform).
            Transform const& candidateXform = candidate.m_Iface->GetTransform();
            // Retail tests the result "== 1"; same thing for a bool.
            wouldCollide = TransformedBoxesIntersect(ownerXform, ownerBox,
                                                      candidateXform, candidateBox);

            ownerBox[4] = savedOwnerMinZ;
        }
        else
        {
            // ---- swept-sphere time of impact ----
            // FUN_062e6070; its only call site in the module.
            float const candidateRadiusScaled =
                GetAITargetEffectiveRadius(&candidate) * AI_OBSTACLE_RADIUS_SCALE;

            // The candidate's forward (negated column 2, FUN_062c5a70), as for the owner.
            Transform const& candidateXform = candidate.m_Iface->GetTransform();
            Vector const candidateForward{ -candidateXform.rotation.e[0][2],
                                           -candidateXform.rotation.e[1][2],
                                           -candidateXform.rotation.e[2][2] };

            // Where each body ends up after EffectiveTime on its current heading. CandidateEnd
            // rounds twice (FUN_0628b030 builds the scaled forward first); OwnerEnd keeps each
            // product unrounded and rounds the sum once.
            Vector const candidateEnd = Add(candidatePos, Scale(candidateForward, candidateTravel));
            Vector const ownerEnd{
                (float)((double)(heading.x) * ownerTravel + ownerXform.translation.x),
                (float)((double)(heading.y) * ownerTravel + ownerXform.translation.y),
                (float)((double)(heading.z) * ownerTravel + ownerXform.translation.z) };

            // ImpactTime is never read; retail wants only the boolean.
            float impactTime = 0.0f;
            wouldCollide = SweptSphereCollisionTime(ownerRadiusScaled,
                                                     ownerXform.translation, ownerEnd,
                                                     candidateRadiusScaled,
                                                     candidatePos, candidateEnd,
                                                     &impactTime);
        }

        if (!wouldCollide)
            continue;

        // ---- nearest wins ----
        // Retail's inlined fast length (CmnAiSteer::InlineFastLength). The new best must be
        // strictly nearer; ties and NaN keep the earlier candidate.
        double const dx = (double)(candidatePos.x) - ownerXform.translation.x;
        double const dy = (double)(candidatePos.y) - ownerXform.translation.y;
        double const dz = (double)(candidatePos.z) - ownerXform.translation.z;
        double const separationSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = InlineFastLength(separationSq);
        if (distance < bestDistance)
        {
            bestDistance = (float)(distance);
            result = candidate.m_Iface;
        }
    }

    return result;
}

// FUN_062e8400.
bool SystemManagerTimerTable::HasTargetInForwardArc(float maxAngle, float maxRange)
{
    // The loop re-reads End on every pass.
    AITargetVector* const list = BuildAITargetList();
    for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
    {
        // Lazily cached type (flag raised after the call).
        if (elem->m_FlagsValid == 0)
        {
            elem->m_Iface->GetType(elem->m_CachedFlags);
            elem->m_FlagsValid = 1;
        }
        if ((elem->m_CachedFlags & OBJ_SHIP_MASK) == 0)
            continue;

        elem->RefreshPos();
        AITarget* const own = &m_Owner->m_SelfTarget;
        own->RefreshPos();

        Vector d;
        d.x = own->m_CachedPos.x - elem->m_CachedPos.x;
        d.y = own->m_CachedPos.y - elem->m_CachedPos.y;
        d.z = own->m_CachedPos.z - elem->m_CachedPos.z;

        // The rounded dot is kept for the cosine below; the unrounded one must be
        // strictly positive.
        Matrix const& ownRotA = own->m_Iface->GetTransform().rotation;
        Vector const ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        double const dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        float const dotF = (float)dot;
        if (!(dot > 0.0))
            continue;

        double const distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (!((double)maxRange * maxRange > distSq))
            continue;

        // 100.0f is DAT_0639fb58.
        Vector const velocity = elem->m_Iface->GetVelocity();
        double const speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (!(speedSq > 100.0))
            continue;

        // Headings nearly parallel: dot strictly above 0.95f (DAT_06399e78).
        Matrix const& ownRotB = own->m_Iface->GetTransform().rotation;
        Vector const ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        Matrix const& tgtRot = elem->m_Iface->GetTransform().rotation;
        Vector const tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        double const heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (!(heading > (double)0.95f))
            continue;

        // FUN_062e6a80: only a hostile attitude (<= -0.6f, DAT_063a0790) goes on.
        float attitude;
        float reverseAttitude;
        elem->GetCachedRange(&attitude, &reverseAttitude);
        if (!(attitude <= -0.6f))
            continue;

        // cos = DotF / |D| capped at 1.0f and rounded; inside MaxAngle returns true.
        double const ratio = (double)dotF / std::sqrt(distSq);
        float const cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (std::acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}
