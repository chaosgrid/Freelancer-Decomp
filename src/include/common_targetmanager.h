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
// { LAB_062ee9d0 EnumerateEquip, 0x0632c0c0 EnumerateSubpart (`XOR AL,AL; RET 8`) }.
// Retail Common.dll exports only the three members below (function-level export, no
// class-level: no ctor / operator= exports). Server.dll's pub::AI::submit_forced_target /
// remove_forced_target / set_player_enemy_clamp call them on
// IBehaviorManager[+8] + 0x142c.
// Members are defined in common_targetmanager.cpp; QueryZonePropertyLevels /
// SelectAttackCandidate / UpdateAttackTargetOverride still read `this` as raw bytes at the
// offsets this layout names. Field names come from those readers.
struct AITarget; // common_aisteer.h -- TargetManager::MatchesAttackOrder's argument

class CTargetManager : public IObjInspect::CSubtargetEnumerator  // retail: TargetManager
{
public:
    // FUN_062ed570, sole caller SystemManager's ctor (.text:062e62ca). Stores
    // +0x54/+0x58/+0x5C = 0, byte +0x60 = 0, +0x64 = 0, bytes +0x68/+0x69 = 0, the vftable
    // (.rdata:063a0888), and m_SubtargetID = SUBOBJ_ID_NONE -- nothing else. Owner and the
    // forced-target count stay unset until Attach.
    CTargetManager();

    // vftable slot 0 (+0x00), LAB_062ee9d0. Keeps the closest-facing subtarget:
    // see the definition for the full trace. Always returns false.
    bool EnumerateEquip(unsigned short id, unsigned type) override;
    // vftable slot 1 (+0x04), 0x0632c0c0 (ICF-folded `XOR AL,AL; RET 8`): returns false.
    bool EnumerateSubpart(unsigned short id, unsigned collisionGroup) override;

    // FUN_062ed620, called from FUN_062e6490 (.text:062e662e) with the
    // SystemManager. Refuses (returns false, writes nothing) unless NewOwner is non-null and
    // its Watcher targets something; otherwise Owner = NewOwner, m_AttackState = 2,
    // m_NumForcedTargets = 0, m_AggressionRatio = 0.5f, m_AnchorPosition = 0, m_CommitTimer = 0,
    // m_Committed = 0, and returns true.
    bool Attach(SystemManager* newOwner);

    // FUN_062ed740, called from SystemManager's tick (.text:062e6751) with the
    // frame time. While m_Committed: m_CommitTimer += Dt, and once it exceeds 10.0f
    // (DAT_063a0814) the commitment lapses (timer, anchor and flag cleared).
    void UpdateCommitTimer(float dt);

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
    bool RetargetOwner(IObjRW* target, unsigned short subTarget);

    // FUN_062ed5e0, no stack arguments. Same receiver as
    // GetTarget, then IObjInspect::get_subtarget(unsigned short&) (+0x78) into a local seeded
    // with SUBOBJ_ID_NONE; returns it in AX. Sole caller UpdateBehaviorTick (.text:062d2c2e).
    unsigned short GetSubTarget() const;

    // 062ee280, `RET 4`; retail name not exported. Stores
    // NewState in m_AttackState unless it is already there, and reports the change through the
    // owning IBehaviorManager's ContentCallback (+0x110), when set, as
    // combat_state_notification: 0 -> (0, owner id, owner's target id or 0), 1 -> (2, owner
    // id, 0), 2 -> (4, owner id, 0); other values only store. State 0 also copies
    // ExternalIface's transform translation into m_AnchorPosition. Callers ScanGunGroupTargets
    // (.text:062ea038) and UpdateAttackTargetOverride (062ed979 / 062edbcd / 062ee03f /
    // 062ee206).
    void SetAttackState(int newState);

