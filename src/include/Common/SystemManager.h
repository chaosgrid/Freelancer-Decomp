// SystemManager: the AI core of Common.dll that sits behind IBehaviorManager, with the helpers it
// embeds (ThrustManager, the AITarget cache record, the timer table, gun groups, repair and
// shield helpers).
//
// AITarget is the AI-target cache record; one is embedded in SystemManager as SelfTarget for
// the ship itself. The steering helpers are in AISteer.h and the ideas in
// src/Game/Common/AI/Ideas/.
//
// Retail: Common.dll, class SystemManager.

#pragma once

#include "Exports.h"
#include "PubAI.h"
// CTargetManager (SystemManager::Targeting, by value). IObjInspectImpl.h includes this header
// right after CTargetManager's definition, so whichever of the two a translation unit names
// first, CTargetManager is complete before SystemManager is read.
#include "IObjInspectImpl.h"
#include "Common/IBehaviorManager.h"
#include "Common/TargetManager.h"

#include <cstddef>

class SystemManager;    // forward decl: SystemManagerTimerTable::m_Owner back-pointer
class IBehaviorManager; // forward decl: SystemManager::Owner back-pointer (pointer-only use here)
struct IObjDB;          // IObjDB.h -- SystemManager::ObjectDB (pointer-only use here)
struct IObjInspect;     // IObjInspectImpl.h -- AITarget's two interface pointers

// ============================================================================
// AITarget -- the AI-target cache record. One instance is embedded in SystemManager as
// SelfTarget (the own ship); the timer table's m_Targets (built by
// SystemManagerTimerTable::BuildAITargetList) holds the others. Every cached slice is filled
// lazily from Iface on first use and guarded by its own byte; the owner clears all four
// guards once per tick (SystemManager::Init / SystemManager::Update, AITarget::Init for
// vector elements).
// ============================================================================
struct AITarget
{
    // Guarded by AttitudeValid: AttitudeRefIface->GetAttitudeTowardsSymmetrical(
    // CachedAttitude, Iface, CachedReverseAttitude) (AITarget::GetCachedRange). Both 0.0f when
    // either interface is null or the call fails. Consumers gate on `<= -0.6f` / `<= -0.2f`
    // (hostile enough).
    float CachedAttitude;
    float CachedReverseAttitude;

    // Guarded by FlagsValid: Iface->GetType(CachedFlags) (GetFlags).
    unsigned CachedFlags;

    // Guarded by PosValid: one Iface->GetPhysicalRadius(CachedRadius, CachedPos) call
    // (RefreshPos).
    Vector CachedPos;
    float CachedRadius;

    // Guarded by CornersValid: world-space bounding-box corners from
    // TransformBoundingBoxCorners over Iface's transform and extents.
    Vector CachedCorners[8];

    unsigned char AttitudeValid;
    unsigned char FlagsValid;
    unsigned char PosValid;
    unsigned char CornersValid;

    // AttitudeRefIface: the reference object the attitude pair is measured against (the list
    // owner's own ship). Iface: this record's object; every other slice comes from it.
    IObjInspect* AttitudeRefIface;
    IObjInspect* Iface;

    // Writes both interface pointers (attitude reference first) and clears
    // the four guards.
    void Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface);

    // The guard is raised after the vcall.
    unsigned GetFlags();

    // The guard is raised before the vcall. Most retail call sites inline it.
    void RefreshPos();

    // Its seven callers are in the IUStateGraph cluster; it lives here beside
    // the other AITarget accessors.
    //
    // Lazily caches the attitude pair CachedAttitude / CachedReverseAttitude behind
    // AttitudeValid, refreshed through AttitudeRefIface->GetAttitudeTowardsSymmetrical with
    // Iface passed through unchanged as the query's middle argument, and answers the pair in
    // outLow / outHigh. If AttitudeRefIface or Iface is null, or the call fails, both are
    // forced to 0.0f instead.
    void GetCachedRange(float* outLow, float* outHigh);
};

// The mode argument of ThrustManager::SetThrottle; any other value does nothing.
enum ThrottleMode
{
    THROTTLE_MODE_ENGINE = 0,   // the engine throttle, clamped to [-1, 1]; leaves cruise
    THROTTLE_MODE_CRUISE = 2,   // the cruise throttle, clamped to [0, 1.2]; may engage cruise
};

// ---------------------------------------------------------------------------
// ThrustManager -- SystemManager::Thrust: the AI's throttle, cruise, engine, thruster and
// nudge control of the own ship. Of its methods the original exports only EngageCruise.
// Definitions: ThrustManager.cpp.
// ---------------------------------------------------------------------------
struct ThrustManager
{
    // Back-pointer to the owning SystemManager. Every method resolves Owner->Watcher through
    // the module-wide Watchable->IObjRW downcast.
    SystemManager* Owner;

    // Upper clamp applied to SetThrottle's incoming throttle. Initialised to 5.0f.
    // Retail's name is unknown.
    float MaxThrottle;

    // SetAxisThrottle refreshes it from IObjInspect::GetAxisThrottle, compares it against the
    // request with a squared-delta epsilon and, on any differing axis, calls
    // IObjAffect::SetAxisThrottle and copies the request in. Zeroed by the initialiser.
    Vector AxisThrottle;

    // "Cruise is currently commanded on". EngageCruise writes it; SetThrottle reads and
    // writes it.
    unsigned char CruiseEngaged;

    // "Cruise is unobstructed". 1 from the initialiser, re-armed each tick from
    // PathfindManager::IsCruiseUnobstructed. EngageCruise refuses to engage while it is 0;
    // SetThrottle downgrades THROTTLE_MODE_CRUISE to THROTTLE_MODE_ENGINE on it. Name from
    // that writer.
    unsigned char CruiseUnobstructed;

    // The engine activation last requested through SetEngineActive.
    // Zeroed by the initialiser; nothing else touches it.
    unsigned char EngineActive;

    // The auto-level switch. Only writer after the initialiser is SetSteeringFallbackFlag,
    // reached solely from the export IBehaviorManager::UpdateCurrentBehaviorAutoLevel(bool).
    // CheckSteeringGate's final fallback.
    unsigned char AutoLevel;

    // The auto-avoidance switch. 1 from the initialiser, cleared when the watched object
    // IsPlayer() -- a player starts with it off. Written by the export
    // IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance(bool) through SetAutoAvoidance.
    // Read by the SystemManager tick. Retail's member name is unknown.
    unsigned char AutoAvoidance;


    // SystemManager::Init's ThrustManager initialiser block. Separate from any constructor
    // because the original runs it late, once the owner's Watcher has a live target;
    // SystemManager's constructor leaves these members alone.
    void Init(SystemManager* owner);

    bool IsCruiseUnobstructed() const { return CruiseUnobstructed != 0; }

    COMMON_API void EngageCruise(bool engage);  // retail: engage_cruise

    void SetSteeringFallbackFlag(unsigned char value);
    bool CheckSteeringGate();

    // Stores on into AutoAvoidance and returns it. Reached only through
    // IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance.
    bool SetAutoAvoidance(bool on);

