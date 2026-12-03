// SystemManager: the AI core of Common.dll that sits behind IBehaviorManager, with the helpers it
// embeds (ThrustManager, the AITarget cache record, the timer table, gun groups, repair and
// shield helpers).
//
// AITarget is the 0x88-byte AI-target cache record; one is embedded in SystemManager at +0x14FC
// for the ship itself. The steering helpers are in common_aisteer.h and the ideas in
// src/Common/AI/Ideas/.
//
// Retail: Common.dll, class SystemManager.

#pragma once

#include "Exports.h"
#include "Goods.h"   // BaseWatcher
#include "PubAI.h"     // pub::AI::Personality
// TargetManager (SystemManager+0x142C, by value). common_iface.h includes this header right
// after TargetManager's definition, so whichever of the two a translation unit names first,
// TargetManager is complete before SystemManager is read.
#include "IObjInspectImpl.h"

#include <cstddef>          // offsetof

class SystemManager;    // forward decl: SystemManagerTimerTable::Owner back-pointer
class IBehaviorManager; // forward decl: SystemManager::Owner back-pointer (pointer-only use here)
struct IObjDB;          // common_cobjdb.h -- SystemManager::m_ObjectDB (pointer-only use here)
struct IObjInspect;     // common_iface.h -- AITarget's two interface pointers

// ============================================================================
// AITarget -- the 0x88-byte AI-target cache record. One instance is embedded in
// SystemManager at +0x14FC (m_SelfTarget, the own ship); the timer table's
// std::vector<AITarget> (SystemManagerTimerTable::Targets, 0x88 stride, built by
// SystemManagerTimerTable::BuildAITargetList FUN_062e7580) holds the others. Every cached slice is filled
// lazily from Iface on first use and guarded by its own byte (+0x7C..+0x7F); the
// owner clears all four guards once per tick (SystemManager::Init / SystemManager::Update,
// AITarget::Init for vector elements).
// ============================================================================
struct AITarget
{
    // +0x00/+0x04, guarded by m_AttitudeValid: m_AttitudeRefIface->
    // get_attitude_towards_symmetrical(m_CachedAttitude, Iface, m_CachedReverseAttitude)
    // (AITarget::GetCachedRange, FUN_062e6a80). Both 0.0f when either interface is null or the
    // call fails. Consumers gate on `<= -0.6f` / `<= -0.2f` (hostile enough).
    float m_CachedAttitude;
    float m_CachedReverseAttitude;

    // +0x08, guarded by m_FlagsValid: Iface->get_type(m_CachedFlags) (GetFlags).
    unsigned m_CachedFlags;

    // +0x0C/+0x18, guarded by m_PosValid: one Iface->get_physical_radius(m_CachedRadius,
    // m_CachedPos) call (RefreshPos; the radius out-param is pushed first).
    Vector m_CachedPos;
    float m_CachedRadius;

    // +0x1C..+0x7B, guarded by m_CornersValid: world-space bounding-box corners from
    // TransformBoundingBoxCorners (FUN_062e4910) over Iface's transform and extents.
    Vector m_CachedCorners[8];

    unsigned char m_AttitudeValid;   // +0x7C
    unsigned char m_FlagsValid;      // +0x7D
    unsigned char m_PosValid;        // +0x7E
    unsigned char m_CornersValid;    // +0x7F

    // +0x80: the reference object the attitude pair is measured against (the list
    // owner's own ship). +0x84: this record's object; every other slice comes from it.
    IObjInspect* m_AttitudeRefIface;
    IObjInspect* m_Iface;

    // FUN_062d09b0: writes both interface pointers (attitude reference first) and clears
    // the four guards.
    void Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface);

    // FUN_062ca1b0. The guard is raised after the vcall.
    unsigned GetFlags();

    // FUN_062c47c0. The guard is raised before the vcall. Most retail call sites inline it.
    void RefreshPos();

    // FUN_062e6a80. Its seven callers are in the IUStateGraph cluster; it lives here beside
    // the other AITarget accessors.
    //
    // Lazily-caches a {Low, High} float pair (Elem+0x00/+0x04) behind a RangeValid
    // guard (Elem+0x7C), refreshed through a SECOND, independent vtable pointer
    // (Elem+0x80, distinct from the Intercept-clearance cluster's Elem+0x84
    // Iface) at slot 0x6C: `bool __thiscall RangeIface->vt[0x6C](RangeIface,
    // float* OutLow, void* Iface, float* OutHigh)` -- Iface (Elem+0x84) is passed
    // through unchanged as the query's own middle argument. If RangeIface or
    // Iface is null, or the vtable call returns false, CachedLow/CachedHigh are
    // forced to 0.0f/0.0f instead.
    void GetCachedRange(float* outLow, float* outHigh);
};
static_assert(sizeof(AITarget) == 0x88, "AITarget must match retail's 0x88-byte AI-target cache record");
static_assert(offsetof(AITarget, m_CachedFlags) == 0x08, "AITarget+0x08 CachedFlags");
static_assert(offsetof(AITarget, m_CachedPos) == 0x0C, "AITarget+0x0C CachedPos");
static_assert(offsetof(AITarget, m_CachedRadius) == 0x18, "AITarget+0x18 CachedRadius");
static_assert(offsetof(AITarget, m_CachedCorners) == 0x1C, "AITarget+0x1C CachedCorners");
static_assert(offsetof(AITarget, m_AttitudeValid) == 0x7C, "AITarget+0x7C bAttitudeValid");
static_assert(offsetof(AITarget, m_FlagsValid) == 0x7D, "AITarget+0x7D bFlagsValid");
static_assert(offsetof(AITarget, m_PosValid) == 0x7E, "AITarget+0x7E bPosValid");
static_assert(offsetof(AITarget, m_CornersValid) == 0x7F, "AITarget+0x7F bCornersValid");
static_assert(offsetof(AITarget, m_AttitudeRefIface) == 0x80, "AITarget+0x80 AttitudeRefIface");
static_assert(offsetof(AITarget, m_Iface) == 0x84, "AITarget+0x84 Iface");

// ============================================================================
// SystemManager — ctor FUN_062e6260. Its sole caller, IBehaviorManager's ctor FUN_062d2220,
// allocates operator new(0x195C) and stores it at IBehaviorManager+0x08 (Sys). Sub-objects in
// construction order (sizes from the ctor's LEA sequence):
//
//   +0x00           int    m_OwnerObjectID  -- never written by the ctor
//   +0x04  IBehaviorManager* Owner         -- zeroed at the end of the ctor; set by
//                     SystemManager::Init (FUN_062e6490). ThrustManager::CheckSteeringGate
//                     reads it through ThrustManager::Owner.
//   +0x08  (0x08)   BaseWatcher Watcher    -- zeroed
//   +0x10           IObjDB* m_ObjectDB       -- zeroed at the end
//   +0x14           byte   m_LeaderParamsBorrowed (+pad) -- zeroed at the end
//   +0x18  (0x1C)   ThrustManager Thrust   -- the ctor zeroes only its first dword;
//                     SystemManager::Init initialises the rest (see ThrustManager below).
//   +0x34  (0xF8)   SystemManagerTimerTable Timers -- ctor FUN_062e6af0; embeds 11x
//                     SustainedThresholdTimer.
//   +0x12C (0x1238) SystemManagerGunGroupManager m_GunGroups -- ctor FUN_062e9330. Two
//                     0x40-slot, 0x20-stride gun-group arrays plus LauncherFireCacheSlot[16]
//                     at m_GunGroups+0x1098.
//   +0x1364 (0xC8)  FormationLeaderState m_FormationLeaders -- ctor FUN_062ebbc0.
//   +0x142C (0x6C)  TargetManager Targeting (common_iface.h) -- ctor FUN_062ed570; vftable
//                     .rdata:063a0888 (base IObjInspect::SubtargetEnumerator).
//   +0x1498         SystemManager* m_TractorOwner -- not written by the ctor; the loot tractor
//                     record's first dword (SystemManager::Init stores the SystemManager into it).
//   +0x149C (0x08)  BaseWatcher m_TractorTargetWatcher -- zeroed
//   +0x14A4         short  TractorEquipId (+pad) -- SUBOBJ_ID_NONE (0)
//   +0x14A8 (0x54)  RepairManager Repair -- ctor inline in FUN_062e6260; its +0x50
//                     m_CheckTimer (absolute +0x14F8) is not written by the ctor.
//   +0x14FC (0x88)  AITarget m_SelfTarget -- the own ship's AI-target record (every
//                     intercept-clearance helper's "Elem"). The ctor writes only its
//                     guards and interface pointers; SystemManager::Init and the tick fill
//                     m_AttitudeRefIface and Iface (the own ship's IObjInspect).
//   +0x1584 (0x3D8) pub::AI::Personality m_PersonalityData -- the last member.
//
// Retail has no out-of-line destructor: ~IBehaviorManager (FUN_062d2530) inlines it as
// the member unwind (see ~SystemManager in common_systemmanager.cpp).
// ============================================================================

// The Mode argument of ThrustManager::SetThrottle (FUN_062e89a0); any other value does nothing.
enum ThrottleMode
{
    THROTTLE_MODE_ENGINE = 0,   // the engine throttle, clamped to [-1, 1]; leaves cruise
    THROTTLE_MODE_CRUISE = 2,   // the cruise throttle, clamped to [0, 1.2]; may engage cruise
};

