// The per-player content state: the player's rank, visited bases and systems, vnpc and rumor
// records, tradelane and dock access, and the player ship.
//
// The retail object is 0x10c bytes (FUN_06f46b90), kept in a map keyed by player id. Offsets
// below are the retail ones; containers are current std types (no retail ABI). The class is
// implemented in m_PlayerState.cpp (state, save, access) and PlayerStateLoad.cpp (load, stats, rank).
//
// Retail: Content.dll, TU46 (06f46940-06f4a780).

#pragma once

#include "NPCs/ShipBase.h"    // CContentShipBase (TU50)
#include "Core/ContentRef.h" // CContentRefObject (vtable 06fb43f8)

#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct IDString;   // common_id.h
class INIReader;

// VnpcRecord::MissionState: the outcome of the mission a bar character gave
// (JoinMissionAsGroup sets ACTIVE; EndLiveMission turns ACTIVE into the callers' 2 on
// success, 3 on failure, 4 on abort or when another mission replaces it).
enum VnpcMissionState : unsigned int
{
    VNPC_MISSION_NONE = 0,
    VNPC_MISSION_ACTIVE = 1,
    VNPC_MISSION_SUCCEEDED = 2,
    VNPC_MISSION_FAILED = 3,
    VNPC_MISSION_ABORTED = 4,
};

// [mPlayer] "vnpc" record (vector at player +0xec, 0x10 stride): base, npc, and two values.
struct VnpcRecord
{
    unsigned int baseID;          // +0x00
    unsigned int npcID;           // +0x04 the bar character's nickname id
    unsigned int talkCount;       // +0x08 RecordVnpcTalk: 1 on the first talk, then ++
    unsigned int missionState;    // +0x0c VnpcMissionState
};

// [mPlayer] "rumor" record (vector at player +0xfc, 8 stride).
struct RumorRecord
{
    unsigned int rumorID;         // +0x00
    unsigned int count;           // +0x04 AddRumor: 1 on the first, then ++
};

// [mPlayer] "tlr_exception" record (vector at player +0x38, 8 stride): the two rings that
// bound an exempt stretch of a lane (Act_PlayerCanTradelane's nickname pairs).
struct TlrException
{
    unsigned int firstRingID;     // +0x00
    unsigned int secondRingID;    // +0x04
};

// CContentPlayerState::m_EncounterFlags (+0xd0) bits, named after their readers.
enum ContentPlayerFlags : unsigned int
{
    // EncounterParams: the player gets no encounter of a hostile (<= -0.6) faction.
    PLAYER_FLAG_NO_HOSTILE_ENCOUNTERS = 0x1,
    // EncounterParams: the player gets no encounter of any other faction.
    PLAYER_FLAG_NO_FRIENDLY_ENCOUNTERS = 0x2,
    // Set by the random mission in its offer / destination system or near its objective
    // (with a 120 s m_MissionAreaTimeout); SpacePopClampBlockAttitudes clamps for it.
    PLAYER_FLAG_MISSION_AREA = 0x4,
    // Set by the random mission in its destination system; no trade lane attacks
    // (CSystemInfo::SpawnTradeLaneAttack).
    PLAYER_FLAG_MISSION_DEST_SYSTEM = 0x8,
};

// Retail player +0x48 (0x5c bytes): statistics block, saved by FUN_06f495f0 and
// loaded by FUN_06f49780.
struct ContentPlayerStats
{
    std::map<unsigned int, int> m_ShipTypesKilled;              // +0x00
    std::map<unsigned char, int> m_RandomMissionsCompleted;     // +0x14
    std::map<unsigned char, int> m_RandomMissionsAborted;       // +0x28
    std::map<unsigned char, int> m_RandomMissionsFailed;        // +0x3c
    float m_TotalCashEarned = 0.0f;                             // +0x50
    float m_TotalTimePlayed = 0.0f;                             // +0x54
    std::vector<unsigned int> m_SystemsVisited;                 // +0x58
    std::vector<unsigned int> m_BasesVisited;                   // +0x68
    std::vector<unsigned int> m_HolesVisited;                   // +0x78

    // FUN_06f495f0: write the statistics block.
    void Save(FILE* file) const;
    // FUN_06f49780 (RET 4): read one statistics key of [mPlayer].
    void LoadValue(INIReader* reader);
};