    // Unless the owner ship is missing: when the ship is the player, or active differs from
    // EngineActive, finds the ship's engine; when it exists, is not destroyed and its active
    // bit differs from active, switches it through IObjAffect::ToggleItem(&id, active, -1).
    // Then EngineActive = active.
    void SetEngineActive(bool active);

    // Unless the owner ship is missing or GetAxisThrottle(AxisThrottle) fails: when wanted
    // differs from the refreshed cache on some axis by more than the epsilon,
    // SetAxisThrottle(wanted) and AxisThrottle = wanted.
    void SetAxisThrottle(Vector const& wanted);

    // SetEngineActive(true); then, when GetStrafeDir succeeds and answers something other
    // than dir, SetStrafeDir(dir).
    void SetStrafeDir(StrafeDir dir);

    // Nothing while the ship cruises outside a trade lane. Otherwise SetEngineActive(true)
    // when active, and the thrusters (afterburner) are switched through
    // IObjAffect::ToggleThrusters(active, -1) unless AreThrustersActive already answers
    // active.
    void SetThrustersActive(bool active);

    // THROTTLE_MODE_CRUISE sets the throttle (clamped to MaxThrottle, then [0, 1.2]) and,
    // for a positive throttle on an unobstructed path, engages cruise; THROTTLE_MODE_ENGINE
    // disengages cruise and sets the throttle clamped to [-1, 1]. Cruise mode falls back to
    // engine mode while !CruiseUnobstructed; any other mode does nothing. False only when the
    // owner ship is missing.
    bool SetThrottle(float throttle, int mode);

    // SetEngineActive(true); turns worldDir (normalised when longer than 1) into ship space
    // and hands it to IObjAffect::SetNudgeVec unless the ship's current nudge already matches
    // it within 1e-6 on every axis.
    void SetNudgeDirection(Vector const& worldDir);

    // Blends
    // the ship's current nudge (in world space, dropped unless it points within acos(0.99)
    // of worldDir) with worldDir scaled by 1.5 * deltaTime * |worldDir| when worldDir is the
    // longer of the two, and hands the result to SetNudgeDirection.
    void BlendNudgeDirection(Vector const& worldDir, float deltaTime);
};

// ---------------------------------------------------------------------------
// AITargetVector -- the original's `std::vector<AITarget>` layout, held by the timer table as
// m_Targets. Defined here so the timer table can hold it by value; AITargetList.h's
// AITargetList aliases the table.
// ---------------------------------------------------------------------------
struct AITargetVector
{
    // The (empty, padded) allocator member; the original constructor writes one byte here.
    unsigned char AllocatorPad[4];
    AITarget* Begin;   // _First
    AITarget* End;     // _Last  (one past the live range)
    AITarget* Cap;     // _End   (one past the allocated range)

    // MSVC 7.0's `std::vector<AITarget>::insert(iterator where, size_type count, const
    // AITarget& value)` / `_Insert_n`, all three branches. Growth, when needed, is
    // `newCapacity = size() + max(size(), count)`, allocated with a raw `operator new` and
    // released with `operator delete` -- no element destructors run because the element type
    // has none. The only caller (SystemManagerTimerTable::BuildAITargetList) always uses
    // where == End and count == 1, i.e. push_back; the other two branches are kept too.
    void InsertAITargets(AITarget* where, unsigned count, AITarget const& value);
};

// ---------------------------------------------------------------------------
// SustainedThresholdTimer -- a latch that holds for a while once a level passes its
// threshold. Eleven of them sit in SystemManagerTimerTable::m_Timers (the table's constructor
// writes {0, 100.0f, 1.0f, 0.0f} into each).
// ---------------------------------------------------------------------------
struct SustainedThresholdTimer
{
    unsigned char Active;       // latched once the level exceeds TriggerThreshold
    float TriggerThreshold;
    float Duration;             // how long the latch holds
    float Accumulator;          // time spent latched

    // Latches when level > 0 and level > TriggerThreshold; while latched,
    // accumulates deltaTime and answers true until the unrounded sum exceeds Duration, which
    // clears the latch and answers false. Definition: AIFireControl.cpp.
    bool Update(float deltaTime, float level);
};

// ---------------------------------------------------------------------------
// SystemManagerTimerTable -- SystemManager::Timers. Also the AI "hostile candidate" target
// list (AITargetList.{h,cpp}; its AITargetList is an alias of this struct). The constructor
// builds an empty vector at +0x0C and clears m_KeepCache.
// ---------------------------------------------------------------------------
// Doubly-linked circular list node: {Next, Prev, embedded BaseWatcher}. The sentinel and
// the nodes are allocated at this size.
struct SystemManagerTimerListNode
{
    SystemManagerTimerListNode* Next;
    SystemManagerTimerListNode* Prev;
    // Watches the launched missile. Nodes are allocated raw: AppendTimerListEntry
    // constructs the watcher in place and the list's teardown destroys it explicitly; the
    // sentinel's watcher is never constructed.
    BaseWatcher Watcher;
};

struct SystemManagerTimerTable
{
private:
    // +0x00: not written by the constructor; SystemManager::SetSharedListHead stores its
    // IObjDB* here as well as in SystemManager::ObjectDB. AppendTimerListEntry calls its
    // FindByID.
    IObjDB* m_ObjectDB;

    // +0x04: back-pointer to the owning SystemManager, set by SystemManagerTimerTable::Arm
    // (not by the ctor) and read directly, with no -8 adjustment.
    SystemManager* m_Owner;

    // +0x08: the scanner's equipment id, whose status gates the whole list rebuild.
    // Arm fills it via FindEquipment(&m_ScannerEquipID, 1, 0x80000); BuildAITargetList passes
    // it to GetEquipmentStatus.
    unsigned short m_ScannerEquipID;

    // +0x0C: the target list itself.
    AITargetVector m_Targets;

    // +0x1C: set once the list has been built at least once. Not written by the ctor;
    // cleared by SystemManager::SetSharedListHead and SystemManagerTimerTable::Arm.
    unsigned char m_Built;
    // +0x1D: when clear, the list is dropped and rebuilt on every call; when
    // set (together with m_Built) the cached list is returned untouched. Also
    // forwarded verbatim as GetScanlist's flag argument, where it means
    // "do not clear the scanner's cache first".
    unsigned char m_KeepCache;

    // +0x20: per-tick multiplier for m_Level's passive decay (SystemManagerTimerTable::Update:
    // `m_Level -= m_DecayRate * m_DecayScale * deltaTime`).
    float m_DecayRate;

    // +0x24: shared "signal level" compared against every SustainedThresholdTimer's
    // TriggerThreshold each tick (SystemManagerTimerTable::Update) and accumulated into by
    // SystemManagerTimerTable::AccumulateTimerLevel when a matching, in-range candidate is found.
    float m_Level;