// ---------------------------------------------------------------------------
// ThrustManager — SystemManager+0x18, 0x1C bytes. A retail class: Common.dll exports
// ?engage_cruise@ThrustManager@@QAEX_N@Z (ordinal 2476, .text:062e90a0) and nothing else of
// it. Layout from SystemManager::Init's (FUN_062e6490) initialiser block plus the methods;
// +0x19..+0x1B are never touched, so the record pads to 0x1C, where Timers begins.
// SystemManager+0x18 holds the SystemManager itself because it is ThrustManager::Owner.
// Every method is __thiscall on the ThrustManager in retail (callers form
// `ECX = Sys + 0x18`). Definitions: common_thrustmanager.cpp.
// ---------------------------------------------------------------------------
struct ThrustManager
{
    // +0x00: back-pointer to the owning SystemManager. Every method resolves
    // Owner->Watcher (+0x08) through the module-wide -8 Watchable->IObjRW downcast.
    SystemManager* m_Owner;

    // +0x04: upper clamp applied to SetThrottle's incoming throttle. Initialised to 5.0f.
    // Retail's name is unknown.
    float m_MaxThrottle;

    // +0x08: SetAxisThrottle (FUN_062e8c20) refreshes it from IObjInspect::get_axis_throttle,
    // compares it against the request with a squared-delta epsilon (DAT_063a07e4) and, on
    // any differing axis, calls IObjAffect::set_axis_throttle and copies the request in.
    // Zeroed by the initialiser.
    Vector m_AxisThrottle;

    // +0x14: "cruise is currently commanded on". engage_cruise writes it; SetThrottle
    // reads and writes it.
    unsigned char m_CruiseEngaged;

    // +0x15: "cruise is unobstructed". 1 from the initialiser, re-armed each tick from
    // PathfindManager::IsCruiseUnobstructed (FUN_062de160). engage_cruise refuses to engage
    // while it is 0; SetThrottle downgrades Mode 2 to Mode 0 on it. Name from that writer.
    unsigned char m_CruiseUnobstructed;

    // +0x16: the engine activation last requested through SetEngineActive (FUN_062e91d0).
    // Zeroed by the initialiser; nothing else touches it.
    unsigned char m_EngineActive;

    // +0x17: the auto-level switch. Only writer after the initialiser is
    // SetSteeringFallbackFlag, reached solely from the export
    // IBehaviorManager::update_current_behavior_auto_level(bool). CheckSteeringGate's final
    // fallback.
    unsigned char m_AutoLevel;

    // +0x18: the auto-avoidance switch. 1 from the initialiser, cleared when the watched
    // object is_player() -- a player starts with it off. Written by the export
    // IBehaviorManager::update_current_behavior_auto_avoidance(bool) (tail jump into
    // SetAutoAvoidance). Read by the SystemManager tick. Retail's member name is unknown.
    unsigned char m_AutoAvoidance;


    // .text:062e90a0. An ordinary member so the compiler emits retail's __thiscall.
    COMMON_API void EngageCruise(bool engage);  // retail: engage_cruise

    // .text:062e92d0 / .text:062e92e0.
    void SetSteeringFallbackFlag(unsigned char value);
    bool CheckSteeringGate();

    // 0x06263bd0, an ICF-folded `byte [ECX+0x18] = arg; return arg` body (Ghidra labels it
    // CNudgeEngine::Activate). Reached on this class only through
    // update_current_behavior_auto_avoidance with ECX = Sys+0x18.
    bool SetAutoAvoidance(bool on);

    // FUN_062e91d0. Unless the owner ship is missing: when the ship is the player, or
    // bActive differs from m_EngineActive, finds the ship's engine; when it exists, is not
    // destroyed and its active bit differs from bActive, switches it through
    // IObjAffect::slot_4c(&Id, bActive, -1). Then m_EngineActive = bActive.
    void SetEngineActive(bool active);

    // FUN_062e8c20. Unless the owner ship is missing or get_axis_throttle(m_AxisThrottle)
    // fails: when Wanted differs from the refreshed cache on some axis by more than the
    // epsilon, set_axis_throttle(Wanted) and m_AxisThrottle = Wanted.
    void SetAxisThrottle(Vector const& wanted);

    // FUN_062e9030. SetEngineActive(true); then, when get_strafe_dir succeeds and answers
    // something other than Dir, set_strafe_dir(Dir).
    void SetStrafeDir(StrafeDir dir);

    // FUN_062e9120. Nothing while the ship cruises outside a trade lane. Otherwise
    // SetEngineActive(true) when bActive, and the thrusters (afterburner) are switched
    // through IObjAffect::slot_54(bActive, -1) unless are_thrusters_active already answers
    // bActive.
    void SetThrustersActive(bool active);

    // FUN_062e89a0. Mode 2 sets the throttle (clamped to m_MaxThrottle, then [0, 1.2]) and,
    // for a positive throttle on an unobstructed path, engages cruise; Mode 0 disengages
    // cruise and sets the throttle clamped to [-1, 1]. Mode 2 falls back to 0 while
    // !m_CruiseUnobstructed; any other Mode does nothing. False only when the owner ship is
    // missing.
    bool SetThrottle(float throttle, int mode);

    // FUN_062e8ce0. SetEngineActive(true); turns WorldDir (normalised when longer than 1)
    // into ship space and hands it to IObjAffect::set_nudge_vec unless the ship's current
    // nudge already matches it within 1e-6 on every axis.
    void SetNudgeDirection(Vector const& worldDir);

    // FUN_062e8e60. Blends
    // the ship's current nudge (in world space, dropped unless it points within acos(0.99)
    // of WorldDir) with WorldDir scaled by 1.5 * DeltaTime * |WorldDir| when WorldDir is the
    // longer of the two, and hands the result to SetNudgeDirection.
    void BlendNudgeDirection(Vector const& worldDir, float deltaTime);

private:
    // The owner's watched ship: `[Owner+8] ? [Owner+8] - 8 : 0` (the -8 Watchable
    // adjustment), which every method above re-evaluates before each use.
    IObjRW* OwnerShip() const;
};

static_assert(sizeof(ThrustManager) == 0x1C,
    "ThrustManager occupies SystemManager+0x18..+0x34 exactly (Timers starts at +0x34)");
static_assert(offsetof(ThrustManager, m_MaxThrottle) == 0x04, "ThrustManager+0x04 MaxThrottle");
static_assert(offsetof(ThrustManager, m_AxisThrottle) == 0x08, "ThrustManager+0x08 AxisThrottle");
static_assert(offsetof(ThrustManager, m_CruiseEngaged) == 0x14, "ThrustManager+0x14 bCruiseEngaged");
static_assert(offsetof(ThrustManager, m_CruiseUnobstructed) == 0x15, "ThrustManager+0x15 bCruiseUnobstructed");
static_assert(offsetof(ThrustManager, m_EngineActive) == 0x16, "ThrustManager+0x16 bEngineActive");
static_assert(offsetof(ThrustManager, m_AutoLevel) == 0x17, "ThrustManager+0x17 bAutoLevel");
static_assert(offsetof(ThrustManager, m_AutoAvoidance) == 0x18, "ThrustManager+0x18 bAutoAvoidance");

// SystemManager::Init's (FUN_062e6490) ThrustManager initialiser block. Separate from any
// constructor because retail runs it late, once the owner's Watcher has a live target;
// SystemManager's ctor leaves this range alone.
void InitThrustManager(ThrustManager* self, SystemManager* owner);

// ---------------------------------------------------------------------------
// AITargetVector — retail's `std::vector<AITarget>` layout, embedded at
// SystemManagerTimerTable+0x0C (absolute SystemManager+0x40). Defined here so the timer
// table can hold it by value; common_aitargetlist.h's FAiTargetList aliases the table.
// ---------------------------------------------------------------------------
struct AITargetVector
{
    // +0x00: the (empty, padded) allocator member; retail's ctor writes one byte here.
    unsigned char m_AllocatorPad[4];
    AITarget* m_Begin;   // +0x04  _First
    AITarget* m_End;     // +0x08  _Last  (one past the live range)
    AITarget* m_Cap;     // +0x0C  _End   (one past the allocated range)

    // FUN_062ed140, __thiscall(this=the
    // vector) + 3 stack args (RET 0xc): MSVC 7.0's
    // `std::vector<AITarget>::insert(iterator Where, size_type Count, const
    // AITarget& Value)` / `_Insert_n`, all three branches. Growth, when needed,
    // is `NewCapacity = size() + max(size(), Count)`, allocated with a raw
    // `operator new` and released with `operator delete` (0x06391d5a) -- no
    // element destructors run because the element type has none. The only live
    // call site (FUN_062e7580) always uses Where == End and Count == 1, i.e.
    // push_back; the other two branches are ported too.
    void InsertAITargets(AITarget* where, unsigned count, AITarget const& value);
};
static_assert(sizeof(AITargetVector) == 0x10, "AITargetVector must be 0x10 bytes");
static_assert(offsetof(AITargetVector, m_Begin) == 0x04, "AITargetVector+0x04 Begin");
static_assert(offsetof(AITargetVector, m_End) == 0x08, "AITargetVector+0x08 End");
static_assert(offsetof(AITargetVector, m_Cap) == 0x0C, "AITargetVector+0x0C Cap");

// ---------------------------------------------------------------------------
// SustainedThresholdTimer -- 0x10 bytes; eleven of them sit in SystemManagerTimerTable at
// +0x28 (retail ctor FUN_062e6af0 writes {0, 100.0f, 1.0f, 0.0f} into each).
// ---------------------------------------------------------------------------
struct SustainedThresholdTimer
{
    unsigned char m_Active;       // +0x00 latched once Level exceeds m_TriggerThreshold
    float m_TriggerThreshold;     // +0x04
    float m_Duration;             // +0x08 how long the latch holds
    float m_Accumulator;          // +0x0C time spent latched

