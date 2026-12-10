// CTargetManager, the AI target arbiter embedded in SystemManager as SystemManager::Targeting.
//
// Implemented in AI/TargetManager.cpp. It derives from IObjInspect::CSubtargetEnumerator,
// so SystemManager.h can only be read after this header.
//
// Retail: Common.dll, class TargetManager.

#pragma once

#include "Exports.h"
#include "IObjInspect.h"

#include <cstddef>

class SystemManager;

// CTargetManager -- the AI target arbiter embedded in SystemManager. Common.dll exports only
// the three forced-target and enemy-clamp members below; Server.dll's pub::AI forced-target
// and enemy-clamp functions call them on the ship's target manager.
// Members are defined in TargetManager.cpp.
struct AITarget; // Common/SystemManager.h -- CTargetManager::MatchesAttackOrder's argument
struct AITargetVector; // Common/SystemManager.h -- the AI target list UpdateAttackTargetOverride scans
class PathfindManager; // Common/PathfindManager.h -- the user-zone probes of the candidate scan

class CTargetManager : public IObjInspect::CSubtargetEnumerator  // retail: TargetManager
{
public:
    // Sole caller SystemManager's constructor. Zeroes the per-tick candidate counters and
    // clamp flags and sets m_SubtargetID = SUBOBJ_ID_NONE, nothing else. m_Owner and the
    // forced-target count stay unset until Attach.
    CTargetManager();

    // Keeps the closest-facing subtarget; see the definition. Always returns false.
    bool EnumerateEquip(unsigned short id, unsigned type) override;
    // Returns false.
    bool EnumerateSubpart(unsigned short id, unsigned collisionGroup) override;

    // Called from SystemManager's setup with the SystemManager. Refuses (returns false,
    // writes nothing) unless newOwner is non-null and its Watcher targets something; otherwise
    // m_Owner = newOwner, m_AttackState = ATTACK_STATE_COMBAT_OVER, m_NumForcedTargets = 0,
    // m_AggressionRatio = 0.5f, m_AnchorPosition = 0, m_CommitTimer = 0, m_Committed = false,
    // and returns true.
    bool Attach(SystemManager* newOwner);

    // Called from SystemManager's tick with the frame time. While m_Committed:
    // m_CommitTimer += dt, and once it exceeds 10.0f the commitment lapses (timer, anchor and
    // flag cleared).
    void UpdateCommitTimer(float dt);

    // The owner's current target: IObjInspect::GetTarget(IObjRW*&) on m_Owner->Watcher's
    // object into a zeroed local, which is returned. The object is not null-tested, as in the
    // original. Fifteen call sites; IBehaviorManager::GetDebuggerTarget forwards here.
    IObjRW* GetTarget() const;

    // Asks the owner ship for its current target. Same pointer as target -> false. Both
    // non-null with equal GetID() -> true, no change. Otherwise the ship's
    // IObjAffect::SetTarget(target, subTarget, -1) and true. Callers CFaceBehavior::Evaluate
    // and the trail behavior.
    bool RetargetOwner(IObjRW* target, unsigned short subTarget);

    // Same receiver as GetTarget, then IObjInspect::GetSubtarget(unsigned short&) into a local
    // seeded with SUBOBJ_ID_NONE, which is returned. Sole caller UpdateBehaviorTick.
    unsigned short GetSubTarget() const;

    // Stores newState in m_AttackState unless it is already there, and reports the change
    // through the owning IBehaviorManager's CContentCallback, when set, as
    // CombatStateNotification: ATTACK_STATE_ENGAGED -> (CSN_ENGAGE, owner id, owner's target
    // id or 0), ATTACK_STATE_NO_ENGAGE -> (CSN_NO_ENGAGE, owner id, 0),
    // ATTACK_STATE_COMBAT_OVER -> (CSN_COMBAT_OVER, owner id, 0); other values only store.
    // ATTACK_STATE_ENGAGED also copies the own ship's position into m_AnchorPosition. Callers
    // ScanAutoTurretTargets and UpdateAttackTargetOverride.
    void SetAttackState(int newState);

    // The per-tick attack-target arbitration, called from IBehaviorManager::UpdateBehaviorTick
    // on SystemManager::Targeting: the directive-override target, the close-range commit, the
    // zone / aggression gates, the two AI-target-list scans and the arbitration through
    // SelectAttackCandidate.
    void UpdateAttackTargetOverride();

    // Zone property flags of a 20-unit sphere at probeSrc's position (through
    // m_Owner->ObjectDB->GetZoneDB()): returns 0 when Universe::ZONE_PROP_DAMAGE is set;
    // otherwise decodes bits 1/2/4, 8/0x10/0x20 and Universe::ZONE_PROP_NEBULA into
    // out3[0..2] (levels 1..3, 1..3, 1) and returns 1.
    int QueryZonePropertyLevels(IObjInspect const* probeSrc, int* out3);

    // Picks one of candidateCount AITarget pointers against the personality's job attack
    // order and the enemy-count clamp, preferring stickyTarget's record on a random pick;
    // writes the matching attack-order record's WeaponFlags to *outPriority (0xF when none).
    // Null when nothing matches.
    AITarget* SelectAttackCandidate(AITarget** candidates, int candidateCount,
                                     IObjRW const* stickyTarget, int* outPriority);

    // The share of nearby combat power that is hostile: own toughness plus every
    // friendly-enough scanned object's, against every hostile-enough one's; returns
    // hostile / (own + hostile) when that sum exceeds 0.01, else 0.0f. The quotient is
    // returned unrounded as a double, and both callers compare it unrounded.
    // Callers UpdateAttackTargetOverride and GetScanResponse.
    double GetHostilePowerRatio();

