// SystemManagerTimerTable: the AI's target list and threat timer table (SystemManager+0x34),
// with the sustained-threshold timers, the candidate scan, the missile-reaction tests and
// FindClosestObstacleToAvoid.
//
// The class is declared in common_systemmanager.h; the hostile candidate list it builds is in
// common_aitargetlist.cpp.
//
// Retail: Common.dll (062e6af0..062e8970).

#include "common_systemmanager.h"
#include "AI/common_behavior.h" // SystemManagerTimerTable::MissileWithinReaction00/04/08 declarations
#include "common_iface.h"   // IObjRW, IObjInspect::get_id
#include "common_cobjdb.h"  // IObjDB::FindById
#include "common_aisteer.h" // SustainedThresholdTimer
#include "common_misc.h"
#include "common_cobject.h"
#include "dacom.h"
#include "AI/common_aisteer_internal.h" // CmnAiSteer helpers
#include "x86math.h"
#include "common_csys.h"
#include "common_physys.h"
#include "common_cequip.h"
#include "common_pathfind.h"
#include "common_spatial.h"
#include "x87_trig.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// The six SustainedThresholdTimer Active bytes (Timers at +0x28, stride 0x10).

// FUN_062e8810 ([ECX+0x28])
bool SystemManagerTimerTable::IsTimer0Active() const
{
    return Timers[0].Active != 0;
}

// FUN_062e8820 ([ECX+0x38])
bool SystemManagerTimerTable::IsTimer1Active() const
{
    return Timers[1].Active != 0;
}

// FUN_062e8860 ([ECX+0x48])
bool SystemManagerTimerTable::IsTimer2Active() const
{
    return Timers[2].Active != 0;
}

// FUN_062e8830 ([ECX+0x58])
bool SystemManagerTimerTable::IsTimer3Active() const
{
    return Timers[3].Active != 0;
}

// FUN_062e8850 ([ECX+0x68])
bool SystemManagerTimerTable::IsTimer4Active() const
{
    return Timers[4].Active != 0;
}

// FUN_062e8840 ([ECX+0x78])
bool SystemManagerTimerTable::IsTimer5Active() const
{
    return Timers[5].Active != 0;
}

// FUN_062e74a0. Guard order as retail. 18 callers in the behaviours.
IObjRW* SystemManagerTimerTable::FindVerifiedObject(unsigned const* Id) const
{
    if (*Id == 0)
        return nullptr;

    IObjDB* const Db = ObjectDb;
    if (Db == nullptr)
        return nullptr;

    IObjRW* const Found = Db->FindById(Id);
    if (Found == nullptr)
        return nullptr;

    if (Found->get_id() != *Id)
        return nullptr;

    return Found;
}


// FUN_062e8910 / 062e8940 / 062e8970 -- see common_behavior.h. Each needs Best > 0, then is
// true on less or equal (false on greater or unordered).
bool SystemManagerTimerTable::MissileWithinReaction00() const
{
    float const Best = BestValueSoFar;
    if (!(Best > 0.0f))
        return false;
    return Best <= Owner->PersonalityData.MissileReaction.EvadeBreakMissileReactionTime;   // +0x17b4
}

bool SystemManagerTimerTable::MissileWithinReaction04() const
{
    float const Best = BestValueSoFar;
    if (!(Best > 0.0f))
        return false;
    return Best <= Owner->PersonalityData.MissileReaction.EvadeSlideMissileReactionTime;   // +0x17b8
}

bool SystemManagerTimerTable::MissileWithinReaction08() const
{
    float const Best = BestValueSoFar;
    if (!(Best > 0.0f))
        return false;
    return Best <= Owner->PersonalityData.MissileReaction.EvadeAfterburnMissileReactionTime;   // +0x17bc
}

// ============================================================================
// SystemManagerTimerTable -- FUN_062e6af0.
// ============================================================================
void SystemManagerTimerTable::Construct()
{
    std::memset(this, 0, sizeof(*this));

    SustainedThresholdTimer* const Timers = this->Timers;
    for (int i = 0; i < 11; ++i)
    {
        Timers[i].Active = 0;
        Timers[i].TriggerThreshold = 100.0f;
        Timers[i].Duration = 1.0f;
        Timers[i].Accumulator = 0.0f;
    }

    DecayScale = 0.5f;

    // An empty, self-referential circular-list sentinel head (operator new(0x10)).
    SystemManagerTimerListNode* const Node =
        static_cast<SystemManagerTimerListNode*>(::operator new(0x10));
    Node->Next = Node;
    Node->Prev = Node;
    ListHeadNode = Node;
    ListCount = 0;

    BestValueSoFar = 3.402823466e38f; // FLT_MAX
}

