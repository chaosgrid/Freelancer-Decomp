// TargetManager, the AI target arbiter embedded in SystemManager at +0x142C.
//
// Implemented in AI/common_targetmanager.cpp. It derives from IObjInspect::SubtargetEnumerator,
// so common_systemmanager.h can only be read after this header.
//
// Retail: Common.dll, class TargetManager.

#pragma once

#include "common_exports.h"
#include "common_objinspect.h"

#include <cstddef>

class SystemManager;

// TargetManager -- the AI target arbiter embedded in SystemManager at +0x142C (retail ctor
// FUN_062ed570, called at .text:062e62ca with ECX = SystemManager+0x142c; the next member
// starts at +0x1498, so sizeof is 0x6C). RTTI .?AVTargetManager@@ with one base,
// IObjInspect::SubtargetEnumerator (CHD .rdata:063a9e44); vftable .rdata:063a0888 =
// { LAB_062ee9d0 enumerate_equip, 0x0632c0c0 enumerate_subpart (`XOR AL,AL; RET 8`) }.
// Retail Common.dll exports only the three members below (function-level export, no
// class-level: no ctor / operator= exports). Server.dll's pub::AI::submit_forced_target /
// remove_forced_target / set_player_enemy_clamp call them on
// IBehaviorManager[+8] + 0x142c.
// Members are defined in common_targetmanager.cpp; QueryZonePropertyLevels /
// SelectAttackCandidate / UpdateAttackTargetOverride still read `this` as raw bytes at the
// offsets this layout names. Field names come from those readers.
struct FAiTarget; // common_aisteer.h -- TargetManager::MatchesAttackOrder's argument

class TargetManager : public IObjInspect::SubtargetEnumerator
{
public:
    // FUN_062ed570, sole caller SystemManager's ctor (.text:062e62ca). Stores
    // +0x54/+0x58/+0x5C = 0, byte +0x60 = 0, +0x64 = 0, bytes +0x68/+0x69 = 0, the vftable
    // (.rdata:063a0888), and SubtargetId = SUBOBJ_ID_NONE -- nothing else. Owner and the
    // forced-target count stay unset until Attach.
    TargetManager();

    // vftable slot 0 (+0x00), LAB_062ee9d0. Keeps the closest-facing subtarget:
    // see the definition for the full trace. Always returns false.
    bool enumerate_equip(unsigned short Id, unsigned Type) override;
    // vftable slot 1 (+0x04), 0x0632c0c0 (ICF-folded `XOR AL,AL; RET 8`): returns false.
    bool enumerate_subpart(unsigned short Id, unsigned CollisionGroup) override;

    // FUN_062ed620, called from FUN_062e6490 (.text:062e662e) with the
    // SystemManager. Refuses (returns false, writes nothing) unless NewOwner is non-null and
    // its Watcher targets something; otherwise Owner = NewOwner, AttackState = 2,
    // NumForcedTargets = 0, AggressionRatio = 0.5f, AnchorPosition = 0, CommitTimer = 0,
    // bCommitted = 0, and returns true.
    bool Attach(SystemManager* NewOwner);

    // FUN_062ed740, called from SystemManager's tick (.text:062e6751) with the
    // frame time. While bCommitted: CommitTimer += Dt, and once it exceeds 10.0f
    // (DAT_063a0814) the commitment lapses (timer, anchor and flag cleared).
    void UpdateCommitTimer(float Dt);

    // FUN_062ed5a0, no stack arguments. The owner's current
    // target: Owner->Watcher's object (Watchable - 8, or a null receiver when nothing is
    // watched -- retail then faults on the vtable read, it has no guard), then
    // IObjInspect::get_target(IObjRW*&) (+0x74) into a zeroed local, which is returned.
    // Fifteen call sites; IBehaviorManager::get_debugger_target tail-jumps here.
    IObjRW* GetTarget() const;

    // FUN_062ee940 (.text:062ee940-062ee9c2, RET 8). Retail name unknown. Asks the owner ship
    // (Owner->Watcher's object, `-8` with a null arm) for its current target (IObjInspect
    // +0x74 into a zeroed local). Same pointer as Target -> false. Both non-null with equal
    // get_id() -> true, no change. Otherwise the ship's IObjAffect::set_target(Target,
    // SubTarget, -1) (+0x48 on the IObjAffect sub-object at +4) and true. Callers
    // FaceBehavior::evaluate (.text:062c8db9) and TrailBehavior.
    bool RetargetOwner(IObjRW* Target, unsigned short SubTarget);

    // FUN_062ed5e0, no stack arguments. Same receiver as
    // GetTarget, then IObjInspect::get_subtarget(unsigned short&) (+0x78) into a local seeded
    // with SUBOBJ_ID_NONE; returns it in AX. Sole caller UpdateBehaviorTick (.text:062d2c2e).
    unsigned short GetSubTarget() const;