    // FUN_062ed780, RET 0. The per-tick attack-target arbitration, called from
    // IBehaviorManager::UpdateBehaviorTick (.text:062d2c08) on Sys->Targeting: the
    // directive-override target, the close-range commit, the zone / aggression gates, the two
    // AI-target-list scans and the arbitration through SelectAttackCandidate.
    void UpdateAttackTargetOverride();

    // FUN_062ed670, RET 8. Zone property flags of a 20-unit sphere at
    // ProbeSrc's position (Universe::ISystem slot 8 through Owner->m_ObjectDB->GetZoneDB()):
    // returns 0 when bit 0x40000 is set; otherwise decodes bits 1/2/4, 8/0x10/0x20 and 0x8000
    // into Out3[0..2] (levels 1..3, 1..3, 1) and returns 1.
    int QueryZonePropertyLevels(IObjInspect const* probeSrc, int* out3);

    // FUN_062ee600, RET 0x10. Picks one of CandidateCount AITarget
    // pointers against the Personality's job attack order (SystemManager+0x1834) and the
    // enemy-count clamp, preferring StickyTarget's record on a random pick; writes the
    // matching attack-order record's +8 dword to *OutPriority (0xF when none). Null when
    // nothing matches.
    AITarget* SelectAttackCandidate(AITarget** candidates, int candidateCount,
                                     IObjRW const* stickyTarget, int* outPriority);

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
    pub::AI::ScanResponse GetScanResponse(Uint type);

    // FUN_062ee530, `RET 4`. Sole caller: ScanGunGroupTargets
    // (FUN_062e9c50). Walks the Personality's job attack order -- 12-byte {class, range,
    // weapon flags} records of m_JobParams.attackPreferences (SystemManager+0x1834), ended by class
    // 12 -- and returns true on the first record whose class mask (DAT_063a0848) meets
    // Candidate's lazily cached get_type flags.
    bool MatchesAttackOrder(AITarget* candidate);

    // 0x062eec10 ?submit_forced_target@TargetManager@@QAEHI@Z
    COMMON_API int SubmitForcedTarget(unsigned int targetID);  // retail: submit_forced_target
    // 0x062eec50 ?remove_forced_target@TargetManager@@QAEHI@Z
    COMMON_API int RemoveForcedTarget(unsigned int targetID);  // retail: remove_forced_target
    // 0x062ee5e0 ?set_player_enemy_clamp@TargetManager@@QAEXHH@Z -- stores into two
    // module globals (DAT_063ec754 / DAT_063ec758, .data init 2), not into `this`.
    // retail: set_player_enemy_clamp
    COMMON_API void SetPlayerEnemyClamp(int minClamp, int maxClamp);

    enum { MAX_FORCED_TARGETS = 8 };

    // The values of m_AttackState; SetAttackState reports them to the content callback as
    // combat_state_notification CSNEngage / CSN_NO_ENGAGE / CSN_COMBAT_OVER.
    enum AttackState
    {
        ATTACK_STATE_ENGAGED = 0,     // a hostile target was acquired
        ATTACK_STATE_NO_ENGAGE = 1,    // hostiles around (aggression ratio above the threshold), none engaged
        ATTACK_STATE_COMBAT_OVER = 2,  // not in combat (Attach starts here, a combat drift ends there)
    };