    // +0x28..+0xD8: 11 SustainedThresholdTimer records, each constructed to {Active=0,
    // TriggerThreshold=100.0f, Duration=1.0f, Accumulator=0.0f}. Thresholds and durations are
    // loaded in SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality (SystemManagerTimerTable.cpp).
public:
    enum TimerChannel : int
    {
        TIMER_EVADE_BREAK_DAMAGE = 0,
        TIMER_EVADE_DODGE_MORE_DAMAGE = 1,
        TIMER_BRAKE_REVERSE_DAMAGE = 2,
        TIMER_ENGINE_KILL_FACE_DAMAGE = 3,
        TIMER_AFTERBURNER_DAMAGE = 4,
        TIMER_ROLL_DAMAGE = 5,
        TIMER_FIRE_GUNS_DAMAGE = 6,
        TIMER_DROP_MINES_DAMAGE = 7,
        TIMER_FIRE_MISSILES_DAMAGE = 8,
        TIMER_BREAK_FORMATION_DAMAGE = 9,
        TIMER_BREAK_APART_FORMATION_DAMAGE = 10,
        TIMER_CHANNEL_COUNT = 11,
    };
private:
    SustainedThresholdTimer m_Timers[TIMER_CHANNEL_COUNT];

    float m_DecayScale;              // +0xD8 = 0.5f, the second factor of m_Level's decay
    unsigned char Reserved0xDC;    // +0xDC byte retail leaves uninitialized
    // +0xE0: the heap-allocated sentinel of the circular candidate list; it starts out
    // pointing at itself.
    SystemManagerTimerListNode* m_ListHeadNode;
    int m_ListCount;                 // +0xE4 = 0
    // +0xE8: the current best missile-reaction candidate (UpdateCandidateScan sets it).
    BaseWatcher m_BestCandidateWatcher;
    int Gap0xF0;                   // +0xF0 genuine gap, never written by the ctor
    float m_BestValueSoFar;          // +0xF4 = FLT_MAX sentinel

    struct LayoutCheck;

    // Tears down the candidate list (nodes, sentinel, m_ListHeadNode,
    // m_ListCount). Run by the destructor.
    void DestroyTimerList();

public:
    IObjDB* GetObjectDB() const { return m_ObjectDB; }
    void SetObjectDB(IObjDB* value) { m_ObjectDB = value; }
    SystemManager* GetOwner() const { return m_Owner; }
    void SetKeepCache(unsigned char value) { m_KeepCache = value; }
    SustainedThresholdTimer const* GetTimers() const { return m_Timers; }
    // The watched best candidate, or null.
    IObjRW* GetBestCandidate() const { return WatchedObject(m_BestCandidateWatcher); }
    float GetBestValueSoFar() const { return m_BestValueSoFar; }

    // The table's out-of-line destructor (reached from the SystemManager
    // ctor's EH unwind; IBehaviorManager's dtor inlines the same steps). Tears down the
    // candidate list (nodes, sentinel, +0xE0 / +0xE4), then frees the m_Targets buffer and
    // zeroes its pointers; the best-candidate watcher unlinks itself as a member afterwards.
    ~SystemManagerTimerTable();

    // The Active byte of m_Timers[0..5] (+0x28 + 0x10 * N). SystemManagerTimerTable.cpp.
    bool IsTimer0Active() const;
    bool IsTimer1Active() const;
    bool IsTimer2Active() const;
    bool IsTimer3Active() const;
    bool IsTimer4Active() const;
    bool IsTimer5Active() const;

    // m_ObjectDB->FindByID(id), returned only when the found object's GetID()
    // equals *id; null when *id is 0, m_ObjectDB is null or nothing is found.
    IObjRW* FindVerifiedObject(unsigned const* id) const;

    // For a moon/planet base (type & 3), walks m_ObjectDB's docking rings (type
    // mask 0x20) and returns the first whose GetDockTarget equals the base's GetBase id;
    // null otherwise. Defined in SystemManagerTimerTable.cpp.
    IObjRW* FindObjectDockingAtBase(IObjInspect const* baseIface) const;

    // True when some target of SystemManagerTimerTable::BuildAITargetList with a type in 0x7f0000 lies
    // ahead of the own ship (m_Owner->SelfTarget) within maxRange, moves faster than 10,
    // heads the same way (forward dot > 0.95f), is hostile (attitude <= -0.6f) and lies within
    // maxAngle radians of the own forward axis. Definition: SystemManagerTimerTable.cpp.
    bool HasTargetInForwardArc(float maxAngle, float maxRange);

    // Unless the own ship (m_Owner->Watcher) is missing or its scanner
    // (m_ScannerEquipID) reports EQUIP_STATUS_FLAG_DESTROYED, outList = the ship's
    // GetScanlist(filterMask, m_KeepCache); true when that answered 0. Callers test outList.
    // Definition: SystemManagerTimerTable.cpp.
    bool GetOwnScanList(ScanList const*& outList, unsigned filterMask);

    void Construct();

    // source is an id block {owner id, missile id}
    // (IBehaviorManager::OnEvent event 6, sent by Server StarSystem::CreateGuided).
    // Looks the missile up with m_ObjectDB->FindByID(&source[1]) and appends a
    // node watching it onto the circular sentinel list at
    // m_ListHeadNode / m_ListCount.
    void AppendTimerListEntry(void* source);

    // If candidate's id (its own +8 field) matches the owning SystemManager's
    // SelfTarget.Iface id, and candidate's state (+0x14) is in the open range (1,8),
    // accumulates candidate's value (+0x18) into m_Level.
    void AccumulateTimerLevel(void* candidate);

    // True if the current best-candidate distance
    // (m_BestValueSoFar) falls under any of the owning SystemManager's
    // PersonalityData.MissileReaction range thresholds.
    bool HasMissileReactionTarget() const;

    // Arms the timer table for a newly attached owner: stores m_Owner once
    // owner->Watcher holds a live object, looks up the object's scanner
    // (FindEquipment(&m_ScannerEquipID, 1, 0x80000)) and on success sets m_DecayRate = max hit
    // points + max shield (the second out-params of GetStatus and GetShieldStatus).
    bool Arm(SystemManager* owner);

    // Rebuilds all eleven m_Timers' TriggerThreshold/Duration pairs from the owning
    // SystemManager's PersonalityData, scaling every threshold by m_DecayRate. Returns true.
    bool RefreshTimerThresholdsFromPersonality();

    // Walks the candidate list AppendTimerListEntry builds, garbage-collecting dead nodes,
    // and picks the nearest candidate that is (a) in front of the owner (positive dot of
    // owner-to-candidate against the candidate's velocity), (b) inside
    // PersonalityData.MissileReaction.EvadeMissileDistance of the owner's cached centre and
    // (c) nearer than anything so far; leaves it in m_BestCandidateWatcher and a closing-rate
    // estimate in m_BestValueSoFar (FLT_MAX when nothing qualified). unusedArg is never read;
    // the caller passes its delta time.
    void UpdateCandidateScan(float unusedArg);

    // Runs the candidate scan above, advances all eleven m_Timers against m_Level, then
    // decays m_Level by m_DecayRate * m_DecayScale * deltaTime, clamped at zero.
    void Update(float deltaTime);