// Retail FUN_06eb6be0: vtable 06fb4640 {FUN_06eacd40 AddRef, FUN_06eacd50 Release,
// FUN_06f06eb0 scalar deleting dtor} -- the CContentRefObject slots (+4 reference count =
// 1) -- and +8 reputation = -1.
struct CContentPlayerStateBase : public CContentRefObject
{
    int m_Reputation;                 // +0x08

    CContentPlayerStateBase();

    // FUN_06eb6bb0 (TU19, 21 callers): pub::Reputation::GetAffiliation(&Reputation, &Out);
    // returns Out (the call's status is ignored).
    unsigned int GetAffiliation() const;
    // FUN_06f33f80 (an ICF-folded +8 getter, so the address says nothing about the
    // receiver; this class's own copy is FUN_06eb7080, TU20): returns +8.
    int GetReputation() const;
};

// Parameter block of the player ship (GameSupport msg 0x36 local, ctor FUN_06efff70): the
// TU50 block (TU20 params, +0x44 0, +0x48/+0x4c -1, +0x50 vector, +0x60 list, +0x6c..+0x74
// 0) and the ship's space object id at +0x78. The +0x60 directive list
// (CContentShipParams::Directives) stays empty for the player.
struct CContentPlayerShipParams : public CContentShipParams
{
    unsigned int m_ShipID = 0;                                  // +0x78 pub::Player::GetShip
};

// Player ship controller owned by the player state at +0x10 (0x190 bytes). Created by
// GameSupport message 0x36 (player launch). Vtables 06fbb044 {FUN_06f472c0 deleting dtor,
// the TU50 slots 1-4} and 06fbb040 {FUN_06f57820} at +0x118.
struct CSystemInfo;   // m_SystemInfo.h (TU58), the value of DAT_06fd3a5c

class CContentPlayerShip : public CContentShipBase
{
public:
    // FUN_06f471d0 (RET 4): TU50 base, SpaceObjId = Params->ShipId, then the "PLAYER"
    // state graph through pub::AI::SubmitState.
    explicit CContentPlayerShip(CContentPlayerShipParams const* params);
    // FUN_06f472e0 (called by the deleting dtor FUN_06f472c0).
    ~CContentPlayerShip() override;

    // FUN_06f47430 (RET 4): GameSupport msg 0x25 -- remember the target; a jump hole
    // (type & 0x80000) and its jump target go into the owner's holes_visited.
    void OnTargetChanged(unsigned int const* targetID);
    // FUN_06f47590 (RET 4; caller SpaceSupport heartbeat): the hostile space objects
    // of the system within 2500 of the ship (see m_HostileContacts); entering / leaving that
    // state flips m_InCombat and mutes / unmutes the system's NPC ships.
    void UpdateHostileContacts(float deltaTime);
    // FUN_06f47850 (caller SpaceSupport msg 0x3b): m_InCombat = 0, m_CalmSince = -1.0,
    // m_HostileContactCount = 0.
    void ResetHostileState();
    // FUN_06f47840 (caller TU29): m_CalmSince.
    double GetCalmSince() const;
    // FUN_06f47870 (caller TU29): m_HostileContactCount.
    int GetHostileContactCount() const;

    unsigned int m_TargetID = 0;                                // +0x174
    // +0x178: the game time the last hostile contact was lost (FUN_06f47590); -1.0
    // (DAT_06fb7d70) while hostiles are near.
    double m_CalmSince = -1.0;
    // +0x180 list, node 0x14 (0xc value); the dtor frees the nodes without element dtors.
    // Writer FUN_06f47590: a hostile space object within 2500 of the ship.
    struct HostileContact
    {
        CContentSpaceObj* object;                             // +0x00
        float timeNear;                                       // +0x04 seconds spent near
        float timeSinceSeen;                                  // +0x08 reset to 0 when seen
    };
    std::list<HostileContact> m_HostileContacts;
    // +0x18c: contacts added since the ship last became calm (0 from the ctor).
    int m_HostileContactCount = 0;
};

// TU17 base record (map DAT_06fcee70 value); BaseDB.h.
struct CContentBase;

