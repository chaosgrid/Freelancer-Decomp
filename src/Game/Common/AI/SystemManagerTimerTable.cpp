// SystemManagerTimerTable: the AI's target list and threat timer table,
// with the sustained-threshold timers, the candidate scan, the missile-reaction tests and
// FindClosestObstacleToAvoid.
//
// The class is declared in SystemManager.h; the hostile candidate list it builds is in
// AITargetList.cpp.
//
// Retail: Common.dll.

#include "Common/SystemManager.h"
#include "Behavior.h" // SystemManagerTimerTable::IsMissileWithinEvade*Time declarations
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/AISteer.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "DACOM/DACOM.h"
#include "AISteerInternal.h"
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

// The Active bytes of the first six SustainedThresholdTimer slots.

// Retail: 0x062e8810
bool SystemManagerTimerTable::IsTimer0Active() const
{
    return m_Timers[0].Active != 0;
}

// Retail: 0x062e8820
bool SystemManagerTimerTable::IsTimer1Active() const
{
    return m_Timers[1].Active != 0;
}

// Retail: 0x062e8860
bool SystemManagerTimerTable::IsTimer2Active() const
{
    return m_Timers[2].Active != 0;
}

// Retail: 0x062e8830
bool SystemManagerTimerTable::IsTimer3Active() const
{
    return m_Timers[3].Active != 0;
}

// Retail: 0x062e8850
bool SystemManagerTimerTable::IsTimer4Active() const
{
    return m_Timers[4].Active != 0;
}

// Retail: 0x062e8840
bool SystemManagerTimerTable::IsTimer5Active() const
{
    return m_Timers[5].Active != 0;
}

// Retail: 0x062e7400
IObjRW* SystemManagerTimerTable::FindObjectDockingAtBase(IObjInspect const* baseIface) const
{
    if (baseIface == nullptr)
        return nullptr;

    // OBJ_MOON | OBJ_PLANET.
    if ((GetObjectTypeOrZero(baseIface) & 0x3) == 0)
        return nullptr;

    unsigned baseID = 0;
    baseIface->GetBase(baseID); // the result is ignored

    ObjDBCursor iterState(0x20u); // OBJ_DOCKING_RING

    IObjDB* const objDB = m_ObjectDB;

    IObjRW* candidate = objDB->GetNext(&iterState);
    while (candidate != nullptr)
    {
        unsigned dockTarget = 0; // zeroed before every call
        candidate->GetDockTarget(dockTarget);
        if (dockTarget == baseID)
            return candidate;

        candidate = objDB->GetNext(&iterState);
    }
    return nullptr;
}

// Guard order as retail. 18 callers in the behaviours.
// Retail: 0x062e74a0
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

// Callers pass their own filter masks: ClassifyShipObstaclePhase (ObstacleAvoidance.cpp) and
// the loot behavior.
// Retail: 0x062e74e0
bool SystemManagerTimerTable::GetOwnScanList(ScanList const*& outList, unsigned filterMask)
{
    // No test on m_Owner itself; the watched own ship is the only gate.
    CWatchable const* const listHandle = m_Owner->Watcher.Target();
    if (listHandle == nullptr)
        return false;
    IObjRW* const providerBase = ObjRwFromWatchable(listHandle);
    if (providerBase == nullptr)
        return false;

    // The original clears flag bits of an uninitialised out-buffer before the call
    // overwrites it; here it starts zeroed.
    EquipStatus scratch{};
    providerBase->GetEquipmentStatus(scratch, m_ScannerEquipID);

    if ((scratch.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
        return false;

    // The owner object is resolved again here with no null test, as in the original.
    IObjRW* const providerBase2 = m_Owner->OwnerObject();

    int const result = providerBase2->GetScanlist(outList, filterMask, m_KeepCache != 0);
    return result == 0;
}

// See Behavior.h. Each needs m_BestValueSoFar > 0, then is true on less or equal (false on
// greater or unordered).
// Retail: 0x062e8910
bool SystemManagerTimerTable::IsMissileWithinEvadeBreakTime() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeBreakMissileReactionTime;
}

// Retail: 0x062e8940
bool SystemManagerTimerTable::IsMissileWithinEvadeSlideTime() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeSlideMissileReactionTime;
}