    // "Pick the obstacle worth dodging": the owner sweeps its own bounding volume
    // forward along its heading for a look-ahead time T and returns the NEAREST
    // scanner contact that volume would run into. The result feeds straight into
    // ComputeShapeBiasedAvoidDirection as its target.
    //
    // It reads +0x04 m_Owner (its SelfTarget and Watcher), +0x08 m_ScannerEquipID and
    // +0x1D m_KeepCache (GetScanlist's flag).
    //
    // excludeID is compared against each candidate's GetID() and rejects on a
    // match; typeMask is ANDed with the candidate's cached GetType() flags.
    // Returns the winning candidate's IObjInspect*, or null.
    //
    // Reject chain keeps candidates with heading dot >= 0 (ahead), LenSq <= Reach*Reach
    // and CachedRadius <= 1000.0f. Type flag bit 29 set selects TransformedBoxesIntersect,
    // clear selects SweptSphereCollisionTime.
    IObjInspect* FindClosestObstacleToAvoid(unsigned excludeID, unsigned typeMask);

    bool IsMissileWithinEvadeBreakTime() const;
    bool IsMissileWithinEvadeSlideTime() const;
    bool IsMissileWithinEvadeAfterburnTime() const;

    // `m_Built = 0; m_Targets.End = m_Targets.Begin` -- the same inlined, never-iterating
    // erase(begin(), end()) shape, but without ClearAITargetVector's destroy-range call. Called
    // by CTargetManager::GetScanResponse and SystemManager::SetSharedListHead.
    void ResetAITargetList();

    // m_Built = 0, then ClearAITargetVector on the list. Defined in AITargetList.cpp.
    void ClearAITargetList();

    // Returns a pointer to m_Targets.
    //
    // Rebuilds the list of nearby objects the owner's scanner can see, unless a
    // cached list is still considered good:
    //   1. If m_KeepCache is clear, ClearAITargetVector first (its shift loop starts at
    //      End, so it never runs).
    //   2. If m_Built AND m_KeepCache are both set, return the cached vector
    //      untouched.
    //   3. Set m_Built, then recover the owner's own IObjRW from SystemManager::Watcher,
    //      which stores the object's Watchable sub-object (IObjRW : IObjInspect,
    //      IObjAffect, Watchable). Bail out returning the vector as-is if nothing is
    //      watched.
    //   4. IObjInspect::GetEquipmentStatus(status, m_ScannerEquipID) -- bail if
    //      status.Flags has EQUIP_STATUS_FLAG_DESTROYED.
    //   5. IObjInspect::GetScanlist(list, 0x7FFDFF, m_KeepCache) -- bail unless
    //      it returns 0. The 0x7FFDFF mask is the object-type set to scan for.
    //   6. Reserve exactly list->Count elements if the CURRENT CAPACITY (not the
    //      size) is smaller, by hand: operator new, CopyElemRange the live range
    //      into the new buffer, DestroyAITargetRange the old range, operator
    //      delete the old buffer, then Cap/End/Begin.
    //   7. For each of list->Count entries, take the watched Watchable, recover the
    //      IObjRW the same way, build a fresh AITarget whose AttitudeRefIface is
    //      the OWNER's object and whose Iface is the candidate, prime
    //      CachedFlags via GetType, and append it if
    //      `(CachedFlags & 0x7FFDFF) != 0`.
    AITargetVector* BuildAITargetList();

    // The body of the exported IBehaviorManager::GetClosestTrailingShip.
    //
    // Walks BuildAITargetList's result and returns the distance to the nearest
    // candidate that passes every gate, or FLT_MAX when none does:
    //   * CachedFlags & 0x7F0000 (a ship-ish object type)
    //   * !IsPlayer()
    //   * GetTarget(other) yields a non-null target
    //   * that target's GetID() equals the owner's GetID()
    //     -- i.e. the candidate is currently targeting US
    //   * IsTargetCoAlignedAndAhead(candidate, ownerElem, 0.0f)
    //   * CachedAttitude <= -0.2f -- hostile enough
    // Distance uses the FastInvSqrt idiom (`FastInvSqrt(d2) * d2`) instead of a
    // real sqrt, and both endpoints come from the cached-position idiom. The
    // "owner element" is SystemManager::SelfTarget.
    float GetClosestTrailingShipDistance();

    // Returns the interface of the physically nearest candidate that is hostile
    // and (optionally) close enough, or null:
    //   * CachedFlags & 0x7F0000
    //   * CachedAttitude <= -0.6f
    //   * when maxClearance >= 0.0f, also
    //     GetInterceptClearance(ownerElem, candidate) < maxClearance. A negative
    //     maxClearance skips this gate entirely, which is how callers ask for
    //     "nearest hostile at any range".
    //   * among the survivors, minimum Distance3(ownerPosition, CachedPos),
    //     seeded at 100000.0f -- so a candidate farther than
    //     100km is never returned even if it is the only one.
    // ownerPosition comes from GetIfacePositionOrZero on the owner's
    // own object, resolved from its Watcher.
    IObjInspect* FindClosestHostileTarget(float maxClearance);
};
struct SystemManagerTimerTable::LayoutCheck
{
static_assert(sizeof(SystemManagerTimerTable) == 0xF8,
    "SystemManagerTimerTable must match retail's 0xF8-byte sub-object (SystemManager+0x34)");
static_assert(offsetof(SystemManagerTimerTable, m_ObjectDB) == 0x00, "SystemManagerTimerTable+0x00 ObjectDb");
static_assert(offsetof(SystemManagerTimerTable, m_Owner) == 0x04, "SystemManagerTimerTable+0x04 Owner");
static_assert(offsetof(SystemManagerTimerTable, m_ScannerEquipID) == 0x08, "SystemManagerTimerTable+0x08 ScannerEquipId");
static_assert(offsetof(SystemManagerTimerTable, m_Targets) == 0x0C, "SystemManagerTimerTable+0x0C Targets (the std::vector<AITarget> header)");
static_assert(offsetof(SystemManagerTimerTable, m_Built) == 0x1C, "SystemManagerTimerTable+0x1C bBuilt");
static_assert(offsetof(SystemManagerTimerTable, m_KeepCache) == 0x1D, "SystemManagerTimerTable+0x1D bKeepCache");
static_assert(offsetof(SystemManagerTimerTable, m_DecayRate) == 0x20, "SystemManagerTimerTable+0x20 DecayRate");
static_assert(offsetof(SystemManagerTimerTable, m_Level) == 0x24, "SystemManagerTimerTable+0x24 Level");
static_assert(offsetof(SystemManagerTimerTable, m_Timers) == 0x28, "SystemManagerTimerTable+0x28 Timers");
static_assert(offsetof(SystemManagerTimerTable, m_ListHeadNode) == 0xE0, "SystemManagerTimerTable+0xE0 ListHeadNode");
static_assert(offsetof(SystemManagerTimerTable, m_BestCandidateWatcher) == 0xE8,
    "SystemManagerTimerTable+0xE8 BestCandidateWatcher");
static_assert(offsetof(SystemManagerTimerTable, m_BestValueSoFar) == 0xF4, "SystemManagerTimerTable+0xF4 BestValueSoFar");
};

// SystemManagerTimerTable-scoped free functions (SystemManagerTimerTable.cpp).