    // FUN_062e6a20. Latches when Level > 0 and Level > m_TriggerThreshold; while latched,
    // accumulates DeltaTime and answers true until the unrounded sum exceeds Duration, which
    // clears the latch and answers false. Definition: common_aifirecontrol.cpp.
    bool Update(float deltaTime, float level);
};
static_assert(sizeof(SustainedThresholdTimer) == 0x10, "SustainedThresholdTimer must match retail's 16-byte raw layout");

// ---------------------------------------------------------------------------
// SystemManagerTimerTable — SystemManager+0x34, ctor FUN_062e6af0. Also the AI "hostile
// candidate" target list the 0x062e7580-0x062e8400 cluster works on
// (common_aitargetlist.{h,cpp}; its FAiTargetList is an alias of this struct). The ctor
// builds an empty vector at +0x0C and clears m_KeepCache.
// ---------------------------------------------------------------------------
// Doubly-linked circular list node: {next, prev, embedded BaseWatcher}, 0x10 bytes (the
// size of both retail operator new calls, sentinel and node).
struct SystemManagerTimerListNode
{
    SystemManagerTimerListNode* next;  // +0x00
    SystemManagerTimerListNode* prev;  // +0x04
    unsigned char watcher[8];          // +0x08, BaseWatcher-sized payload
};

struct SystemManagerTimerTable
{
    // +0x00: not written by the ctor; SystemManager::SetSharedListHead (FUN_062e68e0) stores
    // its IObjDB* here as well as in SystemManager::m_ObjectDB. SystemManagerTimerTable::AppendTimerListEntry
    // (FUN_062e8720) calls its FindByID.
    IObjDB* m_ObjectDB;

    // +0x04: back-pointer to the owning SystemManager, set by SystemManagerTimerTable::Arm
    // (not by the ctor) and read directly, with no -8 adjustment.
    SystemManager* m_Owner;

    // +0x08: the scanner's equipment id, whose status gates the whole list rebuild.
    // SystemManagerTimerTable::Arm fills it via find_equipment(&m_ScannerEquipID, 1, 0x80000);
    // SystemManagerTimerTable::BuildAITargetList passes it to get_equipment_status as `unsigned short const&`.
    unsigned short m_ScannerEquipID;

    // +0x0C (absolute SystemManager+0x40): the target list itself.
    AITargetVector m_Targets;

    // +0x1C: set once the list has been built at least once. Not written by the ctor;
    // cleared by SystemManager::SetSharedListHead and SystemManagerTimerTable::Arm.
    unsigned char m_Built;
    // +0x1D: when clear, the list is dropped and rebuilt on every call; when
    // set (together with m_Built) the cached list is returned untouched. Also
    // forwarded verbatim as get_scanlist's `bFlag` argument, where it means
    // "do not clear the scanner's cache first".
    unsigned char m_KeepCache;

    // +0x20: per-tick multiplier for Level's passive decay (SystemManagerTimerTable::Update:
    // `Level -= m_DecayRate * m_DecayScale * DeltaTime`).
    float m_DecayRate;

    // +0x24: shared "signal level" compared against every SustainedThresholdTimer's
    // m_TriggerThreshold each tick (SystemManagerTimerTable::Update) and accumulated into by
    // SystemManagerTimerTable::AccumulateTimerLevel when a matching, in-range candidate is found.
    float m_Level;

    // +0x28..+0xD8: 11 SustainedThresholdTimer records, each constructed to {Active=0,
    // m_TriggerThreshold=100.0f, Duration=1.0f, Accumulator=0.0f}. Thresholds and durations are
    // loaded in SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality (common_sysmgr_timertable.cpp).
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
    SustainedThresholdTimer m_Timers[TIMER_CHANNEL_COUNT];

    float m_DecayScale;              // +0xD8 = 0.5f, the second factor of Level's decay
    unsigned char Reserved0xDC;    // +0xDC uninitialized-in-retail artifact byte (Ghidra's `local_11`)
    SystemManagerTimerListNode* m_ListHeadNode; // +0xE0: heap-allocated (operator_new(0x10)) empty
                                    // self-referential 2-pointer circular-list sentinel
    int m_ListCount;                 // +0xE4 = 0
    // +0xE8: a BaseWatcher (FUN_062e6d40 calls set / set_pointer on it) holding the
    // current best missile-reaction candidate. Raw bytes so
    // SystemManagerTimerTable::Construct's whole-struct memset stays valid.
    unsigned char m_BestCandidateWatcherBytes[0x08]; // +0xE8..+0xF0
    int Gap0xF0;                   // +0xF0 genuine gap, never written by the ctor
    float m_BestValueSoFar;          // +0xF4 = FLT_MAX sentinel

    // FUN_062d2700, the table's out-of-line destructor (reached from the SystemManager
    // ctor's EH unwind; IBehaviorManager's dtor inlines the same steps). Clears the +0xE8
    // watcher, tears down the candidate list (nodes, sentinel, +0xE0 / +0xE4), then frees
    // the Targets buffer and zeroes its pointers.
    ~SystemManagerTimerTable();

    // The Active byte of Timers[0..5] (+0x28 + 0x10 * N). common_sysmgr_timertable.cpp.
    bool IsTimer0Active() const;    // FUN_062e8810
    bool IsTimer1Active() const;    // FUN_062e8820
    bool IsTimer2Active() const;    // FUN_062e8860
    bool IsTimer3Active() const;    // FUN_062e8830
    bool IsTimer4Active() const;    // FUN_062e8850
    bool IsTimer5Active() const;    // FUN_062e8840

    // FUN_062e74a0. m_ObjectDB->FindByID(Id), returned only when the found object's get_id()
    // equals *Id; null when *Id is 0, m_ObjectDB is null or nothing is found.
    IObjRW* FindVerifiedObject(unsigned const* id) const;

    // FUN_062e7400: for a moon/planet base (type & 3), walks m_ObjectDB's docking rings (type
    // mask 0x20) and returns the first whose get_dock_target equals the base's get_base id;
    // null otherwise. Defined in common_sysmgr_timertable.cpp.
    IObjRW* FindObjectDockingAtBase(IObjInspect const* baseIface) const;

    // FUN_062e8400. True when some target of SystemManagerTimerTable::BuildAITargetList with a type in 0x7f0000 lies
    // ahead of the own ship (Owner's +0x14FC record) within MaxRange, moves faster than 10,
    // heads the same way (forward dot > 0.95f), is hostile (attitude <= -0.6f) and lies within
    // MaxAngle radians of the own forward axis. Definition: common_sysmgr_timertable.cpp.
    bool HasTargetInForwardArc(float maxAngle, float maxRange);

    // FUN_062e74e0. Unless the own ship (Owner->Watcher) is missing or its scanner
    // (m_ScannerEquipID) reports EQUIP_STATUS_FLAG_DESTROYED, OutList = the ship's
    // get_scanlist(FilterMask, m_KeepCache); true when that answered 0. Callers test OutList.
    // Definition: common_sysmgr_timertable.cpp.
    bool GetOwnScanList(ScanList const*& outList, unsigned filterMask);

    void Construct();

    // FUN_062e8720. Source is an id block {OwnerId, missile id}
    // (IBehaviorManager::Slot00 event 6, sent by Server StarSystem::CreateGuided).
    // Looks the missile up with Self->m_ObjectDB->FindByID(&Source[1]) and appends a
    // node watching it onto the circular sentinel list at
    // Self->m_ListHeadNode/Self->ListCount.
    void AppendTimerListEntry(void* source);

    // FUN_062e86d0. If Candidate's id (its own +8 field) matches the
    // owning SystemManager's current ExternalIface id, and Candidate's state
    // (+0x14) is in the open range (1,8), accumulates Candidate's value (+0x18)
    // into Self->Level.
    void AccumulateTimerLevel(void* candidate);

    // FUN_062e8870. True if the current best-candidate distance
    // (Self->m_BestValueSoFar) falls under any of the owning SystemManager's
    // pub::AI::Personality::MissileReaction range thresholds.
    bool HasMissileReactionTarget() const;

    // FUN_062e6c60. Arms the timer table for a newly attached Owner: stores Self->Owner once
    // Owner->Watcher holds a live object, looks up the object's scanner
    // (find_equipment(&m_ScannerEquipID, 1, 0x80000)) and on success sets m_DecayRate = MaxHitPts +
    // MaxShield (the second out-params of get_status and get_shield_status).
    bool Arm(SystemManager* owner);

    // FUN_062e72d0, thiscall on &SystemManager::Timers. Rebuilds all eleven
    // SustainedThresholdTimer slots' m_TriggerThreshold/Duration pairs from the owning
    // SystemManager's Personality, scaling every threshold by Timers::m_DecayRate. Returns true.
    bool RefreshTimerThresholdsFromPersonality();

    // FUN_062e6d40, thiscall on &Timers. Walks the candidate list
    // SystemManagerTimerTable::AppendTimerListEntry builds, garbage-collecting dead nodes, and picks the
    // nearest candidate that is (a) in front of the owner (positive dot of owner-to-candidate
    // against the candidate's velocity), (b) inside Personality.MissileReaction
    // .evadeMissileDistance of the owner's cached centre and (c) nearer than anything so far;
    // leaves it in BestCandidateWatcher and a closing-rate estimate in m_BestValueSoFar
    // (FLT_MAX when nothing qualified). UnusedArg is retail's unread stack argument; the
    // caller passes its DeltaTime.
    void UpdateCandidateScan(float unusedArg);