namespace
{
    // FUN_062d4c90, applied by IBehaviorManager's dtor to Timers+0xDC: a std::list whose node
    // is {Next, Prev, BaseWatcher}.
    void DestroySystemManagerTimerList(SystemManagerTimerTable* Self)
    {
        SystemManagerTimerListNode* const Head = Self->ListHeadNode;
        SystemManagerTimerListNode* Node = Head->Next;
        while (Node != Head)
        {
            SystemManagerTimerListNode* const Next = Node->Next;
            SystemManagerTimerListNode* const Prev = Node->Prev;
            Prev->Next = Next;
            Next->Prev = Prev;
            reinterpret_cast<BaseWatcher*>(Node->Watcher)->~BaseWatcher();
            ::operator delete(Node);
            --Self->ListCount;
            Node = Next;
        }
        ::operator delete(Head);
        Self->ListHeadNode = nullptr;
        Self->ListCount = 0;
    }
}

// FUN_062d2700
SystemManagerTimerTable::~SystemManagerTimerTable()
{
    reinterpret_cast<BaseWatcher*>(BestCandidateWatcherBytes)->set(nullptr);
    DestroySystemManagerTimerList(this);
    ::operator delete(Targets.Begin);
    Targets.Begin = nullptr;
    Targets.End = nullptr;
    Targets.Cap = nullptr;
}

// FUN_062e8720, thiscall (this = SystemManager+0x34), RET 4. Sole caller: IBehaviorManager::
// Slot00 case 6, with the event's Data -- the {OwnerId, missile id} block Server's
// StarSystem::create_guided sends. Data is not an object: the missile is looked up by id.
// Retail's SEH frame only tears down the scratch watcher on an exception; RAII does the same.
void SystemManagerTimerTable::AppendTimerListEntry(void* Source)
{
    if (Source == nullptr)
        return;

    // The ObjectDb set by SystemManager::SetSharedListHead (FUN_062e68e0); not null-tested, as
    // in retail.
    FBehaviorMissileLaunchedEvent const* const Launch = static_cast<FBehaviorMissileLaunchedEvent const*>(Source);
    IObjRW* const Candidate = ObjectDb->FindById(&Launch->MissileId);

    // Retail tests both Candidate and Candidate+8.
    BaseWatcher Scratch;
    if (Candidate != nullptr)
    {
        Watchable* const Target =
            reinterpret_cast<Watchable*>(reinterpret_cast<unsigned char*>(Candidate) + 8);
        if (Target != nullptr)
            Scratch.set(Target);
    }

    // std::list _Buynode(Head, Head->Prev): a null Prev means the new node itself.
    SystemManagerTimerListNode* const Head = ListHeadNode;
    SystemManagerTimerListNode* Prev = Head->Prev;

    SystemManagerTimerListNode* const NewNode =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    NewNode->Next = Head;
    if (Prev == nullptr)
        Prev = NewNode;
    NewNode->Prev = Prev;
    Head->Prev = NewNode;
    NewNode->Prev->Next = NewNode;

    // FUN_062ed070, the watcher copy-ctor overload reading Scratch's watched pointer.
    Watchable* ScratchTarget = const_cast<Watchable*>(Scratch.target());
    new (NewNode->Watcher) BaseWatcher(&ScratchTarget);

    ++ListCount;

    Scratch.set(nullptr);
}

// FUN_062e86d0. Candidate is the FBehaviorDamageEvent of IBehaviorManager::Slot00 case 0.
void SystemManagerTimerTable::AccumulateTimerLevel(void* Candidate)
{
    // Only the param is tested; Owner and its SelfTarget.Iface are dereferenced blind.
    if (Candidate == nullptr)
        return;
    FBehaviorDamageEvent const* const Damage = static_cast<FBehaviorDamageEvent const*>(Candidate);

    int const CurrentId = static_cast<int>(Owner->SelfTarget.Iface->get_id());

    int const CandidateId = static_cast<int>(Damage->ObjId);
    int const CandidateState = Damage->Cause;

    if (CandidateId == CurrentId && 1 < CandidateState && CandidateState < 8)
    {
        float Value;
        std::memcpy(&Value, &Damage->Damage, sizeof(float));
        Level += Value;
    }
}