// ---------------------------------------------------------------------------
// SystemManagerGunGroupManager -- SystemManager::GunGroups. The original's class name is
// unknown.
//
// It runs the AI's guns and mine droppers: ResolveHardpoints fills m_Guns from
// FindEquipment(EQUIP_TYPE_GUN) and m_MineDroppers from FindEquipment(EQUIP_TYPE_MINE_DROPPER);
// RefreshFromPersonality copies the +0x103C..+0x1088 tunables from the Personality's
// GunParams / MineParams / MissileParams (field names below follow the INI keys Content's
// personality loader reads into them); UpdateTimers advances every slot's burst phase; the
// Update*State methods fire. The countermeasure droppers have their own block at +0x1218.
// ---------------------------------------------------------------------------

// One gun or mine-dropper record. The gun groups' constructor writes AutoTurret,
// SeekerMunition and FireTick = 0, BurstTime 3.0f, NoBurstTime 1.5f, FireInterval 0.5f and
// Phase 0; the padding after FireTick is never written.
struct GunGroupSlot
{
    // MunitionKind: PopulateSlots maps GetEquipmentVal(EQUIP_VAL_MUNITION_KIND) 0 / 1 / 2 / 3 to
    // KIND_PLAIN / KIND_SEEKER / KIND_TORPEDO / KIND_CRUISE_DISRUPTOR and forces mine droppers
    // to KIND_MINE_DROPPER; KIND_UNCLASSIFIED until a slot is classified.
    enum : int
    {
        KIND_PLAIN = 0,              // munition without a seeker
        KIND_SEEKER = 1,             // munition with a seeker
        KIND_TORPEDO = 2,            // munition of HP_TYPE_TORPEDO
        KIND_MINE_DROPPER = 3,
        KIND_CRUISE_DISRUPTOR = 4,
        KIND_UNCLASSIFIED = 5,
    };

    unsigned short HardpointID;
    unsigned char AutoTurret;      // EQUIP_VAL_AUTO_TURRET
    unsigned char SeekerMunition;  // EQUIP_VAL_SEEKER
    unsigned char FireTick;        // UpdateTimers: set on the tick Phase crosses a FireInterval boundary
    int MunitionKind;
    float BurstTime;                // Phase runs up to this ...
    float NoBurstTime;              // ... then restarts at -NoBurstTime
    float FireInterval;
    float Phase;                    // >= 0 inside a burst
    // The original has a byte here that the gun groups' constructor zeroes; nothing reads it.
};

// One line-of-fire cache record (sixteen of them in
// SystemManagerGunGroupManager::m_LineOfFireCache). Keyed by (TargetID, HardpointID); see
// IsLineOfFireBlocked and UpdateTimers.
struct FLauncherFireCacheSlot
{
    unsigned char InUse;
    unsigned TargetID;
    unsigned short HardpointID;
    float Age;                      // since claimed or last recomputed; evicted past 10 s
    float RefreshTimer;             // while fresh, counts to 1 s, then NeedsRefresh
    unsigned char NeedsRefresh;     // stale: the next query recomputes
    unsigned char Blocked;         // the cached answer
};

// SystemManagerGunGroupManager::m_CmDroppers: switches the ship's countermeasure droppers on
// and off from the Personality's CMParams.
struct CmDropperWatcher
{
    SystemManager* Owner;
    float Timer;
    unsigned char Active;          // the state last applied to every dropper
    int Count;
    unsigned short IDs[8];          // Bind collects at most 8

    // Rejects
    // a null owner or one whose Watcher holds no object; stores the owner. A player ship
    // answers true there. Otherwise clears the state, collects the ship's countermeasure
    // dropper ids through FindEquipment(IDs, 8, EQUIP_TYPE_CM_DROPPER), counts them up to
    // the first zero and switches them on (SetActive(1)).
    bool Bind(SystemManager* newOwner);

    // Not for a
    // player ship: Timer cycles through CMParams.CountermeasureUnactiveTime, SetActive(1)
    // below CountermeasureActiveTime and, unless the ship is a player, SetActive(0) between
    // the two.
    void Update(float dt);

    // Unless
    // Active already equals newState, every dropper whose active bit differs is switched
    // through IObjAffect::ToggleItem(id, newState, -1); then Active = newState.
    void SetActive(unsigned char newState);
};

struct SystemManagerGunGroupManager
{
private:
    // The CanFireLauncherAtTarget answers with one meaning each; 0, 2 and 3 cover several
    // launcher states (see the function).
    enum : int
    {
        LAUNCHER_CAN_FIRE = 1,
        LAUNCHER_NO_AMMO = 4,
        LAUNCHER_OUT_OF_RANGE = 5,
        LAUNCHER_LINE_OF_FIRE_BLOCKED = 7,
    };

    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    int m_LastGunFireResult;              // +0x00 RunFireControlTick stores UpdateGunFireState's result
    SystemManager* m_Owner;               // +0x04 SystemManager::Init writes it
    // +0x08: watches the current target. Its destructor clears it when the gun groups are
    // destroyed.
    BaseWatcher m_TargetWatcher;
    // +0x10: the target's OBJ_* type bits as read: LOOT/ASTEROID (0x30000000) change fire;
    // never written (constructor 0).
    unsigned m_TargetType;
    Vector m_AimOffset;                   // +0x14 the aim point in the target's own frame
    float m_AimRefreshTimer;              // +0x20 aim point recomputed once this is <= 0 (UpdateGunFireState)
    float m_CruiseHeldTime;               // +0x24 how long the target has been cruising (UpdateTimers)
    float m_ScanTimer;                    // +0x28 ScanAutoTurretTargets
    float m_ScanPeriod;                   // +0x2C 1.0f
    GunGroupSlot m_Guns[0x40];           // +0x30
    int m_GunCount;                       // +0x830
    // The original has an int here (+0x834) that the constructor and Init set to -1; nothing reads it.
    GunGroupSlot m_MineDroppers[0x40];   // +0x838
    int m_MineDropperCount;               // +0x1038

    // +0x103C..+0x1088, refreshed by RefreshFromPersonality (constructor defaults in Construct).
    float m_GunFireIntervalTime;              // +0x103C GunParams gun_fire_interval_time
    float m_GunFireIntervalVariance;          // +0x1040 gun_fire_interval_variance_percent
    float m_AutoTurretIntervalTime;           // +0x1044 auto_turret_interval_time
    float m_GunFireBurstIntervalTime;         // +0x1048 gun_fire_burst_interval_time
    float m_GunFireBurstIntervalVariance;     // +0x104C gun_fire_burst_interval_variance_percent
    float m_GunFireNoBurstIntervalTime;       // +0x1050 gun_fire_no_burst_interval_time
    float m_AutoTurretBurstIntervalTime;      // +0x1054 auto_turret_burst_interval_time
    float m_AutoTurretNoBurstIntervalTime;    // +0x1058 auto_turret_no_burst_interval_time
    float m_AutoTurretBurstIntervalVariance;  // +0x105C auto_turret_burst_interval_variance_percent
    float m_MissileLaunchIntervalTime;        // +0x1060 MissileParams missile_launch_interval_time
    float m_MissileLaunchIntervalVariance;    // +0x1064 missile_launch_interval_variance_percent
    float m_MissileLaunchConeAngle;           // +0x1068 missile_launch_cone_angle
    float m_MissileLaunchRange;               // +0x106C missile_launch_range
    float m_MissileLaunchAllowOutOfRange;     // +0x1070 missile_launch_allow_out_of_range, the bool as a float
    float m_MineLaunchInterval;               // +0x1074 MineParams mine_launch_interval
    float m_MineLaunchConeAngle;              // +0x1078 mine_launch_cone_angle
    // The original has a float here (+0x107C) that the constructor zeroes; nothing reads it.
    float m_GunFireAccuracyConeAngle;         // +0x1080 GunParams gun_fire_accuracy_cone_angle
    float m_GunRange;                         // +0x1084 longest plain-gun range * jittered gun_range_threshold
    int m_FireAllGuns;                       // +0x1088 fire_style MULTIPLE -> 1, SINGLE -> 0
    // The original has a float here (+0x108C) that the constructor sets to pi/32; nothing reads it.
    float m_WideConeAngle;                    // +0x1090 ctor pi/32; UpdateMissileFireState's wide aim angle
    unsigned char m_Enabled;                 // +0x1094 ctor 1; FireAutoTurrets / RunFireControlTick need it
    FLauncherFireCacheSlot m_LineOfFireCache[16]; // +0x1098
    CmDropperWatcher m_CmDroppers;           // +0x1218