    // FUN_062e7010, thiscall on &Timers. Runs the candidate scan above,
    // advances all eleven SustainedThresholdTimer slots against Timers::Level, then
    // decays Level by m_DecayRate * m_DecayScale * DeltaTime, clamped at zero.
    void Update(float deltaTime);

    // FUN_062e7a30. "Pick the obstacle worth dodging": the owner sweeps its own bounding volume
    // forward along its heading for a look-ahead time T and returns the NEAREST
    // scanner contact that volume would run into. The result feeds straight into
    // ComputeShapeBiasedAvoidDirection (FUN_062e55b0) as its `Target`.
    //
    // Retail is __thiscall (RET 8) on SystemManagerTimerTable (sole caller .text:062de098
    // passes EBX+0x34), exposed here as a free function taking the receiver explicitly.
    // It reads this+0x04 Owner (the SystemManager; +0x14FC its AITarget, +0x08 its
    // Watcher), +0x08 m_ScannerEquipID and +0x1D m_KeepCache (get_scanlist's bFlag).
    //
    // ExcludeId is compared against each candidate's get_id() and rejects on a
    // match; TypeMask is ANDed with the candidate's cached get_type() flags.
    // Returns the winning candidate's IObjInspect*, or null.
    //
    // Reject chain keeps candidates with heading dot >= 0 (ahead), LenSq <= Reach*Reach
    // and m_CachedRadius <= 1000.0f. Type flag bit 29 set selects TransformedBoxesIntersect,
    // clear selects SweptSphereCollisionTime.
    IObjInspect* FindClosestObstacleToAvoid(unsigned excludeID, unsigned typeMask);

    bool MissileWithinReaction00() const;
    bool MissileWithinReaction04() const;
    bool MissileWithinReaction08() const;

    // FUN_062e77e0, __thiscall(this = the list), no
    // arguments. `m_Built = 0; Targets.End = Targets.Begin` -- the same inlined, never-iterating
    // erase(begin(), end()) shape, but without ClearAiTargetVector's destroy-range call. Sole
    // caller TargetManager::GetScanResponse (FUN_062eeb70, .text:062eeb89).
    void ResetAITargetList();

    // FUN_062e7580 (194 instructions), __thiscall, no stack args, returns a pointer to
    // Self->Targets.
    //
    // Rebuilds the list of nearby objects the owner's scanner can see, unless a
    // cached list is still considered good:
    //   1. If m_KeepCache is clear, ClearAiTargetVector first (0x062e7595; its shift loop is
    //      seeded from End, `MOV EAX,EDX` at 0x062e75a0, so it never runs).
    //   2. If m_Built AND m_KeepCache are both set, return the cached vector
    //      untouched (0x062e75d3-0x062e75df).
    //   3. Set m_Built, then recover the owner's own IObjRW from
    //      SystemManager::Watcher (+0x08) by the "-8 Watchable adjustment": the
    //      watcher stores the target's Watchable sub-object, which IObjRW places
    //      at its own +0x08 (IObjRW : IObjInspect, IObjAffect, Watchable), so
    //      subtracting 8 recovers the object. Bail out returning the vector
    //      as-is if nothing is watched.
    //   4. IObjInspect::get_equipment_status(Status, m_ScannerEquipID) -- bail if
    //      Status.Flags has EQUIP_STATUS_FLAG_DESTROYED (0x02).
    //   5. IObjInspect::get_scanlist(List, 0x7FFDFF, m_KeepCache) -- bail unless
    //      it returns 0. The 0x7FFDFF mask is the object-type set to scan for.
    //   6. Reserve exactly List->Count elements if the CURRENT CAPACITY (not the
    //      size) is smaller, by hand: operator new, CopyElemRange the live range
    //      into the new buffer, DestroyAiTargetRange the old range, operator
    //      delete the old buffer, then Cap/End/Begin.
    //   7. For each of List->Count entries, take the watched Watchable, apply the
    //      same -8 adjustment, build a fresh AITarget whose m_AttitudeRefIface is
    //      the OWNER's object and whose Iface is the candidate, prime
    //      m_CachedFlags via get_type, and append it if
    //      `(m_CachedFlags & 0x7FFDFF) != 0`.
    AITargetVector* BuildAITargetList();

    // FUN_062e7820 (163 instructions), __thiscall, no stack args, returns float: the body of
    // the exported IBehaviorManager::get_closest_trailing_ship.
    //
    // Walks SystemManagerTimerTable::BuildAITargetList's result and returns the distance to the nearest
    // candidate that passes every gate, or FLT_MAX when none does:
    //   * m_CachedFlags & 0x7F0000 (a ship-ish object type)
    //   * !is_player()                                        (slot +0x0BC)
    //   * get_target(Other) yields a non-null target          (slot +0x074)
    //   * that target's get_id() equals the owner's get_id()  (slot +0x020)
    //     -- i.e. the candidate is currently targeting US
    //   * IsTargetCoAlignedAndAhead(Candidate, OwnerElem, 0.0f)
    //   * m_CachedAttitude <= -0.2f (.rdata:063a0794) -- hostile enough
    // Distance uses retail's FastInvSqrt idiom (`FastInvSqrt(d2) * d2`), not a
    // real sqrt, and both endpoints come from the cached-position idiom. The
    // "owner element" is `SystemManager + 0x14FC`, the single embedded AITarget
    // the Intercept-clearance cluster already documents.
    float GetClosestTrailingShipDistance();

    // FUN_062e8280 (129 instructions), __thiscall + one float stack arg (RET 0x4), returns
    // IObjInspect* or null.
    //
    // Returns the interface of the physically nearest candidate that is hostile
    // and (optionally) close enough, or null:
    //   * m_CachedFlags & 0x7F0000
    //   * m_CachedAttitude <= -0.6f (.rdata:063a0790)
    //   * when MaxClearance >= 0.0f, also
    //     GetInterceptClearance(OwnerElem, Candidate) < MaxClearance. A negative
    //     MaxClearance skips this gate entirely (retail's own
    //     `FCOMP 0.0f; JNP` at 0x062e835b), which is how callers ask for
    //     "nearest hostile at any range".
    //   * among the survivors, minimum Distance3(OwnerPosition, m_CachedPos),
    //     seeded at 100000.0f (.rdata:0x47C35000) -- so a candidate farther than
    //     100km is never returned even if it is the only one.
    // OwnerPosition comes from GetIfacePositionOrZero on the owner's
    // own object, resolved through the same -8 Watchable adjustment.
    IObjInspect* FindClosestHostileTarget(float maxClearance);
};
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
static_assert(offsetof(SystemManagerTimerTable, m_BestCandidateWatcherBytes) == 0xE8,
    "SystemManagerTimerTable+0xE8 BestCandidateWatcher (a real BaseWatcher)");
static_assert(offsetof(SystemManagerTimerTable, m_BestValueSoFar) == 0xF4, "SystemManagerTimerTable+0xF4 BestValueSoFar");

// SystemManagerTimerTable-scoped free functions (common_sysmgr_timertable.cpp).

// ---------------------------------------------------------------------------
// SystemManagerGunGroupManager -- SystemManager+0x12C, 0x1238 bytes; ctor FUN_062e9330.
// No vtable and no RTTI, so retail's class name is unknown. Every method below
// is thiscall on &SystemManager::m_GunGroups in retail.
//
// It runs the AI's guns and mine droppers: ResolveHardpoints fills Guns from
// find_equipment(EQUIP_TYPE_GUN) and m_MineDroppers from find_equipment(EQUIP_TYPE_MINE_DROPPER);
// RefreshFromPersonality copies the +0x103C..+0x1088 tunables from the Personality's
// m_GunParams / m_MineParams / m_MissileParams (field names below follow the INI keys Content's
// personality loader reads into them); UpdateTimers advances every slot's burst phase; the
// Update*State methods fire. The countermeasure droppers have their own block at +0x1218.
// ---------------------------------------------------------------------------

// One gun or mine-dropper record, 0x20 bytes, natural padding. The ctor writes +0x02..+0x04 = 0,
// burstTime 3.0f, noBurstTime 1.5f, fireInterval 0.5f, Phase 0 and +0x1C = 0; the padding
// (+0x05..+0x07, +0x1D..+0x1F) is never written.
struct GunGroupSlot
{
    // munitionKind: PopulateSlots maps get_equipment_val(EQUIP_VAL_MUNITION_KIND) 0 / 1 / 2 / 3 to
    // 0 / 1 / 2 / 4 and forces mine droppers to 3; 5 until a slot is classified.
    enum : int
    {
        KIND_PLAIN = 0,              // munition without a seeker
        KIND_SEEKER = 1,             // munition with a seeker
        KIND_TORPEDO = 2,            // munition of HpType 0xa (HP_TYPE_TORPEDO)
        KIND_MINE_DROPPER = 3,
        KIND_CRUISE_DISRUPTOR = 4,
        KIND_UNCLASSIFIED = 5,
    };