// FUN_062e8870. Retail re-tests Best > 0 before each of the three compares; the answer cannot
// change, so one test suffices. Each compare is true on less or equal. Owner is read without
// a check.
bool SystemManagerTimerTable::HasMissileReactionTarget() const
{
    float const Best = BestValueSoFar;
    if (!(Best > 0.0f))
        return false;

    pub::AI::Personality::MissileReactionStruct const& Reaction = Owner->PersonalityData.MissileReaction;
    return Best <= Reaction.EvadeBreakMissileReactionTime || Best <= Reaction.EvadeSlideMissileReactionTime ||
           Best <= Reaction.EvadeAfterburnMissileReactionTime;
}

// FUN_062e6c60, RET 4; this = &Sys->Timers. DecayRate is MaxShield + MaxHitPts.
bool SystemManagerTimerTable::Arm(SystemManager* Owner)
{
    if (Owner == nullptr)
        return false;

    Watchable const* const WatcherTarget = Owner->Watcher.target();
    if (WatcherTarget == nullptr || reinterpret_cast<std::uintptr_t>(WatcherTarget) == 8)
        return false;

    this->Owner = Owner;

    // Retail re-reads the watcher here.
    IObjRW* const Object = ObjRwFromWatchable(const_cast<Watchable*>(Owner->Watcher.target()));
    // The scanner equipment id the AI target list rebuild is gated on.
    if (Object->find_equipment(&ScannerEquipId, 1, EquipTypeScanner) != 0)
        return false;

    float HitPts = 0.0f;
    float MaxHitPts = 0.0f;
    (void)Object->get_status(HitPts, MaxHitPts);

    float MaxShield = 0.0f;
    bool bShieldActive = false;
    (void)Object->get_shield_status(HitPts, MaxShield, bShieldActive);

    bBuilt = 0;
    bKeepCache = 0;
    DecayRate = MaxShield + MaxHitPts;

    return true;
}

// ============================================================================
// FUN_062e72d0 -- rebuild the timer thresholds from Personality. `this` is
// &SystemManager::Timers, not the ThrustManager (see common_systemmanager.h).
// Each slot gets TriggerThreshold = <percent> * DecayRate and Duration = <time>
// (1.0f for slots 0-2); the slot index follows from the write offset.
// ============================================================================
bool SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality()
{
    SystemManager* const Sys = Owner;
    if (Sys == nullptr)
        return true;

    pub::AI::Personality const& P = Sys->PersonalityData;
    pub::AI::Personality::DamageReactionStruct const& D = P.DamageReaction;
    pub::AI::Personality::FormationUseStruct const& F = P.FormationParams;

    float const Scale = DecayRate;

    SustainedThresholdTimer* const Timers = this->Timers;

    // Slot 0 (Personality +0x1770)
    Timers[0].TriggerThreshold = D.EvadeBreakDamageTriggerPercent * Scale;
    Timers[0].Duration = 1.0f;

    // Slot 1 (+0x1774)
    Timers[1].TriggerThreshold = D.EvadeDodgeMoreDamageTriggerPercent * Scale;
    Timers[1].Duration = 1.0f;

    // Slot 2 (+0x1798)
    Timers[2].TriggerThreshold = D.BrakeReverseDamageTriggerPercent * Scale;
    Timers[2].Duration = 1.0f;

    // Slot 3 (+0x1780 / +0x1784)
    Timers[3].TriggerThreshold = D.EngineKillFaceDamageTriggerPercent * Scale;
    Timers[3].Duration = D.EngineKillFaceDamageTriggerTime;

    // Slot 4 (+0x1790 / +0x1794)
    Timers[4].TriggerThreshold = D.AfterburnerDamageTriggerPercent * Scale;
    Timers[4].Duration = D.AfterburnerDamageTriggerTime;

    // Slot 5 (+0x1788 / +0x178c)
    Timers[5].TriggerThreshold = D.RollDamageTriggerPercent * Scale;
    Timers[5].Duration = D.RollDamageTriggerTime;

    // Slot 6 (+0x17a4 / +0x17a8)
    Timers[6].TriggerThreshold = D.FireGunsDamageTriggerPercent * Scale;
    Timers[6].Duration = D.FireGunsDamageTriggerTime;

    // Slot 7 (+0x1778 / +0x177c)
    Timers[7].TriggerThreshold = D.DropMinesDamageTriggerPercent * Scale;
    Timers[7].Duration = D.DropMinesDamageTriggerTime;

    // Slot 8 (+0x179c / +0x17a0)
    Timers[8].TriggerThreshold = D.FireMissilesDamageTriggerPercent * Scale;
    Timers[8].Duration = D.FireMissilesDamageTriggerTime;

    // Slot 9 (+0x17d4 / +0x17d8)
    Timers[9].TriggerThreshold = F.BreakFormationDamageTriggerPercent * Scale;
    Timers[9].Duration = F.BreakFormationDamageTriggerTime;

    // Slot 10 (+0x17dc / +0x17e0)
    Timers[10].TriggerThreshold = F.BreakApartFormationDamageTriggerPercent * Scale;
    Timers[10].Duration = F.BreakApartFormationDamageTriggerTime;

    return true;
}