    // +0x00: vfptr (IObjInspect::SubtargetEnumerator).
    SystemManager* m_Owner;                  // +0x04 Attach; FUN_062ee600 / EnumerateEquip read SystemManager through it
    int m_AttackState;                       // +0x08 SetAttackState (062ee280) compares and stores it; Attach sets 2.
                                           //       SystemManager+0x1434 readers (UpdateBehaviorTick) test it.
    float m_AggressionRatio;                 // +0x0C FUN_062ed780 stores FUN_062ee390's ratio (.text:062edbb4); Attach 0.5f
    float m_SubtargetDistanceSq;             // +0x10 EnumerateEquip keeps the smallest value it has seen
    unsigned short m_SubtargetID;            // +0x14 EnumerateEquip stores the matching Id; ctor SUBOBJ_ID_NONE
    unsigned char Pad16[2];
    int m_NumForcedTargets;                  // +0x18
    unsigned int m_ForcedTargets[MAX_FORCED_TARGETS]; // +0x1C
    Vector m_AnchorPosition;                 // +0x3C SetAttackState (062ee280) state 0 caches ExternalIface's position here
    bool m_Committed;                       // +0x48 FUN_062ed780 sets it on the close-range commit (.text:062ed975)
    unsigned char Pad49[3];
    float m_CommitTimer;                     // +0x4C UpdateCommitTimer accumulates it
    int m_SelectionPriority;                 // +0x50 FUN_062ed780 stores the chosen tier's priority (.text:062edfaa)
    int m_NumCandidatesA;                    // +0x54 FUN_062ed780 per-tick candidate counters (ctor 0)
    int m_NumCandidatesB;                    // +0x58
    int m_NumSelected;                       // +0x5C
    bool m_SelectedIsPlayer;                // +0x60 FUN_062ed780 sets it when the pick is_player() (.text:062edf94)
    unsigned char Pad61[3];
    int m_TargetedEnemyCount;                // +0x64 ctor 0
    // +0x68 / +0x69: per-tick flags of the player enemy clamp in SelectAttackCandidate. A player
    // candidate already targeted by more enemies than the clamp max (DAT_063ec758) is dropped
    // from the list (+0x69 = 1, .text:062ee88f) unless it is the only candidate left, in which
    // case it is kept (+0x68 = 1, .text:062ee899). Zeroed by the ctor and at the start of every
    // UpdateAttackTargetOverride (.text:062ed7a6 / 062ed7aa); no reader in Common.
    bool m_PlayerOverClampKept;             // +0x68
    bool m_PlayerOverClampDropped;          // +0x69
    unsigned char Pad6A[2];
};

static_assert(offsetof(CTargetManager, m_Owner) == 0x04, "CTargetManager+0x04 Owner");
static_assert(offsetof(CTargetManager, m_AttackState) == 0x08, "CTargetManager+0x08 AttackState");
static_assert(offsetof(CTargetManager, m_AggressionRatio) == 0x0C, "CTargetManager+0x0C AggressionRatio");
static_assert(offsetof(CTargetManager, m_SubtargetDistanceSq) == 0x10, "CTargetManager+0x10 SubtargetDistanceSq");
static_assert(offsetof(CTargetManager, m_SubtargetID) == 0x14, "CTargetManager+0x14 SubtargetId");
static_assert(offsetof(CTargetManager, m_NumForcedTargets) == 0x18, "CTargetManager+0x18 NumForcedTargets");
static_assert(offsetof(CTargetManager, m_ForcedTargets) == 0x1C, "CTargetManager+0x1C ForcedTargets");
static_assert(offsetof(CTargetManager, m_AnchorPosition) == 0x3C, "CTargetManager+0x3C AnchorPosition");
static_assert(offsetof(CTargetManager, m_Committed) == 0x48, "CTargetManager+0x48 bCommitted");
static_assert(offsetof(CTargetManager, m_CommitTimer) == 0x4C, "CTargetManager+0x4C CommitTimer");
static_assert(offsetof(CTargetManager, m_SelectionPriority) == 0x50, "CTargetManager+0x50 SelectionPriority");
static_assert(offsetof(CTargetManager, m_NumCandidatesA) == 0x54, "CTargetManager+0x54");
static_assert(offsetof(CTargetManager, m_SelectedIsPlayer) == 0x60, "CTargetManager+0x60");
static_assert(offsetof(CTargetManager, m_TargetedEnemyCount) == 0x64, "CTargetManager+0x64");
static_assert(offsetof(CTargetManager, m_PlayerOverClampKept) == 0x68, "CTargetManager+0x68");
static_assert(offsetof(CTargetManager, m_PlayerOverClampDropped) == 0x69, "CTargetManager+0x69");
static_assert(sizeof(CTargetManager) == 0x6C, "CTargetManager sizeof 0x6C");