struct CContentPlayerState : CContentPlayerStateBase
{
    unsigned int m_PlayerID;                                    // +0x0c
    CContentPlayerShip* m_ShipObject = nullptr;                 // +0x10 owned
    unsigned int m_LocationID = 0;                              // +0x14
    CSystemInfo* m_SystemRecord = nullptr;                      // +0x18 FUN_06f75f30 result
    CContentBase* m_BaseRecord = nullptr;                       // +0x1c
    // +0x20: 0 from the ctor; GameSupport msg 0x39 sets 1 when the player's ship is
    // destroyed (Server ObjectDestroyedEvent, ship id = event +0). No reader in Content.
    unsigned char m_ShipDestroyed = 0;
    unsigned char m_CanDock;                                   // +0x21
    std::vector<unsigned int> m_DockExceptions;                 // +0x24
    unsigned char m_CanTradelane;                              // +0x34
    std::vector<TlrException> m_TradelaneExceptions;           // +0x38
    ContentPlayerStats m_Stats;                                // +0x48
    unsigned int m_EncounterFlags;                              // +0xd0 ContentPlayerFlags
    // +0xd4: seconds until PLAYER_FLAG_MISSION_AREA clears (UpdateTime), -1 = idle.
    float m_MissionAreaTimeout;
    // +0xd8: the controller id of the mission the player is on (JoinMission,
    // JoinMissionAsGroup; 0 after LeaveLiveMission).
    unsigned int m_LiveMissionID;
    unsigned int m_MissionNumber;                               // +0xdc
    // +0xe0: the next mission vendor offer id, 1 at first; only AllocateVendorOfferID
    // (FUN_06f48c50) reads and writes it.
    unsigned int m_NextVendorOfferID;
    // +0xe4 / +0xe8: the player's last maneuver, SpaceSupport msg PLAYER_MANEUVER {player,
    // target, behavior id}: the behavior id (BehaviorTypes; 10 formation is reset to 0 when the
    // player leaves the formation) and its target (0 when that object is destroyed).
    unsigned int m_ManeuverBehaviorID;
    unsigned int m_ManeuverTargetID;
    std::vector<VnpcRecord> m_Vnpcs;                           // +0xec
    std::vector<RumorRecord> m_Rumors;                         // +0xfc

    // FUN_06f46b90. The retail dtor FUN_06f47060 only destroys the containers:
    // it does not delete m_ShipObject (no vtable call on +0x10).
    explicit CContentPlayerState(unsigned int inPlayerID);

    // Vtable 06fbb02c slot 1, LAB_06f479a0: --count only (the map DAT_06fd0bbc owns
    // the object; GameSupport msg 8 deletes it through slot 2 FUN_06f46ec0).
    unsigned int Release() override;

    // FUN_06f47ba0 (RET 8): can_dock and its exception list (Act_PlayerCanDock).
    void SetDockAccess(unsigned char can, std::vector<unsigned int> const* exceptions);
    // FUN_06f47d60 (RET 8): can_tl and its exception pairs (Act_PlayerCanTradelane).
    void SetTradelaneAccess(unsigned char can, std::vector<TlrException> const* exceptions);
    // FUN_06f47ee0 (RET 8): the trade lane check of a lane request (TU55 FUN_06f6fcb0):
    // 0 allowed, 1 or 2 refused.
    int CheckTradelaneRoute(unsigned int ringA, unsigned int ringB);
    // FUN_06f47d10 (RET 4): can_dock inverted for the targets of its exception list.
    bool CanDockAt(unsigned int dockTargetID) const;
    // FUN_06f47880: delete the old ship object through its vtable, store the new one.
    void SetShipObject(CContentPlayerShip* newShip);
    // FUN_06f478c0: return +0x18.
    CSystemInfo* GetSystemRecord() const;
    // FUN_06f47980: return +0x1c.
    CContentBase* GetBaseRecord() const;
    // FUN_06f478b0: the system record's id, 0 without one.
    unsigned int GetSystemID() const;
    // FUN_06f481e0: the ship object's SpaceObj id, 0 without a ship.
    unsigned int GetShipID() const;
    // FUN_06f47af0 (RET 4): the ship's position; docked, the position of the base
    // (pub::GF::GetBasePosition of the system and base ids, 0 without a record), else 0.
    Vector* GetPosition(Vector* out) const;
    // FUN_06f478d0: system change (0 = left the system).
    void OnSystemChange(unsigned int systemID);
    // FUN_06f479b0: base enter / exit (0 = exit).
    void OnBaseChange(unsigned int baseID);
    // FUN_06f47b90: store +0x14.
    void SetLocation(unsigned int inLocationID);
    // FUN_06f49030: heartbeat — play time and the +0xd4 countdown.
    void UpdateTime(float deltaTime);
    // FUN_06f481f0: write the [mPlayer] section.
    void Save(FILE* file);