// Retail: 0x062e8970
bool SystemManagerTimerTable::IsMissileWithinEvadeAfterburnTime() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeAfterburnMissileReactionTime;
}

// Retail: 0x062e6af0
void SystemManagerTimerTable::Construct()
{
    // Every member starts at zero: m_BestCandidateWatcher through its constructor, the others
    // here or in the steps below.
    m_ObjectDB = nullptr;
    m_Owner = nullptr;
    m_ScannerEquipID = 0;
    m_Targets = AITargetVector{};
    m_Built = 0;
    m_KeepCache = 0;
    m_DecayRate = 0.0f;
    m_Level = 0.0f;
    Reserved0xDC = 0;
    Gap0xF0 = 0;

    SustainedThresholdTimer* const timers = this->m_Timers;
    for (int i = 0; i < 11; ++i)
    {
        timers[i].Active = 0;
        timers[i].TriggerThreshold = 100.0f;
        timers[i].Duration = 1.0f;
        timers[i].Accumulator = 0.0f;
    }

    m_DecayScale = 0.5f;

    // An empty, self-referential circular-list sentinel head (raw storage, no constructor runs).
    SystemManagerTimerListNode* const node =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    node->Next = node;
    node->Prev = node;
    m_ListHeadNode = node;
    m_ListCount = 0;

    m_BestValueSoFar = 3.402823466e38f; // FLT_MAX
}

// Called by IBehaviorManager's destructor on the timer list, a std::list whose node is
// {Next, Prev, BaseWatcher}.
// Retail: 0x062d4c90
void SystemManagerTimerTable::DestroyTimerList()
{
    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* node = head->Next;
    while (node != head)
    {
        SystemManagerTimerListNode* const next = node->Next;
        SystemManagerTimerListNode* const prev = node->Prev;
        prev->Next = next;
        next->Prev = prev;
        node->Watcher.~BaseWatcher();
        ::operator delete(node);
        --m_ListCount;
        node = next;
    }
    ::operator delete(head);
    m_ListHeadNode = nullptr;
    m_ListCount = 0;
}

// Retail: 0x062d2700
SystemManagerTimerTable::~SystemManagerTimerTable()
{
    DestroyTimerList();
    ::operator delete(m_Targets.Begin);
    m_Targets.Begin = nullptr;
    m_Targets.End = nullptr;
    m_Targets.Cap = nullptr;
}

// Sole caller: IBehaviorManager::OnEvent case 6, with the event's data -- the {owner id,
// missile id} block Server's StarSystem::CreateGuided sends. The data is not an object: the
// missile is looked up by id.
// Retail: 0x062e8720
void SystemManagerTimerTable::AppendTimerListEntry(void* source)
{
    if (source == nullptr)
        return;

    // The m_ObjectDB set by SystemManager::SetSharedListHead; not null-tested, as in retail.
    BehaviorMissileLaunchedEvent const* const launch = static_cast<BehaviorMissileLaunchedEvent const*>(source);
    IObjRW* const candidate = m_ObjectDB->FindByID(&launch->MissileID);

    // The original also tests the watchable it converts candidate to, which cannot be null
    // then.
    BaseWatcher scratch;
    if (candidate != nullptr)
        scratch.Set(candidate);

    // std::list _Buynode(Head, Head->Prev): a null Prev means the new node itself.
    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* prev = head->Prev;

    SystemManagerTimerListNode* const newNode =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    newNode->Next = head;
    if (prev == nullptr)
        prev = newNode;
    newNode->Prev = prev;
    head->Prev = newNode;
    newNode->Prev->Next = newNode;

    // The watcher constructor overload that takes scratch's watched pointer.
    CWatchable* scratchTarget = const_cast<CWatchable*>(scratch.Target());
    new (&newNode->Watcher) BaseWatcher(&scratchTarget);

    ++m_ListCount;

    scratch.Set(nullptr);
}