// ============================================================================
// FUN_062e6d40 -- the missile-reaction candidate scan; `this` is &Timers.
// The nearest closing candidate within EvadeMissileDistance wins; the tail then
// computes a time-to-impact estimate:
//     BestDistance / (|CandidateVel| - |OwnerVel| * dot(norm OwnerVel, norm CandidateVel))
// kept unrounded, and commits it to BestValueSoFar only when strictly less than
// the previous value and strictly greater than zero (unordered fails both).
// SystemManagerTimerTable::HasMissileReactionTarget compares that against three
// MissileReaction time thresholds. Retail calls get_velocity on the owner twice
// in the tail (no CSE); the values are identical.
// ============================================================================
void SystemManagerTimerTable::UpdateCandidateScan(float /*UnusedArg*/)
{
    BaseWatcher* const BestWatcher =
        reinterpret_cast<BaseWatcher*>(BestCandidateWatcherBytes);

    BestWatcher->set(nullptr);

    float const kNoCandidate = 3.402823466e38f;      // FLT_MAX

    // Only ListCount is tested; Owner is dereferenced unguarded inside the loop.
    if (ListCount == 0)
    {
        BestValueSoFar = kNoCandidate;
        return;
    }

    SystemManagerTimerListNode* const Head = ListHeadNode;
    SystemManagerTimerListNode* Cur = Head->Next;
    if (Cur == Head)
    {
        BestValueSoFar = kNoCandidate;
        return;
    }

    bool bFound = false;
    float BestDistance = kNoCandidate;
    Vector BestCandidateVelocity = { 0.0f, 0.0f, 0.0f };

    while (true)
    {
        BaseWatcher* const NodeWatcher = reinterpret_cast<BaseWatcher*>(Cur->Watcher);
        Watchable const* const Watched = NodeWatcher->target();

        // A null (or literal 8) target is gone: unlink, destroy, free and keep walking --
        // the list's garbage collector.
        if (Watched == nullptr || reinterpret_cast<std::uintptr_t>(Watched) == 8)
        {
            SystemManagerTimerListNode* const Next = Cur->Next;
            SystemManagerTimerListNode* const Prev = Cur->Prev;
            Prev->Next = Next;
            Next->Prev = Prev;
            NodeWatcher->~BaseWatcher();             // FUN_062b57e0 with flag 0
            ::operator delete(Cur);
            --ListCount;
            Cur = Next;
        }
        else
        {
            IObjRW* const Candidate =
                ObjRwFromWatchable(const_cast<Watchable*>(Watched));

            SystemManager* const Owner = this->Owner;

            // Lazily cached centre/radius; Iface is not null-tested.
            if (Owner->SelfTarget.bPosValid == 0)
            {
                Owner->SelfTarget.bPosValid = 1;
                (void)Owner->SelfTarget.Iface->get_physical_radius(
                    Owner->SelfTarget.CachedRadius, Owner->SelfTarget.CachedPos);
            }

            Vector const& CandidatePos = Candidate->get_position();
            Vector Delta;
            Vec3Assign(&Delta,
                Owner->SelfTarget.CachedPos.x - CandidatePos.x,
                Owner->SelfTarget.CachedPos.y - CandidatePos.y,
                Owner->SelfTarget.CachedPos.z - CandidatePos.z);

            // Keep only candidates closing on the owner (strictly positive, unrounded dot).
            Vector const CandidateVelocity = Candidate->get_velocity();
            double const Along = ((double)Delta.z * CandidateVelocity.z +
                                  (double)Delta.y * CandidateVelocity.y) +
                                 (double)Delta.x * CandidateVelocity.x;

            if (Along > 0.0)
            {
                // Unrounded for both strict compares.
                double const Distance = std::sqrt(
                    ((double)Delta.z * Delta.z + (double)Delta.y * Delta.y) +
                    (double)Delta.x * Delta.x);

                // Personality+0x23C.
                float const MaxRange = Owner->PersonalityData.MissileReaction.EvadeMissileDistance;

                if (Distance < MaxRange && Distance < BestDistance)
                {
                    BestDistance = (float)Distance;
                    BestCandidateVelocity = Candidate->get_velocity();
                    BestWatcher->set(Watched);
                    bFound = true;
                }
            }

            Cur = Cur->Next;
        }

        if (ListCount == 0 || Cur == Head)
            break;
    }

    // Owner and its Iface are dereferenced blind below.
    if (!bFound)
    {
        BestValueSoFar = kNoCandidate;
        return;
    }

    // ---- the x87 tail (see the header comment) ----
    Vector OwnerVelocity = this->Owner->SelfTarget.Iface->get_velocity();

    Vector OwnerDirection;
    Vector CandidateDirection;
    (void)VecNormalize3(&OwnerVelocity, &OwnerDirection);
    (void)VecNormalize3(&BestCandidateVelocity, &CandidateDirection);
    float const Dot = ClampedDot3(OwnerDirection, CandidateDirection);

    // Retail calls get_velocity() a second time into the same slot.
    OwnerVelocity = this->Owner->SelfTarget.Iface->get_velocity();

    // Everything below stays on the x87 stack until the final store.
    double const CandidateSpeed = std::sqrt(
        ((double)BestCandidateVelocity.y * BestCandidateVelocity.y +
         (double)BestCandidateVelocity.z * BestCandidateVelocity.z) +
        (double)BestCandidateVelocity.x * BestCandidateVelocity.x);
    double const OwnerSpeed = std::sqrt(
        ((double)OwnerVelocity.z * OwnerVelocity.z +
         (double)OwnerVelocity.y * OwnerVelocity.y) +
        (double)OwnerVelocity.x * OwnerVelocity.x);

    double const ClosingRate = CandidateSpeed - OwnerSpeed * Dot;
    double const Estimate = BestDistance / ClosingRate;

    if (Estimate < BestValueSoFar && Estimate > 0.0)
        BestValueSoFar = (float)Estimate;
}