    // Statistics readers used by GameSupport msg 0x33 (player stats request).
    // FUN_06f49210 / FUN_06f49270 / FUN_06f492d0: count for one random-mission type, 0 if absent.
    int GetRandomMissionsCompleted(unsigned char missionType) const;
    int GetRandomMissionsAborted(unsigned char missionType) const;
    int GetRandomMissionsFailed(unsigned char missionType) const;
    // FUN_06f49330 / FUN_06f49350 / FUN_06f49370: visited-list sizes.
    int GetBasesVisitedCount() const;
    int GetHolesVisitedCount() const;
    int GetSystemsVisitedCount() const;
    // FUN_06f49390 / FUN_06f493a0: ftol of the float totals.
    int GetTotalCashEarned() const;
    int GetTotalTimePlayed() const;
    // FUN_06f493b0: number of ship types killed.
    unsigned int GetShipTypesKilledCount() const;
    // FUN_06f493c0: {ship type, count} pairs in key order.
    void CopyShipTypesKilled(unsigned int* out) const;
    // FUN_06f48d80 (thiscall, RET 4): Count of the first Rumors record whose rumorID is
    // Id, 0 when none.
    unsigned int FindRumor(unsigned int id) const;
    // FUN_06f48db0 (thiscall, RET 4; callers TU19, TU17): ++Count of the first Rumors
    // record for Id, else a new record {Id, 1} at the end.
    void AddRumor(unsigned int id);
    // FUN_06f48ca0 (thiscall, RET 8; caller TU19): a bar character was talked to.
    // NpcId 0 -> nothing. The first Vnpcs record {BaseId, NpcId}: none, or TalkCount == 0
    // -> a new record {BaseId, NpcId, 1, 0} at the end; else a MissionState other than
    // ACTIVE -> NONE, and ++TalkCount.
    void RecordVnpcTalk(unsigned int baseID, unsigned int npcID);
    // FUN_06f487d0 (thiscall; callers TU19, TU17): +0xd8, else the
    // first non-zero +0xd8 among the group members that have a state, else 0.
    unsigned int GetGroupLiveMission() const;
    // FUN_06f48c50 (thiscall; only caller TU35 FUN_06f047e0): returns +0xe0 and
    // post-increments it -- the id of a new mission vendor offer.
    unsigned int AllocateVendorOfferID();
    // FUN_06f48070 (thiscall): pub::Player::InspectCash + pub::Player::GetAssetValue of +0xc,
    // left on the FPU as (double)cash + asset value. Callers: SpaceSupport loot FUN_06f5cfa0;
    // TU15 Story (FStory inlines its own copy of the sum).
    double GetWorth() const;

    // FUN_06f48030 (RET 4; only caller Act_AdjAcct FUN_06ec7ef0):
    // pub::Player::AdjustCash(+0xc, Amount).
    void AdjustCash(int amount);

    // Mission end (TU38 slots 23/24).
    // FUN_06f48050 (RET 4): pub::Player::RewardGroup(+0xc, Amount).
    void RewardGroup(int amount);
    // FUN_06f480c0: pub::Player::GetGroupSize(+0xc) into a local preset to 1.
    unsigned int GetGroupSize() const;
    // FUN_06f487c0: +0xd8, the live mission controller.
    unsigned int GetLiveMission() const;
    // FUN_06f48a20 (RET 0xc): +0xec records in MissionState ACTIVE take VnpcState
    // (VnpcMissionState); then the player (or, with bGroup, every group member that has a
    // state) leaves its mission.
    void EndLiveMission(unsigned int unused, int vnpcState, bool group);