// candidate is the BehaviorDamageEvent of IBehaviorManager::OnEvent case 0.
// Retail: 0x062e86d0
void SystemManagerTimerTable::AccumulateTimerLevel(void* candidate)
{
    // Only the parameter is tested; m_Owner and its SelfTarget.Iface are dereferenced blind.
    if (candidate == nullptr)
        return;
    BehaviorDamageEvent const* const damage = static_cast<BehaviorDamageEvent const*>(candidate);

    int const currentID = (int)m_Owner->SelfTarget.Iface->GetID();

    int const candidateID = (int)damage->ObjID;
    int const candidateState = damage->Cause;

    if (candidateID == currentID && 1 < candidateState && candidateState < 8)
    {
        float value;
        value = damage->Damage;
        m_Level += value;
    }
}

// The original re-tests best > 0 before each of the three compares; the answer cannot
// change, so one test suffices. Each compare is true on less or equal. m_Owner is read without
// a check.
// Retail: 0x062e8870
bool SystemManagerTimerTable::HasMissileReactionTarget() const
{
    float const best = m_BestValueSoFar;
    if (!(best > 0.0f))
        return false;

    pub::AI::Personality::MissileReactionStruct const& reaction = m_Owner->PersonalityData.MissileReaction;
    return best <= reaction.EvadeBreakMissileReactionTime || best <= reaction.EvadeSlideMissileReactionTime ||
           best <= reaction.EvadeAfterburnMissileReactionTime;
}