    unsigned short hardpointID;     // +0x00
    unsigned char autoTurret;      // +0x02 EQUIP_VAL_AUTO_TURRET
    unsigned char seekerMunition;  // +0x03 EQUIP_VAL_SEEKER
    unsigned char fireTick;        // +0x04 UpdateTimers: set on the tick Phase crosses a fireInterval boundary
    int munitionKind;               // +0x08
    float burstTime;                // +0x0C Phase runs up to this ...
    float noBurstTime;              // +0x10 ... then restarts at -noBurstTime
    float fireInterval;             // +0x14
    float phase;                    // +0x18 >= 0 inside a burst
    unsigned char Field_0x1C;       // +0x1C 0 from the ctor (FUN_062e9330 puVar1[0x19]); no other access
};
static_assert(sizeof(GunGroupSlot) == 0x20, "FGunGroupSlot sizeof 0x20");
static_assert(offsetof(GunGroupSlot, autoTurret) == 0x02, "FGunGroupSlot+0x02 bAutoTurret");
static_assert(offsetof(GunGroupSlot, seekerMunition) == 0x03, "FGunGroupSlot+0x03 bSeekerMunition");
static_assert(offsetof(GunGroupSlot, fireTick) == 0x04, "FGunGroupSlot+0x04 bFireTick");
static_assert(offsetof(GunGroupSlot, munitionKind) == 0x08, "FGunGroupSlot+0x08 MunitionKind");
static_assert(offsetof(GunGroupSlot, burstTime) == 0x0C, "FGunGroupSlot+0x0C BurstTime");
static_assert(offsetof(GunGroupSlot, noBurstTime) == 0x10, "FGunGroupSlot+0x10 NoBurstTime");
static_assert(offsetof(GunGroupSlot, fireInterval) == 0x14, "FGunGroupSlot+0x14 FireInterval");
static_assert(offsetof(GunGroupSlot, phase) == 0x18, "FGunGroupSlot+0x18 Phase");
static_assert(offsetof(GunGroupSlot, Field_0x1C) == 0x1C, "FGunGroupSlot+0x1C");

// One line-of-fire cache record (m_GunGroups+0x1098, sixteen of them), 0x18 bytes, natural
// padding. Keyed by (TargetId, HardpointId); see IsLineOfFireBlocked and UpdateTimers.
struct FLauncherFireCacheSlot
{
    unsigned char inUse;            // +0x00
    unsigned targetID;              // +0x04
    unsigned short hardpointID;     // +0x08
    float age;                      // +0x0C since claimed or last recomputed; evicted past 10 s
    float refreshTimer;             // +0x10 while fresh, counts to 1 s, then needsRefresh
    unsigned char needsRefresh;     // +0x14 stale: the next query recomputes
    unsigned char blocked;         // +0x15 the cached answer
};
static_assert(sizeof(FLauncherFireCacheSlot) == 0x18, "FLauncherFireCacheSlot sizeof 0x18");
static_assert(offsetof(FLauncherFireCacheSlot, targetID) == 0x04, "FLauncherFireCacheSlot+0x04 TargetId");
static_assert(offsetof(FLauncherFireCacheSlot, hardpointID) == 0x08, "FLauncherFireCacheSlot+0x08 HardpointId");
static_assert(offsetof(FLauncherFireCacheSlot, age) == 0x0C, "FLauncherFireCacheSlot+0x0C Age");
static_assert(offsetof(FLauncherFireCacheSlot, refreshTimer) == 0x10, "FLauncherFireCacheSlot+0x10 RefreshTimer");
static_assert(offsetof(FLauncherFireCacheSlot, needsRefresh) == 0x14, "FLauncherFireCacheSlot+0x14 NeedsRefresh");
static_assert(offsetof(FLauncherFireCacheSlot, blocked) == 0x15, "FLauncherFireCacheSlot+0x15 bBlocked");

// SystemManager+0x1344 (m_GunGroups+0x1218), 0x20 bytes: switches the ship's countermeasure
// droppers on and off from Personality CMParams. Methods are thiscall on this block.
struct CmDropperWatcher
{
    SystemManager* m_Owner;           // +0x00
    float m_Timer;                    // +0x04
    unsigned char m_Active;          // +0x08 the state last applied to every dropper
    int m_Count;                      // +0x0C
    unsigned short m_IDs[8];          // +0x10 (Bind collects at most 8)

    // FUN_062eb9d0. Rejects
    // a null owner or one whose Watcher holds no object; stores the owner. A player ship
    // answers true there. Otherwise clears the state, collects the ship's countermeasure
    // dropper ids through find_equipment(Ids, 8, EQUIP_TYPE_CM_DROPPER), counts them up to
    // the first zero and switches them on (SetActive(1)).
    bool Bind(SystemManager* newOwner);

    // FUN_062eba70. Not for a
    // player ship: Timer cycles through CMParams.countermeasureUnactiveTime, SetActive(1)
    // below countermeasureActiveTime and, unless the ship is a player, SetActive(0) between
    // the two.
    void Update(float dt);

    // FUN_062ebb10. Unless
    // bActive already equals NewState, every dropper whose active bit differs is switched
    // through IObjAffect slot_4c(Id, NewState, -1); then bActive = NewState.
    void SetActive(unsigned char newState);
};
static_assert(sizeof(CmDropperWatcher) == 0x20, "FCmDropperWatcher sizeof 0x20");
static_assert(offsetof(CmDropperWatcher, m_Timer) == 0x04, "FCmDropperWatcher+0x04 Timer");
static_assert(offsetof(CmDropperWatcher, m_Active) == 0x08, "FCmDropperWatcher+0x08 bActive");
static_assert(offsetof(CmDropperWatcher, m_Count) == 0x0C, "FCmDropperWatcher+0x0C Count");
static_assert(offsetof(CmDropperWatcher, m_IDs) == 0x10, "FCmDropperWatcher+0x10 Ids");

struct SystemManagerGunGroupManager
{
    int m_LastGunFireResult;              // +0x00 RunFireControlTick stores UpdateGunFireState's result
    SystemManager* m_Owner;               // +0x04 SystemManager::Init (FUN_062e6490) writes it
    // +0x08: a BaseWatcher on the current target. Raw bytes because the ctor memsets the whole
    // block; TargetWatcher() is the typed view.
    unsigned char m_TargetWatcherBytes[8];
    unsigned m_TargetType;                // +0x10 the target's OBJ_* type bits as read: LOOT/ASTEROID (0x30000000) change
                                        // fire; never written (ctor 0)
    Vector m_AimOffset;                   // +0x14 the aim point in the target's own frame
    float m_AimRefreshTimer;              // +0x20 aim point recomputed once this is <= 0 (UpdateGunFireState)
    float m_CruiseHeldTime;               // +0x24 how long the target has been cruising (UpdateTimers)
    float m_ScanTimer;                    // +0x28 ScanAutoTurretTargets
    float m_ScanPeriod;                   // +0x2C 1.0f
    GunGroupSlot m_Guns[0x40];           // +0x30
    int m_GunCount;                       // +0x830
    int Field_0x834;                    // +0x834 written -1 by the ctor and SystemManager::Init; never read
    GunGroupSlot m_MineDroppers[0x40];   // +0x838
    int m_MineDropperCount;               // +0x1038

    // +0x103C..+0x1088, refreshed by RefreshFromPersonality (ctor defaults in FUN_062e9330).
    float m_GunFireIntervalTime;              // +0x103C m_GunParams gun_fire_interval_time
    float m_GunFireIntervalVariance;          // +0x1040 gun_fire_interval_variance_percent
    float m_AutoTurretIntervalTime;           // +0x1044 auto_turret_interval_time
    float m_GunFireBurstIntervalTime;         // +0x1048 gun_fire_burst_interval_time
    float m_GunFireBurstIntervalVariance;     // +0x104C gun_fire_burst_interval_variance_percent
    float m_GunFireNoBurstIntervalTime;       // +0x1050 gun_fire_no_burst_interval_time
    float m_AutoTurretBurstIntervalTime;      // +0x1054 auto_turret_burst_interval_time
    float m_AutoTurretNoBurstIntervalTime;    // +0x1058 auto_turret_no_burst_interval_time
    float m_AutoTurretBurstIntervalVariance;  // +0x105C auto_turret_burst_interval_variance_percent
    float m_MissileLaunchIntervalTime;        // +0x1060 m_MissileParams missile_launch_interval_time
    float m_MissileLaunchIntervalVariance;    // +0x1064 missile_launch_interval_variance_percent
    float m_MissileLaunchConeAngle;           // +0x1068 missile_launch_cone_angle
    float m_MissileLaunchRange;               // +0x106C missile_launch_range
    float m_MissileLaunchAllowOutOfRange;     // +0x1070 missile_launch_allow_out_of_range, the bool as a float
    float m_MineLaunchInterval;               // +0x1074 m_MineParams mine_launch_interval
    float m_MineLaunchConeAngle;              // +0x1078 mine_launch_cone_angle
    float Field_0x107C;                     // +0x107C ctor 0.0f; no other access
    float m_GunFireAccuracyConeAngle;         // +0x1080 m_GunParams gun_fire_accuracy_cone_angle
    float m_GunRange;                         // +0x1084 longest plain-gun range * jittered gun_range_threshold
    int m_FireAllGuns;                       // +0x1088 fire_style MULTIPLE -> 1, SINGLE -> 0
    float Field_0x108C;                     // +0x108C ctor pi/32; no other access
    float m_WideConeAngle;                    // +0x1090 ctor pi/32; UpdateMissileFireState's wide aim angle
    unsigned char m_Enabled;                 // +0x1094 ctor 1; FireAutoTurrets / RunFireControlTick need it
    FLauncherFireCacheSlot m_LineOfFireCache[16]; // +0x1098
    CmDropperWatcher m_CmDroppers;           // +0x1218

    // Inlined into ~SystemManager between the +0x1364 record and the timer table.
    ~SystemManagerGunGroupManager() { TargetWatcher().Set(nullptr); }

    BaseWatcher& TargetWatcher() { return *reinterpret_cast<BaseWatcher*>(m_TargetWatcherBytes); }
    BaseWatcher const& TargetWatcher() const { return *reinterpret_cast<BaseWatcher const*>(m_TargetWatcherBytes); }