    // Random-mission support (TU47 mission object).
    // FUN_06f471a0: return +0xd0.
    unsigned int GetFlags() const;
    // FUN_06f471b0 (RET 4): +0xd0 = Flags.
    void SetFlags(unsigned int flags);
    // FUN_06f471c0 (RET 4): +0xd4 (m_MissionAreaTimeout) = Countdown.
    void SetCountdown(float countdown);
    // FUN_06f480e0 (RET 4): *Out = pub::Player::GetName(+0xc); returns Out.
    std::wstring* GetName(std::wstring* out) const;
    // FUN_06f48190 (RET 4): true for the player himself, else pub::Player::IsGroupMember.
    bool IsGroupMember(unsigned int otherPlayerID) const;
    // FUN_06f481c0 (RET 4): pub::Player::GetGroupMembers(+0xc, *Out).
    void GetGroupMembers(std::vector<unsigned int>* out) const;
    // FUN_06f48ba0 (RET 0x10): +0xd8 = *ControllerId, message 0x100b {controller, player} to
    // every controller, then pub::Player::SetMsnID(+0xc, +0xd8, SubId or +0xc, bNotify, Arg).
    void JoinMission(unsigned int const* controllerID, unsigned int subID, bool notify,
                     unsigned int notifyArg);
    // FUN_06f49090 / FUN_06f49110 / FUN_06f49190 (RET 4): ++ the per-type count of the
    // statistics map +0x5c (completed) / +0x70 (aborted) / +0x84 (failed); absent -> 1.
    void CountRandomMissionCompleted(unsigned char missionType);
    void CountRandomMissionAborted(unsigned char missionType);
    void CountRandomMissionFailed(unsigned char missionType);

    // SpaceSupport support.
    // FUN_06f48c20 (RET 4): +0xe4 = Value (SpaceSupport FORMATION_LEAVE with 0,
    // PLAYER_MANEUVER with parms[2]).
    void SetManeuverBehaviorID(unsigned int value);
    // FUN_06f48c40 (RET 4): +0xe8 = Value (SpaceSupport msg 0x39 with 0 when it holds the
    // destroyed object, PLAYER_MANEUVER with parms[1]).
    void SetManeuverTargetID(unsigned int value);
    // FUN_06f48c10 (callers SpaceSupport, TU37 goto guide): +0xe4. With
    // GetManeuverTargetID the goto guide reads the pair PLAYER_MANEUVER stores.
    unsigned int GetManeuverBehaviorID() const;
    // FUN_06f48c30 (callers TU37 goto guide, SpaceSupport): +0xe8.
    unsigned int GetManeuverTargetID() const;
    // FUN_06f48fb0 (RET 4; caller SpaceSupport msg 0x39 with the killed ship's arch):
    // ++ m_ShipTypesKilled[ShipArchId], a new entry starting at 1.
    void CountShipTypeKilled(unsigned int shipArchID);
    // FUN_06f488b0 (RET 0x14; callers in TU2, TU17, TU19, TU21): the vnpc record
    // {VnpcOwner, *Vnpc} (+0xec) gets MissionState ACTIVE (VnpcOwner 0 or an empty Vnpc:
    // none);
    // then every group member with a state joins ControllerId as JoinMission does (+0xd8,
    // message 0x100b to controller 0 -- retail reuses param 1's slot for that 0 --,
    // pub::Player::SetMsnID with SubId = this player's id, or the member's when that is 0).
    void JoinMissionAsGroup(unsigned int controllerID, unsigned int vnpcOwner,
                            IDString const* vnpc, bool notify, unsigned int notifyArg);
    // FUN_06f48770 (RET 0xc; caller TU34 FUN_06f011f0): the first vnpc record
    // {BaseId, *NpcId} (+0xec) -> *OutValue = its MissionState, true; false (OutValue
    // untouched) when there is none.
    bool FindVnpcMissionState(unsigned int baseID, unsigned int const* npcID,
                              unsigned int* outValue) const;
    // FUN_06f48c60 (RET 8; caller TU34 FUN_06f00b90): TalkCount of the first vnpc
    // record {BaseId, NpcId} (+0xec), 0 when there is none.
    unsigned int GetVnpcTalkCount(unsigned int baseID, unsigned int npcID) const;