// m_DecayRate is the maximum shield plus the maximum hit points.
// Retail: 0x062e6c60
bool SystemManagerTimerTable::Arm(SystemManager* owner)
{
    if (owner == nullptr)
        return false;

    if (!IsWatcherLive(owner->Watcher))
        return false;

    this->m_Owner = owner;

    // Retail re-reads the watcher here.
    IObjRW* const object = owner->OwnerObject();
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
// Rebuilds the timer thresholds from the personality. Each slot gets
// TriggerThreshold = <percent> * m_DecayRate and Duration = <time> (1.0f for slots 0-2).
// ============================================================================
// Retail: 0x062e72d0
bool SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality()
{
    SystemManager* const sys = m_Owner;
    if (sys == nullptr)
        return true;

    pub::AI::Personality const& p = sys->PersonalityData;
    pub::AI::Personality::DamageReactionStruct const& d = p.DamageReaction;
    pub::AI::Personality::FormationUseStruct const& f = p.FormationParams;

    float const scale = m_DecayRate;

    SustainedThresholdTimer* const timers = this->m_Timers;

    timers[0].TriggerThreshold = d.EvadeBreakDamageTriggerPercent * scale;
    timers[0].Duration = 1.0f;

    timers[1].TriggerThreshold = d.EvadeDodgeMoreDamageTriggerPercent * scale;
    timers[1].Duration = 1.0f;

    timers[2].TriggerThreshold = d.BrakeReverseDamageTriggerPercent * scale;
    timers[2].Duration = 1.0f;

    timers[3].TriggerThreshold = d.EngineKillFaceDamageTriggerPercent * scale;
    timers[3].Duration = d.EngineKillFaceDamageTriggerTime;

    timers[4].TriggerThreshold = d.AfterburnerDamageTriggerPercent * scale;
    timers[4].Duration = d.AfterburnerDamageTriggerTime;

    timers[5].TriggerThreshold = d.RollDamageTriggerPercent * scale;
    timers[5].Duration = d.RollDamageTriggerTime;

    timers[6].TriggerThreshold = d.FireGunsDamageTriggerPercent * scale;
    timers[6].Duration = d.FireGunsDamageTriggerTime;

    timers[7].TriggerThreshold = d.DropMinesDamageTriggerPercent * scale;
    timers[7].Duration = d.DropMinesDamageTriggerTime;

    timers[8].TriggerThreshold = d.FireMissilesDamageTriggerPercent * scale;
    timers[8].Duration = d.FireMissilesDamageTriggerTime;

    timers[9].TriggerThreshold = f.BreakFormationDamageTriggerPercent * scale;
    timers[9].Duration = f.BreakFormationDamageTriggerTime;

    timers[10].TriggerThreshold = f.BreakApartFormationDamageTriggerPercent * scale;
    timers[10].Duration = f.BreakApartFormationDamageTriggerTime;

    return true;
}

// ============================================================================
// The missile-reaction candidate scan.
// The nearest closing candidate within EvadeMissileDistance wins; the tail then
// computes a time-to-impact estimate:
//     BestDistance / (|CandidateVel| - |OwnerVel| * dot(norm OwnerVel, norm CandidateVel))
// kept unrounded, and commits it to m_BestValueSoFar only when strictly less than
// the previous value and strictly greater than zero (unordered fails both).
// SystemManagerTimerTable::HasMissileReactionTarget compares that against three
// MissileReaction time thresholds. The owner's GetVelocity is called twice in the tail, as
// in the original; the values are identical.
// ============================================================================
// Retail: 0x062e6d40
void SystemManagerTimerTable::UpdateCandidateScan(float /*UnusedArg*/)
{
    m_BestCandidateWatcher.Set(nullptr);

    float const NO_CANDIDATE = 3.402823466e38f;      // FLT_MAX

    // Only m_ListCount is tested; m_Owner is dereferenced unguarded inside the loop.
    if (m_ListCount == 0)
    {
        m_BestValueSoFar = NO_CANDIDATE;
        return;
    }

    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* cur = head->Next;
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
        CWatchable const* const watched = cur->Watcher.Target();

        // A dead watcher target is gone: unlink, destroy, free and keep walking -- the list's
        // garbage collector.
        if (!IsLiveWatchable(watched))
        {
            SystemManagerTimerListNode* const next = cur->Next;
            SystemManagerTimerListNode* const prev = cur->Prev;
            prev->Next = next;
            next->Prev = prev;
            cur->Watcher.~BaseWatcher();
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
            owner->SelfTarget.RefreshPos();

            Vector const& candidatePos = candidate->GetPosition();
            Vector delta;
            Vec3Assign(&delta,
                owner->SelfTarget.CachedPos.x - candidatePos.x,
                owner->SelfTarget.CachedPos.y - candidatePos.y,
                owner->SelfTarget.CachedPos.z - candidatePos.z);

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

                float const maxRange = owner->PersonalityData.MissileReaction.EvadeMissileDistance;

                if (distance < maxRange && distance < bestDistance)
                {
                    bestDistance = (float)distance;
                    bestCandidateVelocity = candidate->GetVelocity();
                    m_BestCandidateWatcher.Set(watched);
                    found = true;
                }
            }

            cur = cur->Next;
        }

        if (m_ListCount == 0 || cur == head)
            break;
    }

    // m_Owner and its Iface are dereferenced blind below.
    if (!found)
    {
        m_BestValueSoFar = NO_CANDIDATE;
        return;
    }

    // ---- the x87 tail (see the header comment) ----
    Vector ownerVelocity = this->m_Owner->SelfTarget.Iface->GetVelocity();

    Vector ownerDirection;
    Vector candidateDirection;
    (void)VecNormalize3(&ownerVelocity, &ownerDirection);
    (void)VecNormalize3(&bestCandidateVelocity, &candidateDirection);
    float const dot = ClampedDot3(ownerDirection, candidateDirection);

    // GetVelocity() is called a second time, as in the original.
    ownerVelocity = this->m_Owner->SelfTarget.Iface->GetVelocity();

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
// deltaTime is passed through to the candidate scan, which does not read it.
// ============================================================================
// Retail: 0x062e7010
void SystemManagerTimerTable::Update(float deltaTime)
{
    UpdateCandidateScan(deltaTime);

    // Every timer slot steps against the current level.
    for (int slot = 0; slot < 11; ++slot)
        (void)m_Timers[slot].Update(deltaTime, m_Level);

    // Decay only while the old m_Level is positive. The unrounded difference is tested, so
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
// FindClosestObstacleToAvoid, the "pick the obstacle worth dodging" scan, and
// HasTargetInForwardArc.
// ============================================================================


// Helpers local to this file.
namespace
{
    // Never written in the original; read only by
    // SystemManagerTimerTable::FindClosestObstacleToAvoid, twice, to scale a radius before a
    // collision test.
    float const AI_OBSTACLE_RADIUS_SCALE = 1.0f;

    // GetScanlist's type mask and the per-candidate type re-test.
    unsigned const AVOID_SCAN_TYPE_MASK = 0x207f8010;

    // The owner's own AITarget. Duplicates AITargetList.cpp's
    // OwnerElementOf(), which has internal linkage there.
    AITarget* AITargetOwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }
} // namespace