// ============================================================================
// FUN_062e7010; `this` is &Timers. DeltaTime is passed through to the candidate
// scan, which does not read it.
// ============================================================================
void SystemManagerTimerTable::Update(float DeltaTime)
{
    UpdateCandidateScan(DeltaTime);

    // FUN_062e6a20 eleven times: slots 0-7 inlined, 8-10 as real calls; identical bodies.
    for (int Slot = 0; Slot < 11; ++Slot)
        (void)Timers[Slot].Update(DeltaTime, Level);

    // Decay only while the old Level is positive. The unrounded difference is tested, so
    // only a strictly negative result clamps to 0.
    if (Level > 0.0f)
    {
        double const NewLevel = Level -
            (double)DecayScale * DecayRate * DeltaTime;
        Level = (float)NewLevel;
        if (NewLevel < 0.0)
            Level = 0.0f;
    }
}

using namespace CmnAiSteer;

// ============================================================================
// FAiTarget's two out-of-line methods, and the "pick the obstacle worth
// dodging" scan that uses them.
// ============================================================================


namespace
{
    // .data:DAT_063ec6b0 == 1.0f. Never written; read only by SystemManagerTimerTable::FindClosestObstacleToAvoid,
    // twice, to scale a radius before a collision test -- a tuning knob shipped at default.
    float const g_AiObstacleRadiusScale = 1.0f;

    // get_scanlist's `Type` and the per-candidate type re-test; retail spells it twice.
    unsigned const kAvoidScanTypeMask = 0x207f8010u;

    // SystemManager+0x14FC -- the owner's own FAiTarget. Duplicates common_aitargetlist.cpp's
    // OwnerElementOf(), which has internal linkage there.
    FAiTarget* AiTargetOwnerElementOf(SystemManager* Sys)
    {
        return &Sys->SelfTarget;
    }

    // SystemManagerTimerTable::FindClosestObstacleToAvoid re-derives this nine times (once per candidate in the loop)
    // rather than caching it; reproduced, since the watcher target can go null in between.
    IObjRW* AiOwnerObjectOf(SystemManager* Sys)
    {
        return ObjRwFromWatchable(const_cast<Watchable*>(Sys->Watcher.target()));
    }

    // Lazily cached type flags, inlined three times in SystemManagerTimerTable::FindClosestObstacleToAvoid. Unlike
    // FAiTarget::RefreshPos, the guard is raised after the vcall (as in the copies in
    // common_largeshipbehavior.cpp and common_aitargetlist.cpp). No null test on Iface.
    void RefreshAiTargetFlags(FAiTarget& Self)
    {
        if (Self.bFlagsValid != 0)
            return;
        Self.Iface->get_type(Self.CachedFlags);
        Self.bFlagsValid = 1;
    }
}