    // `[[this+4]+8] ? -8 : 0` -- the own ship (Owner->Watcher's object), or null. Retail
    // dereferences it untested at most sites; so do the callers.
    IObjRW* OwnShip() const;
    // `[this+8] ? -8 : 0` -- the current target, or null.
    IObjRW* CurrentTarget() const;

    // FUN_062e9500. Re-rolls Slot's burstTime / noBurstTime / fireInterval from the
    // tunables for its munitionKind (cruise disruptors take m_MissileParams.antiCruiseMissileIntervalTime), then
    // Phase = fireInterval * rand - fireInterval.
    void RandomizeSlotTiming(GunGroupSlot* slot);

    // FUN_062e9770. Copies
    // up to MaxCount ids (stopping at SUBOBJ_ID_NONE) into Slots, then classifies each slot
    // (munitionKind, bAutoTurret, seekerMunition) and switches inactive ones on for a
    // non-player ship. Returns the count.
    int PopulateSlots(unsigned short const* sourceIDs, int maxCount, GunGroupSlot* slots, bool mineDroppers);

    // FUN_062e9990. Fills Guns
    // and m_MineDroppers from the own ship's equipment; false only without an own ship.
    bool ResolveHardpoints();

    // FUN_062e9a60. The
    // own ship's first shield (find_equipment(&Id, 1, EQUIP_TYPE_SHIELD)) is switched on or off
    // (IObjAffect slot_4c(&Id, Mode != 0, -1)). False only without an own ship.
    bool SetShieldActive(int mode);

    // FUN_062e9ae0. Watches
    // NewTarget, tells the own ship (set_target) and, for a non-player ship, points every gun
    // at it (slot_44). False for a null NewTarget.
    bool Retarget(IObjRW* newTarget);

    // FUN_062e9c00: every gun's
    // target cleared (slot_44 with null).
    void ClearGunTargets();

    // FUN_062e9c50. Once per m_ScanPeriod each
    // auto-turret is pointed at the nearest pointable hostile in 1.2 * m_GunRange; then
    // Targeting.SetAttackState(0 if a hostile was seen, else 2) unless the own type is in 0x7f0000.
    void ScanAutoTurretTargets(float dt);

    // FUN_062ea220. Ages the
    // line-of-fire cache, m_CruiseHeldTime and every slot's burst phase.
    void UpdateTimers(float dt);

    // FUN_062ea050. Every auto-turret in
    // its fire tick (or all of them under the fire-guns damage reaction) fires at its own
    // gun's target when CanFireLauncherAtTarget answers 1 and it points there within pi/60.
    bool FireAutoTurrets();

    // FUN_062ea450. A cached
    // (per target id and hardpoint) answer to "is a ship between this launcher and Target";
    // a stale record is recomputed through PhySys::FindRayCollisions.
    bool IsLineOfFireBlocked(IObjRW* target, unsigned short hardpointID);

    // FUN_062ea770. 1 = can fire; 5 = out of RangeThreshold; 7 = line of
    // fire blocked; 2 / 0 / 4 / 3 from the launcher's EquipStatus; 2 without target or ship.
    int CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target, float rangeThreshold);

    // FUN_062ea960. The lead position on Target (UseDirectAim: the own
    // ship's lead-fire position for SubtargetId or for the ship), scattered inside a random
    // cone of SpreadAngle shaped by gun_fire_accuracy_power(_npc). UnusedSubobjSlot is pushed
    // by both callers and never read.
    void ComputeLeadFirePosition(Vector* outPos, IObjRW* target, unsigned short unusedSubobjSlot,
                                 unsigned char useDirectAim, float spreadAngle, unsigned short subtargetID);

    // FUN_062eac70 (its argument is unread). Fires every plain, non-turret gun in its fire tick (or overridden) at the target's
    // refreshed aim point; returns the last CanFireLauncherAtTarget result (8 when
    // Targeting.m_SelectionPriority bit 0 is clear, 0 without ship or target).
    int UpdateGunFireState();

    // FUN_062eb070 (argument unread). Launches seekers, HpType-0xa munitions and cruise disruptors under their gates.
    int UpdateMissileFireState();

    // FUN_062eb390 (argument unread). Drops mines while the ship moves faster than 20 and either the drop-mines damage
    // reaction is on or a hostile follows inside the mine cone and range.
    unsigned UpdateMineDropState();

    // FUN_062eb550. Fires every mine
    // dropper once (IObjAffect slot_34(Id, 1, null, -1)).
    void DropAllMines();

    // FUN_062eb5a0. Average and longest
    // EQUIP_VAL_RANGE over the plain guns; false when there is none.
    bool ComputeGunRangeStats(float* outAverage, float* outMax);

    // FUN_062eb6c0. Copies the
    // tunables from the owner's Personality -- or, for a non-player ship following a formation
    // leader that has a behaviour manager, from the leader's -- and re-rolls every slot.
    bool RefreshFromPersonality();

    // FUN_062eb910. True when some gun is a plain, seeker or HpType-0xa launcher
    // that is neither destroyed nor disabled.
    bool HasReadyWeaponSlot();

    // FUN_062eb670 (two arguments unread). Retarget(Target), then the gun, missile and mine passes.
    bool RunFireControlTick(IObjRW* target);

    // FUN_062e9330: the gun groups' constructor, run by SystemManager's ctor.
    void Construct();
};
static_assert(sizeof(SystemManagerGunGroupManager) == 0x1238,
    "SystemManagerGunGroupManager must match retail's 0x1238-byte sub-object (SystemManager+0x12C)");
static_assert(offsetof(SystemManagerGunGroupManager, m_TargetWatcherBytes) == 0x08, "GunGroups+0x08 TargetWatcher");
static_assert(offsetof(SystemManagerGunGroupManager, m_TargetType) == 0x10, "GunGroups+0x10");
static_assert(offsetof(SystemManagerGunGroupManager, m_AimOffset) == 0x14, "GunGroups+0x14 AimOffset");
static_assert(offsetof(SystemManagerGunGroupManager, m_AimRefreshTimer) == 0x20, "GunGroups+0x20 AimRefreshTimer");
static_assert(offsetof(SystemManagerGunGroupManager, m_CruiseHeldTime) == 0x24, "GunGroups+0x24 CruiseHeldTime");
static_assert(offsetof(SystemManagerGunGroupManager, m_ScanTimer) == 0x28, "GunGroups+0x28 ScanTimer");
static_assert(offsetof(SystemManagerGunGroupManager, m_ScanPeriod) == 0x2C, "GunGroups+0x2C ScanPeriod");
static_assert(offsetof(SystemManagerGunGroupManager, m_Guns) == 0x30, "GunGroups+0x30 Guns");
static_assert(offsetof(SystemManagerGunGroupManager, m_GunCount) == 0x830, "GunGroups+0x830 GunCount");
static_assert(offsetof(SystemManagerGunGroupManager, Field_0x834) == 0x834, "GunGroups+0x834");
static_assert(offsetof(SystemManagerGunGroupManager, m_MineDroppers) == 0x838, "GunGroups+0x838 MineDroppers");
static_assert(offsetof(SystemManagerGunGroupManager, m_MineDropperCount) == 0x1038, "GunGroups+0x1038 MineDropperCount");
static_assert(offsetof(SystemManagerGunGroupManager, m_GunFireIntervalTime) == 0x103C, "GunGroups+0x103C");
static_assert(offsetof(SystemManagerGunGroupManager, m_MissileLaunchRange) == 0x106C, "GunGroups+0x106C");
static_assert(offsetof(SystemManagerGunGroupManager, m_MineLaunchConeAngle) == 0x1078, "GunGroups+0x1078");
static_assert(offsetof(SystemManagerGunGroupManager, m_GunFireAccuracyConeAngle) == 0x1080, "GunGroups+0x1080");
static_assert(offsetof(SystemManagerGunGroupManager, m_GunRange) == 0x1084, "GunGroups+0x1084 GunRange");
static_assert(offsetof(SystemManagerGunGroupManager, m_FireAllGuns) == 0x1088, "GunGroups+0x1088 bFireAllGuns");
static_assert(offsetof(SystemManagerGunGroupManager, m_WideConeAngle) == 0x1090, "GunGroups+0x1090 WideConeAngle");
static_assert(offsetof(SystemManagerGunGroupManager, m_Enabled) == 0x1094, "GunGroups+0x1094 bEnabled");
static_assert(offsetof(SystemManagerGunGroupManager, m_LineOfFireCache) == 0x1098, "GunGroups+0x1098 LineOfFireCache");
static_assert(offsetof(SystemManagerGunGroupManager, m_CmDroppers) == 0x1218, "GunGroups+0x1218 CmDroppers");

#include "RepairManager.h"

// ---------------------------------------------------------------------------
// SystemManager+0x1364, the 0xC8-byte formation / follow-leader record (its ctor is
// FUN_062ebbc0). Every function on it is reached with ECX = Sys + 0x1364; definitions in
// common_sysmgr_formationleader.cpp unless noted.
//
// Its destructor is FUN_062d27d0 (reached from the SystemManager ctor's EH unwind;
// IBehaviorManager's dtor inlines it): the BaseWatcher at +0x14, then the one at +0x0C --
// the members' reverse declaration order.
// ---------------------------------------------------------------------------