    struct LayoutCheck;

public:

    // SystemManager::Init's gun-group initialiser block: owner, counts, hardpoints, every gun's timing and the auto-turret scan period.
    void Init(SystemManager* owner);

    // m_CmDroppers' Bind and Update.
    bool BindCmDroppers(SystemManager* owner) { return m_CmDroppers.Bind(owner); }
    void UpdateCmDroppers(float dt) { m_CmDroppers.Update(dt); }
    void SetEnabled(unsigned char value) { m_Enabled = value; }

    // The current target, or null.
    IObjRW* CurrentTarget() const;

    // Re-rolls slot's BurstTime / NoBurstTime / FireInterval from the tunables for its
    // MunitionKind (cruise disruptors take MissileParams.AntiCruiseMissileIntervalTime), then
    // Phase = FireInterval * rand - FireInterval.
    void RandomizeSlotTiming(GunGroupSlot* slot);

    // Copies
    // up to maxCount ids (stopping at SUBOBJ_ID_NONE) into slots, then classifies each slot
    // (MunitionKind, AutoTurret, SeekerMunition) and switches inactive ones on for a
    // non-player ship. Returns the count.
    int PopulateSlots(unsigned short const* sourceIDs, int maxCount, GunGroupSlot* slots, bool mineDroppers);

    // Fills m_Guns
    // and m_MineDroppers from the own ship's equipment; false only without an own ship.
    bool ResolveHardpoints();

    // The
    // own ship's first shield (FindEquipment(&id, 1, EQUIP_TYPE_SHIELD)) is switched on or off
    // (IObjAffect::ToggleItem(&id, mode != 0, -1)). False only without an own ship.
    bool SetShieldActive(int mode);

    // Watches
    // newTarget, tells the own ship (SetTarget) and, for a non-player ship, points every gun
    // at it (SetGunTarget). False for a null newTarget.
    bool Retarget(IObjRW* newTarget);

    // Every gun's
    // target cleared (SetGunTarget with null).
    void ClearGunTargets();

    // Once per m_ScanPeriod each
    // auto-turret is pointed at the nearest pointable hostile in 1.2 * m_GunRange; then
    // Targeting.SetAttackState(0 if a hostile was seen, else 2) unless the own type is in 0x7f0000.
    void ScanAutoTurretTargets(float dt);

    // Ages the
    // line-of-fire cache, m_CruiseHeldTime and every slot's burst phase.
    void UpdateTimers(float dt);

    // Every auto-turret in
    // its fire tick (or all of them under the fire-guns damage reaction) fires at its own
    // gun's target when CanFireLauncherAtTarget answers LAUNCHER_CAN_FIRE and it points there
    // within pi/60.
    bool FireAutoTurrets();

    // A cached
    // (per target id and hardpoint) answer to "is a ship between this launcher and target";
    // a stale record is recomputed through PhySys::FindRayCollisions.
    bool IsLineOfFireBlocked(IObjRW* target, unsigned short hardpointID);

    // LAUNCHER_CAN_FIRE; LAUNCHER_OUT_OF_RANGE beyond rangeThreshold;
    // LAUNCHER_LINE_OF_FIRE_BLOCKED; 2 / 0 / LAUNCHER_NO_AMMO / 3 from the launcher's
    // EquipStatus; 2 without target or ship.
    int CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target, float rangeThreshold);

    // The lead position on target (useDirectAim: the own
    // ship's lead-fire position for subtargetID or for the ship), scattered inside a random
    // cone of spreadAngle shaped by gun_fire_accuracy_power(_npc). unusedSubobjSlot is passed
    // by both callers and never read.
    void ComputeLeadFirePosition(Vector* outPos, IObjRW* target, unsigned short unusedSubobjSlot,
                                 unsigned char useDirectAim, float spreadAngle, unsigned short subtargetID);

    // Fires every plain, non-turret gun in its fire tick (or overridden) at the target's
    // refreshed aim point; returns the last CanFireLauncherAtTarget result (8 when
    // Targeting.m_SelectionPriority bit 0 is clear, 0 without ship or target).
    int UpdateGunFireState();

    // Launches seekers, HP_TYPE_TORPEDO munitions and cruise disruptors under their gates.
    int UpdateMissileFireState();

    // Drops mines while the ship moves faster than 20 and either the drop-mines damage
    // reaction is on or a hostile follows inside the mine cone and range.
    unsigned UpdateMineDropState();

    // Fires every mine
    // dropper once (IObjAffect::FireWeapons(id, 1, null, -1)).
    void DropAllMines();

    // Average and longest
    // EQUIP_VAL_RANGE over the plain guns; false when there is none.
    bool ComputeGunRangeStats(float* outAverage, float* outMax);

    // Copies the
    // tunables from the owner's Personality -- or, for a non-player ship following a formation
    // leader that has a behaviour manager, from the leader's -- and re-rolls every slot.
    bool RefreshFromPersonality();

    // True when some gun is a plain, seeker or HP_TYPE_TORPEDO launcher
    // that is neither destroyed nor disabled.
    bool HasReadyWeaponSlot();

    // Retarget(target), then the gun, missile and mine passes.
    bool RunFireControlTick(IObjRW* target);

    // The gun groups' constructor, run by SystemManager's ctor.
    void Construct();
};
struct SystemManagerGunGroupManager::LayoutCheck
{
static_assert(offsetof(SystemManagerGunGroupManager, m_TargetWatcher) == 0x08, "GunGroups+0x08 TargetWatcher");
static_assert(offsetof(SystemManagerGunGroupManager, m_TargetType) == 0x10, "GunGroups+0x10");
static_assert(offsetof(SystemManagerGunGroupManager, m_AimOffset) == 0x14, "GunGroups+0x14 AimOffset");
static_assert(offsetof(SystemManagerGunGroupManager, m_AimRefreshTimer) == 0x20, "GunGroups+0x20 AimRefreshTimer");
static_assert(offsetof(SystemManagerGunGroupManager, m_CruiseHeldTime) == 0x24, "GunGroups+0x24 CruiseHeldTime");
static_assert(offsetof(SystemManagerGunGroupManager, m_ScanTimer) == 0x28, "GunGroups+0x28 ScanTimer");
static_assert(offsetof(SystemManagerGunGroupManager, m_ScanPeriod) == 0x2C, "GunGroups+0x2C ScanPeriod");
static_assert(offsetof(SystemManagerGunGroupManager, m_Guns) == 0x30, "GunGroups+0x30 Guns");
};