    // Content.dll FUN_06f49440 — rank / next-rank cash from the PTough scale table.
    void RecalculateRank();

    // FUN_06ef00d0 (TU27, thiscall on the player state): the state has a ship object (+0x10).
    // Callers in DestroyMission and TU61.
    bool HasShip() const;

    // FUN_06f483d0 (RET 4): read the [mPlayer] section (the counterpart of Save).
    void Load(INIReader* reader);
    // FUN_06f47a30 (RET 8): store +0xdc; with bAdvanceRank, the chapters that finish a rank
    // step the player rank first.
    void SetMissionNumber(unsigned int missionNumber, unsigned int advanceRank);
};

CContentPlayerState* FindContentPlayerState(unsigned int playerID);
// FUN_06f49c30: the first player state in key order, or null (Act_DockRequest).
CContentPlayerState* GetFirstContentPlayerState();
// FUN_06f49bc0: the player whose ship object carries this id, or null.
CContentPlayerState* FindContentPlayerStateByShip(unsigned int const* shipID);
// FUN_06f49b50 (cdecl): the first player state in key order whose live mission (+0xd8) is
// *ControllerId, or null. Caller TU58 CSystemInfo::FindObjectIDByName.
CContentPlayerState* FindContentPlayerStateByLiveMission(unsigned int const* controllerID);
// The map DAT_06fd0bbc itself. Retail TU53 walks it inline (FUN_06f66220, FUN_06f67660); the
// port hands the walkers the map.
std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates();
// FUN_06f49f90 (cdecl, by value; callers SpaceSupport msgs 0x37 / 0x3a):
// the system's m_SystemInfo (not null-tested) has players.
bool IsContentSystemOccupied(unsigned int systemID);
// FUN_06f002e0 body: drop the old state (virtual delete) and insert a new one.
CContentPlayerState* ReplaceContentPlayerState(unsigned int playerID);
// GameSupport msg 8 (logout): delete and erase the player's state, if any.
void RemoveContentPlayerState(unsigned int playerID);
// Walk of DAT_06fd0bbc in key order (GameSupport heartbeat).
void UpdateAllContentPlayerTimes(float deltaTime);

// Content.dll FUN_06f49c50 — load [PlayerToughnessScale] / ptough_graph_pt.
void LoadPlayerToughnessScale(INIReader* reader);

// TU53 locked gates (DAT_06fd1ca8, ordered {gate, players}); live in SpaceSupport.cpp.
// FUN_06f6d400.
void RegisterContentGateLock(unsigned int playerID, unsigned int gateID);
// FUN_06f6d2b0: gates locked for this player or for player 0, in table order, unique.
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates);
// FUN_06f6ce90: the gate is locked for this player or for player 0.
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID);
// FUN_06f6d1c0: NPC gate lock (DAT_06fd1cbc), unique.
void RegisterContentNpcGateLock(unsigned int const* gateID);
// FUN_06f6d280 (cdecl; callers TU58): *GateId is in the NPC lock list.
bool IsContentNpcGateLocked(unsigned int const* gateID);
// FUN_06f6d220 (cdecl; callers TU21, SpaceSupport msg 0x39): the first NPC lock of *GateId
// is removed.
void RemoveContentNpcGateLock(unsigned int const* gateID);
// FUN_06f6d5d0 (cdecl; callers TU21, SpaceSupport msg 0x39 with player 0): *PlayerId 0 drops the whole lock of *GateId; *GateId 0
// drops the player from every lock; otherwise from the lock of *GateId. In single player the
// player-0 entry of a touched lock goes too, and a lock left without players is removed.
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID);
// FUN_06f6cf20 (cdecl, by value; caller TU53 FUN_06f6c920): a player's ship asks
// IsContentGateLocked; an NPC ship only when it belongs to SpacePop (or is not a known
// ship of the gate's system) and the gate is in the NPC list.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID);
// FUN_06f67cd0: [locked_gates] of a save (GameSupport msg 0x40).
void LoadContentGateLocks(INIReader* reader);
// FUN_06f67bc0: write [locked_gates] (GameSupport msg 0x41).
void SaveContentGateLocks(FILE* file);