    // The body of the exported IBehaviorManager::GetScanResponse, which forwards here.
    // Asks the object database for type, drops the AI target list, then answers 1 when
    // GetHostilePowerRatio() is below the personality's loot-flee threshold and 0 otherwise.
    pub::AI::ScanResponse GetScanResponse(Uint type);

    // Sole caller: ScanAutoTurretTargets. Walks the personality's job attack order -- the
    // {class, range, weapon flags} records of JobParams.AttackPreferences, ended by
    // ATTACK_CLASS_END -- and returns true on the first record whose class mask meets
    // candidate's lazily cached type flags.
    bool MatchesAttackOrder(AITarget* candidate);

    COMMON_API int SubmitForcedTarget(unsigned int targetID);  // retail: submit_forced_target
    COMMON_API int RemoveForcedTarget(unsigned int targetID);  // retail: remove_forced_target
    // Stores into two module globals (both start at 2), not into `this`.
    // retail: set_player_enemy_clamp
    COMMON_API void SetPlayerEnemyClamp(int minClamp, int maxClamp);

    enum { MAX_FORCED_TARGETS = 8 };

    // The values of m_AttackState; SetAttackState reports them to the content callback as
    // CombatStateNotification CSN_ENGAGE / CSN_NO_ENGAGE / CSN_COMBAT_OVER.
    enum AttackState
    {
        ATTACK_STATE_ENGAGED = 0,     // a hostile target was acquired
        ATTACK_STATE_NO_ENGAGE = 1,    // hostiles around (aggression ratio above the threshold), none engaged
        ATTACK_STATE_COMBAT_OVER = 2,  // not in combat (Attach starts here, a combat drift ends there)
    };

public:
    int GetAttackState() const { return m_AttackState; }
    float GetAggressionRatio() const { return m_AggressionRatio; }
    int GetSelectionPriority() const { return m_SelectionPriority; }

private:
    // What the candidate scan of UpdateAttackTargetOverride filters against.
    struct CandidateScan
    {
        Vector const& SelfPos;    // the owner's position at the start of the tick
        IObjRW* Leader;           // the formation leader, or null when the owner leads itself
        PathfindManager* Probe;   // the receiver of the user-zone probes
        float HostileThreshold;   // attitude a candidate must be at or below
        bool UseZoneTier;         // candidates must pass the zone-tier test
    };

    // The steps of UpdateAttackTargetOverride, in the order the tick runs them.
    // Ends combat when the engaged owner has drifted from the anchor; returns whether it did.
    bool EndCombatOnDrift(Vector const& selfPos);
    // True when the object's zone decodes to a tier the personality may target in.
    bool IsInTargetableZoneTier(IObjInspect const* object);
    // Counts the hostile entries of the list; returns the attitude threshold of the candidate
    // scan (-1.0f when a maximally hostile entry is close, else -0.6f).
    float CountHostileNeighbours(AITargetVector const* targets, Vector const& selfPos);
    // Stores the hostile power ratio; true when it is above the personality's threshold.
    bool IsAggressionAboveThreshold();
    // Collects up to 16 attack candidates into slots; returns their number.
    int GatherAttackCandidates(AITargetVector const* targets, CandidateScan const& scan,
                               AITarget** slots);
    // The filter chain a non-forced candidate must pass.
    bool IsAttackCandidate(AITarget* candidate, CandidateScan const& scan, bool skipContainmentTest);
    // Engages the selected target and hands it on to the formation.
    void EngageTarget(IObjInspect* selectedIface, int selectionPriority, bool followLeader,
                      IObjRW* leaderTarget);
    // Points the owner at the leader's target unless it already holds it.
    void FollowLeaderTarget(IObjRW* leaderTarget);
    // Gives the target to every non-player formation follower of the owner's ship.
    void ShareTargetWithFollowers(IObjInspect* selectedIface);

    SystemManager* m_Owner;                  // set by Attach
    int m_AttackState;                       // an AttackState; UpdateBehaviorTick tests it
    float m_AggressionRatio;                 // the hostile power ratio of the last tick; Attach sets 0.5f
    float m_SubtargetDistanceSq;             // EnumerateEquip keeps the smallest value it has seen
    unsigned short m_SubtargetID;            // EnumerateEquip stores the matching id; constructor SUBOBJ_ID_NONE
    int m_NumForcedTargets;
    unsigned int m_ForcedTargets[MAX_FORCED_TARGETS];
    Vector m_AnchorPosition;                 // SetAttackState caches the own position here on ATTACK_STATE_ENGAGED
    bool m_Committed;                       // set when the engaged owner drifts from the anchor
    float m_CommitTimer;                     // UpdateCommitTimer accumulates it
    int m_SelectionPriority;                 // UpdateAttackTargetOverride stores the chosen tier's priority
    int m_NumHostileCandidates;                    // per-tick candidate counters of UpdateAttackTargetOverride
    int m_NumMaxHostileCandidates;
    int m_NumSelected;
    bool m_SelectedIsPlayer;                // set when the pick is a player
    int m_TargetedEnemyCount;                // zeroed by the constructor
    // Per-tick flags of the player enemy clamp in SelectAttackCandidate. A player candidate
    // already targeted by more enemies than the clamp max is dropped from the list
    // (m_PlayerOverClampDropped) unless it is the only candidate left, in which case it is kept
    // (m_PlayerOverClampKept). Zeroed by the constructor and at the start of every
    // UpdateAttackTargetOverride; no reader in Common.
    bool m_PlayerOverClampKept;
    bool m_PlayerOverClampDropped;
};