#include "RepairManager.h"

// ---------------------------------------------------------------------------
// SystemManager::FormationLeaders, the formation / follow-leader record. Definitions in
// SystemManagerFormationLeader.cpp unless noted.
//
// Its destructor releases m_FollowLeaderWatcher, then m_FormationLeaderWatcher -- the
// members' reverse declaration order.
// ---------------------------------------------------------------------------

// ============================================================================
// The formation-follower envelope FormationLeaderState::ComputeFormationFollowerEnvelope
// fills.
//
// The fields:
//   Speed            -- GetSpeed(...) directly on the fallback path
//   Throttle         -- GetProjectedThrottle(Speed, Type)
//   AngularSpeed     -- folded from GetAngularSpeedXY
//   AngularThrottle  -- GetProjectedAxisThrottleXY(...)
//   CruiseAllowed    -- set to 1 up front, and on the non-cruise path rewritten to
//                       `MaxProjection < 20.0f && MinAlignCos > 0.99`; its only reader,
//                       CGotoBehavior::ApplyFormationEnvelope, drops cruise on 0.
// Callers zero only the four floats before the call and let the callee write the byte;
// CGotoBehavior::ApplyFormationEnvelope reads Throttle / AngularSpeed / CruiseAllowed,
// CDockBehavior's per-tick speed caps read Speed / AngularSpeed, CSplineMoveIdea::Update
// reads Throttle twice.
// ============================================================================
struct FormationFollowerEnvelope
{
    float Speed;
    float Throttle;
    float AngularSpeed;
    float AngularThrottle;
    unsigned char CruiseAllowed; // ComputeFormationFollowerEnvelope writes it, CGotoBehavior reads it
};

// The order block FormationLeaderState::GetDirectiveOrder copies out of m_OrderObjectID,
// m_OrderSecondObjectID, m_OrderPending, m_OrderCommitDirectly and m_OrderLaneParam.
struct FollowerDirectiveOrder
{
    unsigned int DockObjectID;      // dock candidate id, -> CDirectiveDockOp::DockObjectID
    unsigned int SecondaryObjectID;      // second object id, -> CDirectiveDockOp::NextRingID
    unsigned char OrderPending;
    unsigned char MidLane;     // 1 = commit without the range test; GoTradelane's bool
    float MaxRange;             // GoTradelane's 4th argument
};

struct FormationLeaderState
{
private:
    // += dt every Update while m_ForceAttackFormation; zeroed once the unrounded sum
    // exceeds FormationParams.ForceAttackFormationActiveTime + ...UnactiveTime.
    // FollowerDirectiveGateA compares it with the active time.
    float m_ForceAttackCycleTimer;
    // += dt every Update while m_BreakingFormation, else 0. FollowerDirectiveGateA and
    // IsWithinFormationExitTime compare it with FormationParams.FormationExitMaxTime.
    float m_BreakFormationTimer;
    // The owning SystemManager (set by SystemManager::Init).
    SystemManager* m_Owner;
    BaseWatcher m_FormationLeaderWatcher;   // SetFormationLeader
    BaseWatcher m_FollowLeaderWatcher;      // SetFollowLeader
    // GetFormationFollowers' 32-entry out-array (IsIDAmongOwnerFormationFollowers,
    // ComputeFormationFollowerEnvelope).
    IObjRW* m_FollowerScratch[0x20];
    // The two alignment-angle thresholds (radians) of
    // ComputeFormationFollowerEnvelope; ctor 0.1f / 0.2f.
    float m_FormationNarrowAngle;
    float m_FormationWideAngle;
    // The original has a float here that the constructor sets to 200.0f; nothing reads it.
    // m_OrderObjectID, m_OrderSecondObjectID, m_OrderLaneParam, m_OrderPending and
    // m_OrderCommitDirectly: the order SetDirectiveOrder stores and GetDirectiveOrder copies
    // out (the FollowerDirectiveOrder of CBaseFollowerBehavior::OnUpdate).
    unsigned m_OrderObjectID;               // the dock candidate's id
    unsigned m_OrderSecondObjectID;         // a second object's id
    // The gate the formation leader left the system by (0 = none); m_LeaderExitGateIDValid
    // marks it.
    unsigned m_LeaderExitGateID;
    // The formation leader's dock target (dock request to a station / docking ring).
    unsigned m_LeaderDockTargetID;
    float m_OrderLaneParam;                 // the lane event's speed, GoTradelane's 4th argument
    // The original has a byte here that SetFormationLeader and SetFollowLeader clear; nothing reads it.
    unsigned char m_OrderPending;          // Update clears it once the leader leaves the lane
    unsigned char m_LeaderExitGateIDValid;
    unsigned char m_LeaderDockTargetIDValid;
    unsigned char m_BreakingFormation;     // drives m_BreakFormationTimer
    unsigned char m_LeaderIdleFormation;   // SyncFormationLeader: the leader's directive is {1, 0}
    unsigned char m_OrderCommitDirectly;
    unsigned char m_ForceAttackFormation;  // SetForceAttackFormation; JobParams.ForceAttackFormation copies
    unsigned char m_BreakApartNotified;    // Update's one-shot leader notification latch
    unsigned char m_LeaderSuppressed;      // SuppressCurrentLeader; hides both leaders
    unsigned char m_ReleaseRequested;      // RequestRelease

public:
    FormationLeaderState();
    ~FormationLeaderState();

    // Called from SystemManager::Update.
    void Update(float dt);

    void SetFormationLeader(IObjRW* target);
    void SetFollowLeader(IObjRW* target);
    void SyncFormationLeader();

    // Null while
    // m_LeaderSuppressed; otherwise the follow leader unless its watcher holds 0 or 8, else
    // the formation leader (Watchable - 8 = the IObjRW; 0 stays null).
    IObjRW* GetCurrentLeader() const;

    // Called from IBehaviorManager::OnEvent: sets the m_LeaderSuppressed gate
    // GetCurrentLeader tests; SetFormationLeader / SetFollowLeader clear it again.
    void SuppressCurrentLeader();

    // Is wantedID among the owning ship's formation followers
    // (fetched into m_FollowerScratch).
    bool IsIDAmongOwnerFormationFollowers(unsigned wantedID);

    // m_LeaderDockTargetID = value, m_LeaderDockTargetIDValid = flag (stored as given).
    void SetLeaderDockTargetID(unsigned int value, unsigned char flag);

    // When m_LeaderDockTargetIDValid is set, *out = m_LeaderDockTargetID; returns
    // m_LeaderDockTargetIDValid.
    unsigned char TryGetLeaderDockTargetID(unsigned int* out) const;

    // Stores the five arguments into the matching m_Order* members -- the order block
    // GetDirectiveOrder copies out.
    void SetDirectiveOrder(unsigned char orderPending, unsigned int orderObjectID, unsigned int orderSecondObjectID, unsigned char orderCommitDirectly,
                           float orderLaneParam);