// See AISteerInternal.h for the reject tests and the two geometry arms.
// Retail: 0x062e7a30
IObjInspect* SystemManagerTimerTable::FindClosestObstacleToAvoid(unsigned excludeID,
                                                                 unsigned typeMask)
{
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = AITargetOwnerElementOf(sys);

    // ---- too slow to need to dodge anything ----
    Vector const ownerVelocity = ownerElem->Iface->GetVelocity();
    // The rounded Speed is used later, but the test compares the unrounded length
    // (unordered continues).
    double const speedExact = LengthX87(ownerVelocity);
    float const speed = (float)(speedExact);
    if (speedExact < 5.0)
        return nullptr;

    // ---- the owner's frame and swept radius ----
    Transform const& ownerXform = ownerElem->Iface->GetTransform();
    ownerElem->RefreshPos();
    float const ownerRadiusScaled = ownerElem->CachedRadius * AI_OBSTACLE_RADIUS_SCALE;

    // GetNegatedIfaceDirection returns the negated column 2 of the rotation -- this module's "forward",
    // so the dot test below reads as "is the candidate ahead".
    Vector heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&heading, sys->OwnerObject());

    // ---- engine-readiness gate ----
    // 0.5 is a double, so the product is evaluated in double; a NaN
    // readiness goes on.
    double const readiness =
        (double)(Behavior_GetSpeed(sys->OwnerObject(), 1.0f,
                                                         THRUST_EQUIP_TRADELANE)) * 0.5;
    if (readiness <= 1.0)
        return nullptr;

    // ---- the look-ahead horizon ----
    // `stopping distance / speed + 6 seconds` is a time; reach is how far the ship travels in
    // it. lookAheadTime is the rounded value, but reachSq is built from the unrounded time and
    // rounded once.
    double const lookAheadTimeExact =
        (double)(Behavior_QueryChainedRadiusEffect(sys->OwnerObject(), 0.0f,
                                                              THRUST_EQUIP_TRADELANE)) / speed
        + 6.0;
    float const lookAheadTime = (float)(lookAheadTimeExact);
    double const reach = lookAheadTimeExact * speed;
    float const reachSq = (float)(reach * reach);

    // ---- the owner's own archetype box, inflated ----
    // Interleaved {MinX, MaxX, MinY, MaxY, MinZ, MaxZ}, the Aabb layout
    // TransformedBoxesIntersect takes. The original leaves the six values uninitialised when
    // GetArchetypeExtents fails and still uses them; here they start at zero. The watcher
    // target is not null-tested, as in the original.
    float ownerBox[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    {
        Vector ownerMin{ 0.0f, 0.0f, 0.0f };
        Vector ownerMax{ 0.0f, 0.0f, 0.0f };
        if (sys->OwnerObject()->GetArchetypeExtents(ownerMin, ownerMax) == 0)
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
    sys->OwnerObject()->GetFormationLeader(ownerFormationLeader);

    // ---- the scanner, and its scan list ----
    // The one watcher read that is guarded.
    IObjRW* const scanner = sys->OwnerObject();
    if (scanner == nullptr)
        return nullptr;

    // The original only clears flag bits of an uninitialised EquipStatus; only
    // EQUIP_STATUS_FLAG_DESTROYED is read and that clear covers it, so zero-initialising is
    // equivalent (as in SystemManagerTimerTable::BuildAITargetList).
    EquipStatus status = {};

    ScanList const* list = nullptr;
    scanner->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) == 0)
    {
        // A destroyed scanner leaves List null: "no obstacle". No null test on the watcher
        // target, as in retail.
        sys->OwnerObject()->GetScanlist(list, AVOID_SCAN_TYPE_MASK, m_KeepCache != 0);
    }
    if (list == nullptr)
        return nullptr;

    // ---- one pass over the scanner's contacts ----
    // Count is compared unsigned and re-read every iteration, as in retail.
    IObjInspect* result = nullptr;
    float bestDistance = 1.0e12f;

    // One scratch record, re-Init()ed per candidate and zero-filled once, as
    // SystemManagerTimerTable::BuildAITargetList does.
    AITarget candidate;
    std::memset(&candidate, 0, sizeof(candidate));

    for (unsigned index = 0; index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW* const candidateObj =
            WatchedObject(list->GetEntries()[index]);
        if (candidateObj == nullptr)
            continue;

        // The owner is the attitude reference, the contact becomes candidate.Iface.
        candidate.Init(sys->OwnerObject(), candidateObj);

        // The caller's own type filter.
        if ((candidate.GetFlags() & typeMask) == 0)
            continue;

        candidate.RefreshPos();

        // Is it ahead? Kept when in the forward half-space (reject on a strict dot < 0). The
        // sum stays unrounded in retail's operand order.
        Vector const toCandidate = Sub(candidate.CachedPos, ownerXform.translation);
        double const aheadDot =
            ((double)(heading.x) * toCandidate.x + (double)(heading.z) * toCandidate.z) +
            (double)(heading.y) * toCandidate.y;
        if (aheadDot < 0.0)
            continue;

        // Inside the look-ahead? Reject on a strict toCandidateLenSq > reachSq (unrounded vs
        // float).
        double const toCandidateLenSq =
            ((double)(toCandidate.x) * toCandidate.x + (double)(toCandidate.z) * toCandidate.z) +
            (double)(toCandidate.y) * toCandidate.y;
        if (toCandidateLenSq > reachSq)
            continue;

        if (candidate.Iface->GetID() == excludeID)
            continue;

        // Never dodge yourself. Retail asks the owner first, then the candidate; order kept
        // because both are virtual calls.
        {
            unsigned const ownerID = ownerElem->Iface->GetID();
            unsigned const candidateID = candidate.Iface->GetID();
            if (candidateID == ownerID)
                continue;
        }

        // The scan-list mask re-applied; the scanner can return contacts outside it.
        if ((candidate.GetFlags() & AVOID_SCAN_TYPE_MASK) == 0)
            continue;

        // Too big to dodge (planets, stations): reject on a strict radius > 1000.
        candidate.RefreshPos();
        if (candidate.CachedRadius > 1000.0f)
            continue;

        // ---- pick the geometry arm and the horizon ----
        float effectiveTime = lookAheadTime;
        // Bit 29 of the type flags.
        bool useBoxTest = ((candidate.GetFlags() >> 29) & 1) != 0;

        IObjRW* candidateLeader = nullptr;
        candidate.Iface->GetFormationLeader(candidateLeader);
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
                effectiveTime = 0.3f;
            }
        }

        // ---- both bodies' travel over the horizon ----
        candidate.RefreshPos();
        Vector const candidatePos = candidate.CachedPos;
        Vector const candidateVelocity = candidate.Iface->GetVelocity();
        float const ownerTravel = effectiveTime * speed;
        // The unrounded length times effectiveTime, rounded once.
        float const candidateTravel =
            (float)(LengthX87(candidateVelocity) * effectiveTime);
        // Retail stores both travels negated; kept positive here with the sign moved to the
        // use sites.

        bool wouldCollide = false;
        if (useBoxTest)
        {
            // ---- oriented-box sweep ----
            Vector candidateMin{ 0.0f, 0.0f, 0.0f };
            Vector candidateMax{ 0.0f, 0.0f, 0.0f };
            // Unlike the owner's extents, a failing query here rejects the candidate.
            if (candidate.Iface->GetArchetypeExtents(candidateMin, candidateMax) != 0)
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

            Transform const& candidateXform = candidate.Iface->GetTransform();
            wouldCollide = TransformedBoxesIntersect(ownerXform, ownerBox,
                                                      candidateXform, candidateBox);

            ownerBox[4] = savedOwnerMinZ;
        }
        else
        {
            // ---- swept-sphere time of impact ----
            // GetAITargetEffectiveRadius has its only call site in the module here.
            float const candidateRadiusScaled =
                GetAITargetEffectiveRadius(&candidate) * AI_OBSTACLE_RADIUS_SCALE;

            // The candidate's forward (negated column 2), as for the owner.
            Transform const& candidateXform = candidate.Iface->GetTransform();
            Vector const candidateForward{ -candidateXform.rotation.e[0][2],
                                           -candidateXform.rotation.e[1][2],
                                           -candidateXform.rotation.e[2][2] };

            // Where each body ends up after effectiveTime on its current heading. candidateEnd
            // rounds twice (the scaled forward is built first); ownerEnd keeps each product
            // unrounded and rounds the sum once.
            Vector const candidateEnd = Add(candidatePos, Scale(candidateForward, candidateTravel));
            Vector const ownerEnd{
                (float)((double)(heading.x) * ownerTravel + ownerXform.translation.x),
                (float)((double)(heading.y) * ownerTravel + ownerXform.translation.y),
                (float)((double)(heading.z) * ownerTravel + ownerXform.translation.z) };

            // impactTime is never read; only the boolean is used.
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
        // The fast length CmnAiSteer::InlineFastLength. The new best must be
        // strictly nearer; ties and NaN keep the earlier candidate.
        double const dx = (double)(candidatePos.x) - ownerXform.translation.x;
        double const dy = (double)(candidatePos.y) - ownerXform.translation.y;
        double const dz = (double)(candidatePos.z) - ownerXform.translation.z;
        double const separationSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = InlineFastLength(separationSq);
        if (distance < bestDistance)
        {
            bestDistance = (float)(distance);
            result = candidate.Iface;
        }
    }

    return result;
}