    // 062ee280, `RET 4`; retail name not exported. Stores
    // NewState in AttackState unless it is already there, and reports the change through the
    // owning IBehaviorManager's ContentCallback (+0x110), when set, as
    // combat_state_notification: 0 -> (0, owner id, owner's target id or 0), 1 -> (2, owner
    // id, 0), 2 -> (4, owner id, 0); other values only store. State 0 also copies
    // ExternalIface's transform translation into AnchorPosition. Callers ScanGunGroupTargets
    // (.text:062ea038) and UpdateAttackTargetOverride (062ed979 / 062edbcd / 062ee03f /
    // 062ee206).
    void SetAttackState(int NewState);

    // FUN_062ed780, RET 0. The per-tick attack-target arbitration, called from
    // IBehaviorManager::UpdateBehaviorTick (.text:062d2c08) on Sys->Targeting: the
    // directive-override target, the close-range commit, the zone / aggression gates, the two
    // AI-target-list scans and the arbitration through SelectAttackCandidate.
    void UpdateAttackTargetOverride();

    // FUN_062ed670, RET 8. Zone property flags of a 20-unit sphere at
    // ProbeSrc's position (Universe::ISystem slot 8 through Owner->ObjectDb->GetZoneDb()):
    // returns 0 when bit 0x40000 is set; otherwise decodes bits 1/2/4, 8/0x10/0x20 and 0x8000
    // into Out3[0..2] (levels 1..3, 1..3, 1) and returns 1.
    int QueryZonePropertyLevels(IObjInspect const* ProbeSrc, int* Out3);

    // FUN_062ee600, RET 0x10. Picks one of CandidateCount FAiTarget
    // pointers against the Personality's job attack order (SystemManager+0x1834) and the
    // enemy-count clamp, preferring StickyTarget's record on a random pick; writes the
    // matching attack-order record's +8 dword to *OutPriority (0xF when none). Null when
    // nothing matches.
    FAiTarget* SelectAttackCandidate(FAiTarget** Candidates, int CandidateCount,
                                     IObjRW const* StickyTarget, int* OutPriority);

    // FUN_062ee390, no stack arguments, result in ST0. The share
    // of nearby combat power that is hostile: own toughness (+0x144 on the owner) plus every
    // friendly-enough scanned object's, against every hostile-enough one's; returns
    // Hostile / (Own + Hostile) when that sum exceeds 0.01, else 0.0f. The quotient is the
    // unrounded FDIV result (double), and both callers compare it unrounded.
    // Callers UpdateAttackTargetOverride (.text:062edba9) and GetScanResponse (.text:062eeb90).
    double GetHostilePowerRatio();

    // FUN_062eeb70, `RET 4`. The body of the exported
    // IBehaviorManager::get_scan_response, which is `MOV ECX,[ECX+8]; ADD ECX,0x142c; JMP`.
    // Asks the object database for Type (IObjDB +0x04), drops the AI target list, then answers
    // 1 when GetHostilePowerRatio() is below the Personality's job toughness threshold and 0
    // otherwise.
    pub::AI::ScanResponse GetScanResponse(uint Type);

    // FUN_062ee530, `RET 4`. Sole caller: ScanGunGroupTargets
    // (FUN_062e9c50). Walks the Personality's job attack order -- 12-byte {class, range,
    // weapon flags} records of JobParams.AttackPreferences (SystemManager+0x1834), ended by class
    // 12 -- and returns true on the first record whose class mask (DAT_063a0848) meets
    // Candidate's lazily cached get_type flags.
    bool MatchesAttackOrder(FAiTarget* Candidate);

    // 0x062eec10 ?submit_forced_target@TargetManager@@QAEHI@Z
    COMMON_API int submit_forced_target(unsigned int TargetId);
    // 0x062eec50 ?remove_forced_target@TargetManager@@QAEHI@Z
    COMMON_API int remove_forced_target(unsigned int TargetId);
    // 0x062ee5e0 ?set_player_enemy_clamp@TargetManager@@QAEXHH@Z -- stores into two
    // module globals (DAT_063ec754 / DAT_063ec758, .data init 2), not into `this`.
    COMMON_API void set_player_enemy_clamp(int MinClamp, int MaxClamp);

    enum { MaxForcedTargets = 8 };

    // The values of AttackState; SetAttackState reports them to the content callback as
    // combat_state_notification CSNEngage / CSNNoEngage / CSNCombatOver.
    enum EAttackState
    {
        kAttackStateEngaged = 0,     // a hostile target was acquired
        kAttackStateNoEngage = 1,    // hostiles around (aggression ratio above the threshold), none engaged
        kAttackStateCombatOver = 2,  // not in combat (Attach starts here, a combat drift ends there)
    };