// FUN_062e7a30. See common_aisteer.h for the receiver identification, the inverted reject
// tests and the swapped geometry arms.
IObjInspect* SystemManagerTimerTable::FindClosestObstacleToAvoid(unsigned ExcludeId,
                                                                 unsigned TypeMask)
{
    SystemManager* const Sys = Owner;
    FAiTarget* const OwnerElem = AiTargetOwnerElementOf(Sys);

    // ---- too slow to need to dodge anything ----
    Vector const OwnerVelocity = OwnerElem->Iface->get_velocity();
    // The rounded Speed is used later, but the test compares the unrounded length
    // (unordered continues).
    double const SpeedExact = VectorLengthX87(OwnerVelocity);
    float const Speed = (float)(SpeedExact);
    if (SpeedExact < 5.0) // .rdata:063a078c
        return nullptr;

    // ---- the owner's frame and swept radius ----
    // Retail calls slot 4 (get_orientation), an /OPT:ICF fold of get_transform (see
    // common_iface.h), and reads the Transform off it.
    Transform const& OwnerXform = OwnerElem->Iface->get_transform();
    OwnerElem->RefreshPos(); // FUN_062c47c0
    float const OwnerRadiusScaled = OwnerElem->CachedRadius * g_AiObstacleRadiusScale;

    // FUN_062e6150 returns the negated column 2 of the rotation -- this module's "forward",
    // so the dot test below reads as "is the candidate ahead".
    Vector Heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&Heading, AiOwnerObjectOf(Sys));

    // ---- engine-readiness gate ----
    // 0.5 is the double at .rdata:0639df88, so the product is evaluated in double; a NaN
    // readiness goes on.
    double const Readiness =
        (double)(Behavior_GetSpeed(AiOwnerObjectOf(Sys), 1.0f,
                                                         ThrustEquipTradelane)) * 0.5;
    if (Readiness <= 1.0) // .rdata:0639a1d0
        return nullptr;

    // ---- the look-ahead horizon ----
    // FUN_062e59b0. `stopping distance / speed + 6 seconds` is a time; Reach is how far the
    // ship travels in it. LookAheadTime is the rounded image, but ReachSq is built from the
    // unrounded time and rounded once.
    double const LookAheadTimeExact =
        (double)(Behavior_QueryChainedRadiusEffect(AiOwnerObjectOf(Sys), 0.0f,
                                                              ThrustEquipTradelane)) / Speed
        + 6.0; // .rdata:063a07e0
    float const LookAheadTime = (float)(LookAheadTimeExact);
    double const Reach = LookAheadTimeExact * Speed;
    float const ReachSq = (float)(Reach * Reach);

    // ---- the owner's own archetype box, inflated ----
    // Interleaved {MinX, MaxX, MinY, MaxY, MinZ, MaxZ}, the Aabb layout
    // TransformedBoxesIntersect takes; 1.5f is .rdata:0639e6d0.
    // Deviation: retail leaves the six slots uninitialised when get_archetype_extents fails
    // (-5 without SurfaceExtentsPtr) and still uses them; the port zero-fills them. The
    // watcher target is not null-tested, as in retail.
    float OwnerBox[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    {
        Vector OwnerMin{ 0.0f, 0.0f, 0.0f };
        Vector OwnerMax{ 0.0f, 0.0f, 0.0f };
        if (AiOwnerObjectOf(Sys)->get_archetype_extents(OwnerMin, OwnerMax) == 0)
        {
            OwnerBox[0] = OwnerMin.x * 1.5f;
            OwnerBox[1] = OwnerMax.x * 1.5f;
            OwnerBox[2] = OwnerMin.y * 1.5f;
            OwnerBox[3] = OwnerMax.y * 1.5f;
            OwnerBox[4] = OwnerMin.z * 1.5f;
            OwnerBox[5] = OwnerMax.z * 1.5f;
        }
    }

    // ---- who the owner is flying formation with ----
    // No null test on the watcher target, as in retail.
    IObjRW* OwnerFormationLeader = nullptr;
    AiOwnerObjectOf(Sys)->get_formation_leader(OwnerFormationLeader);

    // ---- the scanner, and its scan list ----
    // The one watcher read retail guards.
    IObjRW* const Scanner = AiOwnerObjectOf(Sys);
    if (Scanner == nullptr)
        return nullptr;

    // FUN_062e8270 (EquipStatus's inlined ctor) only masks bitfields of an uninitialised
    // local; only bit 0x02 of Flags is read and that mask clears it, so zero-init is
    // equivalent (as in SystemManagerTimerTable::BuildAiTargetList).
    EquipStatus Status = {};

    ScanList const* List = nullptr;
    Scanner->get_equipment_status(Status, ScannerEquipId);
    if ((Status.Flags & EquipStatusFlagDestroyed) == 0)
    {
        // A destroyed scanner leaves List null: "no obstacle". No null test on the watcher
        // target, as in retail.
        AiOwnerObjectOf(Sys)->get_scanlist(List, kAvoidScanTypeMask, bKeepCache != 0);
    }
    if (List == nullptr)
        return nullptr;

    // ---- one pass over the scanner's contacts ----
    // Count is compared unsigned and re-read every iteration, as in retail.
    IObjInspect* Result = nullptr;
    float BestDistance = 1.0e12f;                   // 0x5368d4a5

    // Retail keeps one 0x88-byte scratch record on its frame and re-Init()s it per
    // candidate; zero-filled once here, as SystemManagerTimerTable::BuildAiTargetList does.
    FAiTarget Candidate;
    std::memset(&Candidate, 0, sizeof(Candidate));

    for (unsigned Index = 0; Index < (unsigned)List->Count; ++Index)
    {
        // Retail also re-tests the adjusted pointer (dead: only a literal 0x8 entry hits it).
        IObjRW* const CandidateObj =
            ObjRwFromWatchable(const_cast<Watchable*>(List->Entries[Index].target()));
        if (CandidateObj == nullptr)
            continue;

        // The owner is the attitude reference (+0x80), the contact goes in +0x84.
        Candidate.Init(AiOwnerObjectOf(Sys), CandidateObj);

        // The caller's own type filter.
        RefreshAiTargetFlags(Candidate);
        if ((Candidate.CachedFlags & TypeMask) == 0)
            continue;

        Candidate.RefreshPos();

        // Is it ahead? Kept when in the forward half-space (reject on a strict dot < 0). The
        // sum stays unrounded in retail's operand order.
        Vector const ToCandidate = Sub(Candidate.CachedPos, OwnerXform.Translation);
        double const AheadDot =
            ((double)(Heading.x) * ToCandidate.x + (double)(Heading.z) * ToCandidate.z) +
            (double)(Heading.y) * ToCandidate.y;
        if (AheadDot < 0.0) // .rdata:06399408
            continue;

        // Inside the look-ahead? Reject on a strict LenSq > ReachSq (unrounded vs float).
        double const ToCandidateLenSq =
            ((double)(ToCandidate.x) * ToCandidate.x + (double)(ToCandidate.z) * ToCandidate.z) +
            (double)(ToCandidate.y) * ToCandidate.y;
        if (ToCandidateLenSq > ReachSq)
            continue;

        if (Candidate.Iface->get_id() == ExcludeId)
            continue;

        // Never dodge yourself. Retail asks the owner first, then the candidate; order kept
        // because both are virtual calls.
        {
            unsigned const OwnerId = OwnerElem->Iface->get_id();
            unsigned const CandidateId = Candidate.Iface->get_id();
            if (CandidateId == OwnerId)
                continue;
        }

        // The scan-list mask re-applied; the scanner can return contacts outside it.
        RefreshAiTargetFlags(Candidate);
        if ((Candidate.CachedFlags & kAvoidScanTypeMask) == 0)
            continue;

        // Too big to dodge (planets, stations): reject on a strict radius > 1000.
        Candidate.RefreshPos();
        if (Candidate.CachedRadius > 1000.0f) // .rdata:063a0608
            continue;

        // ---- pick the geometry arm and the horizon ----
        RefreshAiTargetFlags(Candidate);
        float EffectiveTime = LookAheadTime;
        // Bit 29 of the type flags.
        bool bUseBoxTest = ((Candidate.CachedFlags >> 29) & 1u) != 0;

        IObjRW* CandidateLeader = nullptr;
        Candidate.Iface->get_formation_leader(CandidateLeader);
        if (CandidateLeader != nullptr && OwnerFormationLeader != nullptr)
        {
            // Retail asks the candidate's leader first.
            unsigned const CandidateLeaderId = CandidateLeader->get_id();
            unsigned const OwnerLeaderId = OwnerFormationLeader->get_id();
            if (CandidateLeaderId == OwnerLeaderId)
            {
                // A wingman in the same formation gets the tight box test over
                // a much shorter horizon -- you are supposed to fly close to it.
                bUseBoxTest = true;
                EffectiveTime = 0.3f; // 0x3e99999a
            }
        }

        // ---- both bodies' travel over the horizon ----
        Candidate.RefreshPos();
        Vector const CandidatePos = Candidate.CachedPos;
        Vector const CandidateVelocity = Candidate.Iface->get_velocity();
        float const OwnerTravel = EffectiveTime * Speed;
        // The unrounded length times EffT, rounded once.
        float const CandidateTravel =
            (float)(VectorLengthX87(CandidateVelocity) * EffectiveTime);
        // Retail stores both travels negated; kept positive here with the sign moved to the
        // use sites.

        bool bWouldCollide = false;
        if (bUseBoxTest)
        {
            // ---- oriented-box sweep ----
            Vector CandidateMin{ 0.0f, 0.0f, 0.0f };
            Vector CandidateMax{ 0.0f, 0.0f, 0.0f };
            // Unlike the owner's extents, a failing query here rejects the candidate.
            if (Candidate.Iface->get_archetype_extents(CandidateMin, CandidateMax) != 0)
                continue;

            // The box swept along its own local -Z. Retail does not apply the 1.5f inflation to
            // the candidate, only to the owner.
            float const CandidateBox[6] = {
                CandidateMin.x, CandidateMax.x,
                CandidateMin.y, CandidateMax.y,
                CandidateMin.z - CandidateTravel, CandidateMax.z
            };

            // The owner's swept Z minimum changes per candidate; retail saves and restores it.
            float const SavedOwnerMinZ = OwnerBox[4];
            OwnerBox[4] = SavedOwnerMinZ - OwnerTravel;

            // Slot 4 again (folded with get_transform).
            Transform const& CandidateXform = Candidate.Iface->get_transform();
            // Retail tests the result "== 1"; same thing for a bool.
            bWouldCollide = TransformedBoxesIntersect(OwnerXform, OwnerBox,
                                                      CandidateXform, CandidateBox);

            OwnerBox[4] = SavedOwnerMinZ;
        }
        else
        {
            // ---- swept-sphere time of impact ----
            // FUN_062e6070; its only call site in the module.
            float const CandidateRadiusScaled =
                GetAiTargetEffectiveRadius(&Candidate) * g_AiObstacleRadiusScale;

            // The candidate's forward (negated column 2, FUN_062c5a70), as for the owner.
            Transform const& CandidateXform = Candidate.Iface->get_transform();
            Vector const CandidateForward{ -CandidateXform.Rotation.E[0][2],
                                           -CandidateXform.Rotation.E[1][2],
                                           -CandidateXform.Rotation.E[2][2] };

            // Where each body ends up after EffectiveTime on its current heading. CandidateEnd
            // rounds twice (FUN_0628b030 builds the scaled forward first); OwnerEnd keeps each
            // product unrounded and rounds the sum once.
            Vector const CandidateEnd = Add(CandidatePos, Scale(CandidateForward, CandidateTravel));
            Vector const OwnerEnd{
                (float)((double)(Heading.x) * OwnerTravel + OwnerXform.Translation.x),
                (float)((double)(Heading.y) * OwnerTravel + OwnerXform.Translation.y),
                (float)((double)(Heading.z) * OwnerTravel + OwnerXform.Translation.z) };

            // ImpactTime is never read; retail wants only the boolean.
            float ImpactTime = 0.0f;
            bWouldCollide = SweptSphereCollisionTime(OwnerRadiusScaled,
                                                     OwnerXform.Translation, OwnerEnd,
                                                     CandidateRadiusScaled,
                                                     CandidatePos, CandidateEnd,
                                                     &ImpactTime);
        }

        if (!bWouldCollide)
            continue;

        // ---- nearest wins ----
        // Retail's inlined fast length (CmnAiSteer::InlineFastLength). The new best must be
        // strictly nearer; ties and NaN keep the earlier candidate.
        double const Dx = (double)(CandidatePos.x) - OwnerXform.Translation.x;
        double const Dy = (double)(CandidatePos.y) - OwnerXform.Translation.y;
        double const Dz = (double)(CandidatePos.z) - OwnerXform.Translation.z;
        double const SeparationSq = (Dz * Dz + Dy * Dy) + Dx * Dx;
        double const Distance = InlineFastLength(SeparationSq);
        if (Distance < BestDistance)
        {
            BestDistance = (float)(Distance);
            Result = Candidate.Iface;
        }
    }

    return Result;
}