// ============================================================================
// The formation-follower envelope, filled by FUN_062ebf50 (RET 4):
//   `bool __thiscall FUN_062ebf50(This, Envelope* Out)`
// Ghidra's unaff_retaddr is the Out argument. Callers .text:062c4839, 062d9d5e, 062fe2eb.
// `This` is the SystemManager+0x1364 block (FormationLeaderState): +0x08 is the owning
// SystemManager, +0x1C..+0x9C its 32-entry IObjRW* follower array, +0x9C/+0xA0 the two angle
// thresholds (0.1f / 0.2f).
//
// The out-struct's fields:
//   +0x00 Speed            -- get_speed(...) directly on the fallback path
//   +0x04 Throttle         -- get_projected_throttle(Speed, Type) (slot 0xD4)
//   +0x08 angularSpeed     -- folded from get_angular_speed_XY (slot 0xF0)
//   +0x0C angularThrottle  -- get_projected_axis_throttle_XY(...) (slot 0xF8)
//   +0x10 cruiseAllowed   -- one byte. Retail sets it to 1 up front, and on the
//                             non-cruise path rewrites it to
//                             `MaxProjection < 20.0f && MinAlignCos > 0.99`; its
//                             only reader, GotoBehavior::Update, drops cruise on 0.
// Callers zero only the first four dwords before the call and let the callee
// write the byte; GotoBehavior::Update reads +0x04/+0x08/+0x10, FUN_062c47f0
// reads +0x00/+0x08, SplineMoveIdea::Update (LAB_062d9d00) reads +0x04 twice.
// ============================================================================
struct FormationFollowerEnvelope
{
    float speed;                 // +0x00
    float throttle;              // +0x04
    float angularSpeed;          // +0x08
    float angularThrottle;       // +0x0c
    unsigned char cruiseAllowed; // +0x10  FUN_062ebf50 writes it, GotoBehavior::Update reads it
};

static_assert(offsetof(FormationFollowerEnvelope, speed) == 0x00, "FormationFollowerEnvelope::Speed offset");
static_assert(offsetof(FormationFollowerEnvelope, throttle) == 0x04, "FormationFollowerEnvelope::Throttle offset");
static_assert(offsetof(FormationFollowerEnvelope, angularSpeed) == 0x08, "FormationFollowerEnvelope::AngularSpeed offset");
static_assert(offsetof(FormationFollowerEnvelope, angularThrottle) == 0x0c, "FormationFollowerEnvelope::AngularThrottle offset");
static_assert(offsetof(FormationFollowerEnvelope, cruiseAllowed) == 0x10, "FormationFollowerEnvelope::bCruiseAllowed offset");
static_assert(sizeof(FormationFollowerEnvelope) == 0x14, "FormationFollowerEnvelope is four floats plus a byte, 4-aligned");

// The 0x10-byte block FUN_062ec610 (GetDirectiveOrder) copies out of the AI-directive record:
// record +0xa8 -> +0x00, +0xac -> +0x04, +0xbd -> +0x08, +0xc2 -> +0x09, +0xb8 -> +0x0c.
struct FollowerDirectiveOrder
{
    unsigned int dockObjectID;      // record +0xa8; dock candidate id, -> DirectiveDockOp::DockObjectId
    unsigned int secondaryObjectID;      // record +0xac; second object id, -> DirectiveDockOp::NextRingId
    unsigned char orderPending;     // record +0xbd
    unsigned char midLane;     // record +0xc2; 1 = commit without the range test; go_tradelane's bool
    float maxRange;             // record +0xb8; go_tradelane's 4th argument (CShip::go_tradelane float)
};
static_assert(offsetof(FollowerDirectiveOrder, secondaryObjectID) == 0x04, "FollowerDirectiveOrder::SecondaryObjectId offset");
static_assert(offsetof(FollowerDirectiveOrder, orderPending) == 0x08, "FollowerDirectiveOrder::bOrderPending offset");
static_assert(offsetof(FollowerDirectiveOrder, midLane) == 0x09, "FollowerDirectiveOrder::bMidLane offset");
static_assert(offsetof(FollowerDirectiveOrder, maxRange) == 0x0c, "FollowerDirectiveOrder::MaxRange offset");
static_assert(sizeof(FollowerDirectiveOrder) == 0x10, "FollowerDirectiveOrder must match FUN_062ec610's 0x10-byte output block");

struct FormationLeaderState
{
    // +0x00: += Dt every Update while bForceAttackFormation; zeroed once the unrounded sum
    // exceeds m_FormationParams.forceAttackFormationActiveTime + ...UnactiveTime. Gate A
    // compares it with the active time.
    float m_ForceAttackCycleTimer;
    // +0x04: += Dt every Update while m_BreakingFormation, else 0. Gates A / B compare it
    // with m_FormationParams.formationExitMaxTime.
    float m_BreakFormationTimer;
    // +0x08: the owning SystemManager (set by SystemManager::Init).
    SystemManager* m_Owner;
    BaseWatcher m_FormationLeaderWatcher;   // +0x0C SetFormationLeader
    BaseWatcher m_FollowLeaderWatcher;      // +0x14 SetFollowLeader
    // +0x1C: get_formation_followers' 32-entry out-array (IsIDAmongOwnerFormationFollowers,
    // ComputeFormationFollowerEnvelope).
    IObjRW* m_FollowerScratch[0x20];
    // +0x9C / +0xA0: the two alignment-angle thresholds (radians) of
    // ComputeFormationFollowerEnvelope; ctor 0.1f / 0.2f.
    float m_FormationNarrowAngle;
    float m_FormationWideAngle;
    float Field_0xA4;                     // +0xA4 ctor 200.0f; no reader in Common.dll
    // +0xA8..+0xB8, +0xBD, +0xC2: the order SetDirectiveOrder stores and GetDirectiveOrder
    // copies out (BaseFollowerBehavior::Slot7's FollowerDirectiveOrder).
    unsigned m_OrderObjectID;               // +0xA8 the dock candidate's id
    unsigned m_OrderSecondObjectID;         // +0xAC a second object's id
    unsigned m_LeaderExitGateID;            // +0xB0 the gate the formation leader left the system by (0 = none);
                                          // m_LeaderExitGateIDValid marks it
    unsigned m_LeaderDockTargetID;          // +0xB4 the formation leader's dock target (dock request to a station /
                                          // docking ring)
    unsigned m_OrderLaneParam;              // +0xB8 float bits, go_tradelane's 4th argument
    unsigned char Field_0xBC;             // +0xBC only ever cleared (with +0xBD..+0xC4)
    unsigned char m_OrderPending;          // +0xBD; Update clears it once the leader leaves the lane
    unsigned char m_LeaderExitGateIDValid;          // +0xBE
    unsigned char m_LeaderDockTargetIDValid;          // +0xBF
    unsigned char m_BreakingFormation;     // +0xC0 drives m_BreakFormationTimer
    unsigned char m_LeaderIdleFormation;   // +0xC1 SyncFormationLeader: the leader's directive is {1, 0}
    unsigned char m_OrderCommitDirectly;   // +0xC2
    unsigned char m_ForceAttackFormation;  // +0xC3 SetFlagC3; m_JobParams.bForceAttackFormation copies
    unsigned char m_BreakApartNotified;    // +0xC4 Update's one-shot leader notification latch
    unsigned char m_LeaderSuppressed;      // +0xC5 SuppressCurrentLeader; hides both leaders
    unsigned char m_ReleaseRequested;      // +0xC6 RequestRelease

    // FUN_062ebbc0.
    FormationLeaderState();
    ~FormationLeaderState();

    // FUN_062ebcb0; called from SystemManager::Update.
    void Update(float dt);

    // FUN_062ec870 / FUN_062ec970 / FUN_062ec6b0.
    void SetFormationLeader(IObjRW* target);
    void SetFollowLeader(IObjRW* target);
    void SyncFormationLeader();

    // FUN_062ecaf0. Null while
    // m_LeaderSuppressed; otherwise the follow leader unless its watcher holds 0 or 8, else
    // the formation leader (Watchable - 8 = the IObjRW; 0 stays null).
    IObjRW* GetCurrentLeader() const;

    // FUN_062ec6a0 (caller IBehaviorManager::Slot00): sets the +0xC5 gate GetCurrentLeader
    // tests; SetFormationLeader / SetFollowLeader clear it again.
    void SuppressCurrentLeader();

    // FUN_062ec520: is WantedId among the owning ship's formation followers
    // (fetched into this block's 32-entry scratch array at +0x1C).
    bool IsIDAmongOwnerFormationFollowers(unsigned wantedID);

    // FUN_062ec590: +0xB4 = Value, +0xBF = Flag (stored as given).
    void SetLeaderDockTargetID(unsigned int value, unsigned char flag);

    // FUN_062ec5b0: when +0xBF is set, *Out = +0xB4; returns +0xBF.
    unsigned char TryGetLeaderDockTargetID(unsigned int* out) const;

    // FUN_062ec5d0: +0xBD = P1, +0xA8 = P2, +0xAC = P3,
    // +0xC2 = P4, +0xB8 = P5 -- the order block GetDirectiveOrder copies out.
    void SetDirectiveOrder(unsigned char p1, unsigned int p2, unsigned int p3, unsigned char p4,
                           unsigned int p5);

    // FUN_062ec610: copies +0xA8 / +0xAC / +0xBD / +0xC2 / +0xB8 to
    // Out +0x00 / +0x04 / +0x08 / +0x09 / +0x0C (a 0x10-byte block).
    void GetDirectiveOrder(FollowerDirectiveOrder* out) const;

    // FUN_062ec650: +0xB0 = Value, +0xBE = (Value != 0).
    void SetLeaderExitGateID(unsigned int value);

    // FUN_062ec680: when +0xBE is set, *Out = +0xB0; returns +0xBE.
    bool TryGetLeaderExitGateID(unsigned int* out) const;

    // FUN_062ecab0: null while +0xC5 is set, else the formation leader.
    IObjRW* GetFormationLeader() const;