    // +0x00: vfptr (IObjInspect::SubtargetEnumerator).
    SystemManager* Owner;                  // +0x04 Attach; FUN_062ee600 / enumerate_equip read SystemManager through it
    int AttackState;                       // +0x08 SetAttackState (062ee280) compares and stores it; Attach sets 2.
                                           //       SystemManager+0x1434 readers (UpdateBehaviorTick) test it.
    float AggressionRatio;                 // +0x0C FUN_062ed780 stores FUN_062ee390's ratio (.text:062edbb4); Attach 0.5f
    float SubtargetDistanceSq;             // +0x10 enumerate_equip keeps the smallest value it has seen
    unsigned short SubtargetId;            // +0x14 enumerate_equip stores the matching Id; ctor SUBOBJ_ID_NONE
    unsigned char Pad16[2];
    int NumForcedTargets;                  // +0x18
    unsigned int ForcedTargets[MaxForcedTargets]; // +0x1C
    Vector AnchorPosition;                 // +0x3C SetAttackState (062ee280) state 0 caches ExternalIface's position here
    bool bCommitted;                       // +0x48 FUN_062ed780 sets it on the close-range commit (.text:062ed975)
    unsigned char Pad49[3];
    float CommitTimer;                     // +0x4C UpdateCommitTimer accumulates it
    int SelectionPriority;                 // +0x50 FUN_062ed780 stores the chosen tier's priority (.text:062edfaa)
    int NumCandidatesA;                    // +0x54 FUN_062ed780 per-tick candidate counters (ctor 0)
    int NumCandidatesB;                    // +0x58
    int NumSelected;                       // +0x5C
    bool bSelectedIsPlayer;                // +0x60 FUN_062ed780 sets it when the pick is_player() (.text:062edf94)
    unsigned char Pad61[3];
    int TargetedEnemyCount;                // +0x64 ctor 0
    // +0x68 / +0x69: per-tick flags of the player enemy clamp in SelectAttackCandidate. A player
    // candidate already targeted by more enemies than the clamp max (DAT_063ec758) is dropped
    // from the list (+0x69 = 1, .text:062ee88f) unless it is the only candidate left, in which
    // case it is kept (+0x68 = 1, .text:062ee899). Zeroed by the ctor and at the start of every
    // UpdateAttackTargetOverride (.text:062ed7a6 / 062ed7aa); no reader in Common.
    bool bPlayerOverClampKept;             // +0x68
    bool bPlayerOverClampDropped;          // +0x69
    unsigned char Pad6A[2];
};

static_assert(offsetof(TargetManager, Owner) == 0x04, "TargetManager+0x04 Owner");
static_assert(offsetof(TargetManager, AttackState) == 0x08, "TargetManager+0x08 AttackState");
static_assert(offsetof(TargetManager, AggressionRatio) == 0x0C, "TargetManager+0x0C AggressionRatio");
static_assert(offsetof(TargetManager, SubtargetDistanceSq) == 0x10, "TargetManager+0x10 SubtargetDistanceSq");
static_assert(offsetof(TargetManager, SubtargetId) == 0x14, "TargetManager+0x14 SubtargetId");
static_assert(offsetof(TargetManager, NumForcedTargets) == 0x18, "TargetManager+0x18 NumForcedTargets");
static_assert(offsetof(TargetManager, ForcedTargets) == 0x1C, "TargetManager+0x1C ForcedTargets");
static_assert(offsetof(TargetManager, AnchorPosition) == 0x3C, "TargetManager+0x3C AnchorPosition");
static_assert(offsetof(TargetManager, bCommitted) == 0x48, "TargetManager+0x48 bCommitted");
static_assert(offsetof(TargetManager, CommitTimer) == 0x4C, "TargetManager+0x4C CommitTimer");
static_assert(offsetof(TargetManager, SelectionPriority) == 0x50, "TargetManager+0x50 SelectionPriority");
static_assert(offsetof(TargetManager, NumCandidatesA) == 0x54, "TargetManager+0x54");
static_assert(offsetof(TargetManager, bSelectedIsPlayer) == 0x60, "TargetManager+0x60");
static_assert(offsetof(TargetManager, TargetedEnemyCount) == 0x64, "TargetManager+0x64");
static_assert(offsetof(TargetManager, bPlayerOverClampKept) == 0x68, "TargetManager+0x68");
static_assert(offsetof(TargetManager, bPlayerOverClampDropped) == 0x69, "TargetManager+0x69");
static_assert(sizeof(TargetManager) == 0x6C, "TargetManager sizeof 0x6C");