// Retail: 0x062e8400
bool SystemManagerTimerTable::HasTargetInForwardArc(float maxAngle, float maxRange)
{
    // The loop re-reads End on every pass.
    AITargetVector* const list = BuildAITargetList();
    for (AITarget* elem = list->Begin; elem != list->End; ++elem)
    {
        if ((elem->GetFlags() & OBJ_SHIP_MASK) == 0)
            continue;

        elem->RefreshPos();
        AITarget* const own = &m_Owner->SelfTarget;
        own->RefreshPos();

        Vector d;
        d.x = own->CachedPos.x - elem->CachedPos.x;
        d.y = own->CachedPos.y - elem->CachedPos.y;
        d.z = own->CachedPos.z - elem->CachedPos.z;

        // The rounded dot is kept for the cosine below; the unrounded one must be
        // strictly positive.
        Matrix const& ownRotA = own->Iface->GetTransform().rotation;
        Vector const ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        double const dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        float const dotF = (float)dot;
        if (!(dot > 0.0))
            continue;

        double const distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (!((double)maxRange * maxRange > distSq))
            continue;

        Vector const velocity = elem->Iface->GetVelocity();
        double const speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (!(speedSq > 100.0))
            continue;

        // Headings nearly parallel: dot strictly above 0.95f.
        Matrix const& ownRotB = own->Iface->GetTransform().rotation;
        Vector const ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        Matrix const& tgtRot = elem->Iface->GetTransform().rotation;
        Vector const tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        double const heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (!(heading > (double)0.95f))
            continue;

        // Only a hostile attitude (<= -0.6f) goes on.
        float attitude;
        float reverseAttitude;
        elem->GetCachedRange(&attitude, &reverseAttitude);
        if (!(attitude <= -0.6f))
            continue;

        // cos = dotF / |d| capped at 1.0f and rounded; inside maxAngle returns true.
        double const ratio = (double)dotF / std::sqrt(distSq);
        float const cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (std::acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}