    // FUN_062ecad0: null while +0xC5 is set, else the follow leader.
    IObjRW* GetFollowLeader() const;

    // FUN_062ecb20 / FUN_062ecc00. Retail meaning unknown; the predicates are written out at
    // the definitions.
    bool FollowerDirectiveGateA() const;
    bool FollowerDirectiveGateB() const;

    // FUN_062ecc50: +0xC3 = Value.
    void SetFlagC3(unsigned char value);

    // FUN_062ecc60 / FUN_062ecce0: the owning ship's
    // formation leader, when there is one, gets QueueNotification(Leader, 1, 0) and then
    // (Leader, 2, Delay) when Delay > 0 / only (Leader, 2, 0) from the owning IBehaviorManager.
    void NotifyFormationLeader1(float delay);
    void NotifyFormationLeader2();

    // FUN_062ecd30: +0xC6 = 1, then the owning ship's IObjAffect slot 0x60
    // (1, &ExternalIface id, -1).
    int RequestRelease();

    // FUN_062ebf50. Folds every formation follower of the owning ship into
    // one speed / throttle / angular envelope; false (leaving *Out as written so far) when the
    // owner has no watched object or no followers.
    bool ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out);
};
static_assert(sizeof(FormationLeaderState) == 0xC8, "FFormationLeaderState sizeof 0xC8");
static_assert(offsetof(FormationLeaderState, m_Owner) == 0x08, "FFormationLeaderState+0x08 Owner");
static_assert(offsetof(FormationLeaderState, m_FormationLeaderWatcher) == 0x0C, "FFormationLeaderState+0x0C");
static_assert(offsetof(FormationLeaderState, m_FollowLeaderWatcher) == 0x14, "FFormationLeaderState+0x14");
static_assert(offsetof(FormationLeaderState, m_FollowerScratch) == 0x1C, "FFormationLeaderState+0x1C");
static_assert(offsetof(FormationLeaderState, m_FormationNarrowAngle) == 0x9C, "FFormationLeaderState+0x9C");
static_assert(offsetof(FormationLeaderState, m_OrderObjectID) == 0xA8, "FFormationLeaderState+0xA8");
static_assert(offsetof(FormationLeaderState, m_OrderLaneParam) == 0xB8, "FFormationLeaderState+0xB8");
static_assert(offsetof(FormationLeaderState, m_OrderPending) == 0xBD, "FFormationLeaderState+0xBD");
static_assert(offsetof(FormationLeaderState, m_ForceAttackFormation) == 0xC3, "FFormationLeaderState+0xC3");
static_assert(offsetof(FormationLeaderState, m_ReleaseRequested) == 0xC6, "FFormationLeaderState+0xC6");

// ---------------------------------------------------------------------------
// SystemManager itself.
// ---------------------------------------------------------------------------
class SystemManager
{
public:
    SystemManager();
    ~SystemManager();

    int m_OwnerObjectID;                                 // +0x00 the owner's get_id, cached by SystemManager::Init
    // +0x04: back-pointer to the owning IBehaviorManager; zeroed by the ctor, set by
    // SystemManager::Init (FUN_062e6490).
    IBehaviorManager* m_Owner;                           // +0x04
    BaseWatcher m_Watcher;                               // +0x08
    // +0x10: the object database the owner is connected to, written only by
    // SystemManager::SetSharedListHead (FUN_062e68e0). TargetManager::GetScanResponse calls its
    // FindByID.
    IObjDB* m_ObjectDB;                                  // +0x10
    // +0x14: set when RepairManager::RefreshFromPersonality / RefreshWeaponFireControlConfig took
    // the formation leader's parameters; SystemManager::Update clears it (and re-reads the own
    // personality) once no live leader is left.
    unsigned char m_LeaderParamsBorrowed;               // +0x14
    // +0x18: the embedded ThrustManager. `Thrust.Owner != nullptr` is retail's "has this
    // ThrustManager been initialised yet" test.
    ThrustManager m_Thrust;                              // +0x18

    SystemManagerTimerTable m_Timers;                    // +0x34
    SystemManagerGunGroupManager m_GunGroups;            // +0x12C
    FormationLeaderState m_FormationLeaders;            // +0x1364 (ctor FUN_062ebbc0)
    CTargetManager m_Targeting;                           // +0x142C (FUN_062ed570, common_iface.h)
    // +0x1498..+0x14A7: the loot tractor record LootBehavior hands to FUN_062ecd90 /
    // FUN_062ece40 as Sys+0x1498. m_TractorOwner is a SystemManager back-pointer written only by
    // SystemManager::Init; m_TractorTargetWatcher (zeroed by the ctor, cleared first by the owning
    // IBehaviorManager's dtor) watches the object being tractored; TractorEquipId is
    // SUBOBJ_ID_NONE from the ctor and filled by SystemManager::Init through
    // find_equipment(&Id, 1, 0x100000).
    SystemManager* m_TractorOwner;                       // +0x1498 not written by the ctor
    BaseWatcher m_TractorTargetWatcher;                  // +0x149C
    unsigned short m_TractorEquipID;                     // +0x14A4

    // +0x14A8..+0x14FB: RepairManager (see above); its m_CheckTimer is SystemManager+0x14F8.
    CRepairManager m_Repair;                              // +0x14A8

    // +0x14FC..+0x1583: the own ship's AITarget record, every intercept-clearance helper's
    // Elem. SystemManager::Init and the tick store the owner's object into m_AttitudeRefIface
    // and Iface and clear the guards; the ctor zeroes only the guards and the two pointers.
    AITarget m_SelfTarget;                              // +0x14FC

    pub::AI::Personality m_PersonalityData;               // +0x1584

    // FUN_062e68e0. Stores NewHead into Self->m_ObjectDB and Timers::m_ObjectDB; its tail jump into
    // a TargetManager member lands on an ICF-folded `RET 4` and writes nothing. If
    // Timers::Owner names a live SystemManager whose Watcher has a target and NewHead is
    // non-null, also empties the cached AI target list (m_Built = 0, End = Begin).
    void SetSharedListHead(IObjDB* newHead);

    // FUN_062e6990. Clears either of m_FormationLeaders' two BaseWatchers
    // (SystemManager+0x1370 / +0x1378) if its watched target's id matches TargetId.
    void ClearFormationLeaderWatcherIfTarget(int targetID);

    // FUN_062e6950. The "personality changed" notification
    // IBehaviorManager::set_personality fires: refresh the weapon fire-control
    // config, rebuild the timer thresholds above, refresh the RepairManager's
    // thresholds (RepairManager::RefreshFromPersonality), then mirror one status byte off the formation-leader
    // state's watched object.
    void NotifyPersonalityChanged();

    // FUN_062e6490, thiscall on the SystemManager, called once from IBehaviorManager's ctor
    // right after SystemManager::SystemManager. Binds Watcher to Object, stores Manager in
    // Owner, caches the object's id in m_OwnerObjectID, arms the timer table and -- only when Watcher
    // then holds a live object -- initialises the ThrustManager, the gun groups, the
    // formation-leader state, the +0x1498 tractor record (owner + the first equipment id of type mask
    // 0x100000) and the RepairManager, and binds the
    // hardpoint-id watcher at +0x1344. TargetManager::Attach runs unconditionally. Returns
    // true (the caller ignores it).
    bool Init(IObjRW* object, IBehaviorManager* manager);

    // FUN_062e66c0, thiscall on the SystemManager: its per-tick update, called from
    // IBehaviorManager::UpdateBehaviorTick.
    void Update(float dt);
};

static_assert(sizeof(SystemManager) == 0x195C,
    "SystemManager must match retail's 0x195C-byte size (operator_new(0x195c) at the sole call site, FUN_062d2220)");
static_assert(offsetof(SystemManager, m_Owner) == 0x04, "SystemManager+0x04 Owner");
static_assert(offsetof(SystemManager, m_Watcher) == 0x08, "SystemManager+0x08 Watcher");
static_assert(offsetof(SystemManager, m_ObjectDB) == 0x10, "SystemManager+0x10 ObjectDb");
static_assert(offsetof(SystemManager, m_Thrust) == 0x18, "SystemManager+0x18 ThrustManager");
static_assert(offsetof(SystemManager, m_Timers) == 0x34, "SystemManager+0x34 Timers");
static_assert(offsetof(SystemManager, m_GunGroups) == 0x12C, "SystemManager+0x12C GunGroups");
static_assert(offsetof(SystemManager, m_FormationLeaders) == 0x1364, "SystemManager+0x1364 FormationLeaders");
static_assert(offsetof(SystemManager, m_Targeting) == 0x142C, "SystemManager+0x142C Targeting");
static_assert(offsetof(SystemManager, m_TractorOwner) == 0x1498, "SystemManager+0x1498 TractorOwner");
static_assert(offsetof(SystemManager, m_TractorTargetWatcher) == 0x149C, "SystemManager+0x149C TractorTargetWatcher");
static_assert(offsetof(SystemManager, m_TractorEquipID) == 0x14A4, "SystemManager+0x14A4 TractorEquipId");
static_assert(offsetof(SystemManager, m_Repair) == 0x14A8, "SystemManager+0x14A8 CRepairManager");
static_assert(offsetof(SystemManager, m_SelfTarget) == 0x14FC, "SystemManager+0x14FC SelfTarget");
static_assert(offsetof(SystemManager, m_PersonalityData) == 0x1584, "SystemManager+0x1584 PersonalityData");

// SystemManager-scoped free functions (common_systemmanager.cpp).

// FUN_062e92d0 / FUN_062e92e0 are ThrustManager::SetSteeringFallbackFlag /
// CheckSteeringGate (declared on the struct above).