    // Copies m_OrderObjectID / m_OrderSecondObjectID / m_OrderPending /
    // m_OrderCommitDirectly / m_OrderLaneParam into *out.
    void GetDirectiveOrder(FollowerDirectiveOrder* out) const;

    // m_LeaderExitGateID = value, m_LeaderExitGateIDValid = (value != 0).
    void SetLeaderExitGateID(unsigned int value);

    // When m_LeaderExitGateIDValid is set, *out = m_LeaderExitGateID; returns
    // m_LeaderExitGateIDValid.
    bool TryGetLeaderExitGateID(unsigned int* out) const;

    // Null while m_LeaderSuppressed is set, else the formation leader.
    IObjRW* GetFormationLeader() const;

    // Null while m_LeaderSuppressed is set, else the follow leader.
    IObjRW* GetFollowLeader() const;

    // Their purpose in the original is not known; the predicates are written out at the
    // definitions.
    bool FollowerDirectiveGateA() const;
    bool IsWithinFormationExitTime() const;

    // m_ForceAttackFormation = value.
    void SetForceAttackFormation(unsigned char value);

    // The owning ship's formation leader, when there is one, gets
    // QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0) and then (leader,
    // FORMATION_NOTIFY_SET_ATTACK, delay) when delay > 0 / only (leader,
    // FORMATION_NOTIFY_SET_ATTACK, 0) from the owning IBehaviorManager.
    void NotifyLeaderBreakApart(float delay);
    void NotifyLeaderRegroup();

    // m_ReleaseRequested = 1, then the owning ship's IObjAffect::RequestCancel(1, &own id, -1).
    int RequestRelease();

    // Folds every formation follower of the owning ship into
    // one speed / throttle / angular envelope; false (leaving *out as written so far) when the
    // owner has no watched object or no followers.
    bool ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out);

    SystemManager* GetOwner() const { return m_Owner; }
    void SetOwner(SystemManager* value) { m_Owner = value; }
    BaseWatcher const& GetFormationLeaderWatcher() const { return m_FormationLeaderWatcher; }
    // SystemManager::ClearFormationLeaderWatcherIfTarget clears either watcher in place.
    BaseWatcher& GetFormationLeaderWatcher() { return m_FormationLeaderWatcher; }
    BaseWatcher const& GetFollowLeaderWatcher() const { return m_FollowLeaderWatcher; }
    BaseWatcher& GetFollowLeaderWatcher() { return m_FollowLeaderWatcher; }
    unsigned char GetLeaderIdleFormation() const { return m_LeaderIdleFormation; }
    bool IsLeaderSuppressed() const { return m_LeaderSuppressed != 0; }

private:
    // Zeroes the per-leader bytes m_OrderPending .. m_BreakApartNotified (SetFormationLeader /
    // SetFollowLeader).
    void ClearLeaderStateBytes();
};

// ---------------------------------------------------------------------------
// SystemManager itself: the per-ship AI system block. IBehaviorManager's constructor
// allocates it, keeps it as m_Sys and calls SystemManager::Init right after the constructor.
// The original has no out-of-line destructor (see ~SystemManager in SystemManager.cpp).
// ---------------------------------------------------------------------------
class SystemManager
{
public:
    SystemManager();
    ~SystemManager();

    // The owner ship: the object of Watcher, or null. The original re-reads the watcher at
    // every use, so nothing is cached.
    IObjRW* OwnerObject() const { return WatchedObject(Watcher); }

    int OwnerObjectID;                                 // the owner's GetID, cached by SystemManager::Init
    // Back-pointer to the owning IBehaviorManager; zeroed by the constructor, set by
    // SystemManager::Init.
    IBehaviorManager* Owner;
    BaseWatcher Watcher;
    // The object database the owner is connected to, written only by
    // SystemManager::SetSharedListHead. CTargetManager::GetScanResponse calls its FindByID.
    IObjDB* ObjectDB;
    // Set when CRepairManager::RefreshFromPersonality /
    // SystemManagerGunGroupManager::RefreshFromPersonality took the formation leader's
    // parameters; SystemManager::Update clears it (and re-reads the own personality) once no
    // live leader is left.
    unsigned char LeaderParamsBorrowed;
    // The embedded ThrustManager. `Thrust.Owner != nullptr` is retail's "has this
    // ThrustManager been initialised yet" test.
    ThrustManager Thrust;

    SystemManagerTimerTable Timers;
    SystemManagerGunGroupManager GunGroups;
    FormationLeaderState FormationLeaders;
    CTargetManager Targeting;
    // The loot tractor record the loot behavior works on. TractorOwner is a SystemManager
    // back-pointer written only by SystemManager::Init; TractorTargetWatcher (zeroed by the
    // constructor, cleared first by the owning IBehaviorManager's destructor) watches the
    // object being tractored; TractorEquipID is SUBOBJ_ID_NONE from the constructor and filled
    // by SystemManager::Init through FindEquipment(&TractorEquipID, 1, EQUIP_TYPE_TRACTOR).
    SystemManager* TractorOwner;                       // not written by the constructor
    BaseWatcher TractorTargetWatcher;
    unsigned short TractorEquipID;

    // The CRepairManager (see above).
    CRepairManager Repair;

    // The own ship's AITarget record, every intercept-clearance helper's Elem.
    // SystemManager::Init and the tick store the owner's object into AttitudeRefIface and
    // Iface and clear the guards; the constructor zeroes only the guards and the two pointers.
    AITarget SelfTarget;

    pub::AI::Personality PersonalityData;

    // Stores newHead into ObjectDB and Timers' m_ObjectDB. If Timers' m_Owner names a live
    // SystemManager whose Watcher has a target and newHead is non-null, also empties the
    // cached AI target list (m_Built = 0, End = Begin).
    void SetSharedListHead(IObjDB* newHead);

    // Clears either of FormationLeaders' two BaseWatchers if its watched target's id matches
    // targetID.
    void ClearFormationLeaderWatcherIfTarget(int targetID);

    // The "personality changed" notification IBehaviorManager::SetPersonality fires: refresh
    // the gun groups' tunables, rebuild the timer thresholds, refresh the RepairManager's
    // thresholds (CRepairManager::RefreshFromPersonality), then copy
    // JobParams.ForceAttackFormation into FormationLeaders.
    void NotifyPersonalityChanged();

    // Called once from IBehaviorManager's constructor right after
    // SystemManager::SystemManager. Binds Watcher to object, stores manager in Owner, caches
    // the object's id in OwnerObjectID, arms the timer table and -- only when Watcher then
    // holds a live object -- initialises the ThrustManager, the gun groups, the
    // formation-leader state, the tractor record (owner + the first equipment id of
    // EQUIP_TYPE_TRACTOR) and the RepairManager, and binds the countermeasure droppers.
    // CTargetManager::Attach runs unconditionally. Returns true (the caller ignores it).
    bool Init(IObjRW* object, IBehaviorManager* manager);

    // The per-tick update, called from IBehaviorManager::UpdateBehaviorTick.
    void Update(float dt);
};

// SystemManager-scoped free functions (SystemManager.cpp).

