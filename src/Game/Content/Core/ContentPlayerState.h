// The per-player content state: the player's rank, visited bases and systems, vnpc and rumor
// records, tradelane and dock access, and the player ship.
//
// The states are kept in a map keyed by player id. The class is implemented in
// ContentPlayerState.cpp (state, save, access) and ContentPlayerStateLoad.cpp (load, stats,
// rank).
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentShipBase.h"
#include "ContentRef.h"

#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct IDString;   // FLIDMaker.h
class INIReader;
struct PlayerStatsShipKills;   // Server/IServerTypes.h

// VnpcRecord::MissionState: the outcome of the mission a bar character gave
// (JoinMissionAsGroup sets VNPC_MISSION_ACTIVE; EndLiveMission turns it into the callers'
// VNPC_MISSION_SUCCEEDED, VNPC_MISSION_FAILED, or VNPC_MISSION_ABORTED on abort or when
// another mission replaces it).
enum VnpcMissionState : unsigned int
{
    VNPC_MISSION_NONE = 0,
    VNPC_MISSION_ACTIVE = 1,
    VNPC_MISSION_SUCCEEDED = 2,
    VNPC_MISSION_FAILED = 3,
    VNPC_MISSION_ABORTED = 4,
};

// [mPlayer] "vnpc" record: base, npc, and two values.
struct VnpcRecord
{
    unsigned int BaseID;
    unsigned int NpcID;           // the bar character's nickname id
    unsigned int TalkCount;       // RecordVnpcTalk: 1 on the first talk, then ++
    unsigned int MissionState;    // VnpcMissionState
};

// [mPlayer] "rumor" record.
struct RumorRecord
{
    unsigned int RumorID;
    unsigned int Count;           // AddRumor: 1 on the first, then ++
};

// [mPlayer] "tlr_exception" record: the two rings that bound an exempt stretch of a lane
// (Act_PlayerCanTradelane's nickname pairs).
struct TlrException
{
    unsigned int FirstRingID;
    unsigned int SecondRingID;
};

// CContentPlayerState::m_EncounterFlags bits, named after their readers.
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

// The player's statistics block, saved and loaded with the [mPlayer] section.
struct ContentPlayerStats
{
    std::map<unsigned int, int> ShipTypesKilled;
    std::map<unsigned char, int> RandomMissionsCompleted;
    std::map<unsigned char, int> RandomMissionsAborted;
    std::map<unsigned char, int> RandomMissionsFailed;
    float TotalCashEarned = 0.0f;
    float TotalTimePlayed = 0.0f;
    std::vector<unsigned int> SystemsVisited;
    std::vector<unsigned int> BasesVisited;
    std::vector<unsigned int> HolesVisited;

    // Write the statistics block.
    void Save(FILE* file) const;
    // Read one statistics key of [mPlayer].
    void LoadValue(INIReader* reader);
};

// The reference-counted base of the player state: holds the player's reputation handle, -1
// until set.
struct CContentPlayerStateBase : public CContentRefObject
{
protected:
    int m_Reputation;

public:
    CContentPlayerStateBase();

    // pub::Reputation::GetAffiliation of m_Reputation; returns the affiliation (the call's
    // status is ignored).
    unsigned int GetAffiliation() const;
    int GetReputation() const;
};

// Parameter block of the player ship, built by GameSupport Message::SPACE_ENTER: the
// CContentShipParams block and the ship's space object id. The directive list
// (CContentShipParams::Directives) stays empty for the player.
struct CContentPlayerShipParams : public CContentShipParams
{
    unsigned int ShipID = 0;                                  // pub::Player::GetShip
};

struct CSystemInfo;   // SystemInfo.h

// Player ship controller owned by the player state (m_ShipObject). Created by GameSupport
// Message::SPACE_ENTER (player launch).
class CContentPlayerShip : public CContentShipBase
{
public:
    // CContentShipBase from params, SpaceObjID = params->ShipID, then the "PLAYER" state
    // graph through pub::AI::SubmitState.
    explicit CContentPlayerShip(CContentPlayerShipParams const* params);
    ~CContentPlayerShip() override;

    // GameSupport Message::SHIP_LEFT_SYSTEM: remember the target; a target with the
    // OBJ_CRUISER type bit and its jump target go into the owner's holes_visited.
    void OnTargetChanged(unsigned int const* targetID);
    // SpaceSupport heartbeat: the hostile space objects of the system within 2500 of the ship
    // (see m_HostileContacts); entering / leaving that state flips m_InCombat and mutes /
    // unmutes the system's NPC ships.
    void UpdateHostileContacts(float deltaTime);
    // SpaceSupport Message::SYSTEM_ENTER: m_InCombat = 0, m_CalmSince = -1.0,
    // m_HostileContactCount = 0.
    void ResetHostileState();
    double GetCalmSince() const;
    int GetHostileContactCount() const;
    unsigned int GetTargetID() const { return m_TargetID; }

private:
    unsigned int m_TargetID = 0;
    // The game time the last hostile contact was lost (UpdateHostileContacts); -1.0 while
    // hostiles are near.
    double m_CalmSince = -1.0;
    // Written by UpdateHostileContacts: a hostile space object within 2500 of the ship.
    struct HostileContact
    {
        CContentSpaceObj* Object;
        float TimeNear;                                       // seconds spent near
        float TimeSinceSeen;                                  // reset to 0 when seen
    };
    std::list<HostileContact> m_HostileContacts;
    // Contacts added since the ship last became calm (0 from the constructor).
    int m_HostileContactCount = 0;
};

// Base record; BaseDB.h.
struct CContentBase;

struct CContentPlayerState : CContentPlayerStateBase
{
private:
    unsigned int m_PlayerID;
    CContentPlayerShip* m_ShipObject = nullptr;                 // owned
    unsigned int m_LocationID = 0;
    CSystemInfo* m_SystemRecord = nullptr;                      // FindSystemInfo result
    CContentBase* m_BaseRecord = nullptr;
    // 0 from the constructor; GameSupport Message::OBJECT_DESTROYED sets 1 when the player's
    // ship is destroyed. No reader in Content.
    unsigned char m_ShipDestroyed = 0;
    unsigned char m_CanDock;
    std::vector<unsigned int> m_DockExceptions;
    unsigned char m_CanTradelane;
    std::vector<TlrException> m_TradelaneExceptions;
public:
    ContentPlayerStats Stats;
private:
    unsigned int m_EncounterFlags;                              // ContentPlayerFlags
    // Seconds until PLAYER_FLAG_MISSION_AREA clears (UpdateTime), -1 = idle.
    float m_MissionAreaTimeout;
    // The controller id of the mission the player is on (JoinMission, JoinMissionAsGroup; 0
    // after LeaveLiveMission).
    unsigned int m_LiveMissionID;
    unsigned int m_MissionNumber;
    // The next mission vendor offer id, 1 at first; only AllocateVendorOfferID reads and
    // writes it.
    unsigned int m_NextVendorOfferID;
    // The player's last maneuver, SpaceSupport message PLAYER_MANEUVER {player, target,
    // behavior id}: the behavior id (BehaviorTypes; the formation behavior is reset to 0 when
    // the player leaves the formation) and its target (0 when that object is destroyed).
    unsigned int m_ManeuverBehaviorID;
    unsigned int m_ManeuverTargetID;
    std::vector<VnpcRecord> m_Vnpcs;
    std::vector<RumorRecord> m_Rumors;

public:
    // As in the original, the destructor only destroys the containers: it does not delete
    // m_ShipObject.
    explicit CContentPlayerState(unsigned int inPlayerID);

    unsigned int GetPlayerID() const { return m_PlayerID; }
    CContentPlayerShip* GetShipObject() const { return m_ShipObject; }
    unsigned int GetLocationID() const { return m_LocationID; }
    void SetShipDestroyed(unsigned char value) { m_ShipDestroyed = value; }
    unsigned int GetMissionNumber() const { return m_MissionNumber; }

    // Decrements the count only: the player-state map owns the object, and GameSupport
    // Message::PLAYER_LOGOUT deletes it.
    unsigned int Release() override;

    // can_dock and its exception list (Act_PlayerCanDock).
    void SetDockAccess(unsigned char can, std::vector<unsigned int> const* exceptions);
    // can_tl and its exception pairs (Act_PlayerCanTradelane).
    void SetTradelaneAccess(unsigned char can, std::vector<TlrException> const* exceptions);
    // The trade lane check of a lane request: 0 allowed, 1 or 2 refused.
    int CheckTradelaneRoute(unsigned int ringA, unsigned int ringB);
    // can_dock inverted for the targets of its exception list.
    bool CanDockAt(unsigned int dockTargetID) const;
    // Delete the old ship object, store the new one.
    void SetShipObject(CContentPlayerShip* newShip);
    CSystemInfo* GetSystemRecord() const;
    CContentBase* GetBaseRecord() const;
    // The system record's id, 0 without one.
    unsigned int GetSystemID() const;
    // The ship object's SpaceObj id, 0 without a ship.
    unsigned int GetShipID() const;
    // The ship's position; docked, the position of the base (pub::GF::GetBasePosition of the
    // system and base ids, 0 without a record), else 0.
    Vector* GetPosition(Vector* out) const;
    // System change (0 = left the system).
    void OnSystemChange(unsigned int systemID);
    // Base enter / exit (0 = exit).
    void OnBaseChange(unsigned int baseID);
    void SetLocation(unsigned int inLocationID);
    // Heartbeat: play time and the m_MissionAreaTimeout countdown.
    void UpdateTime(float deltaTime);
    // Write the [mPlayer] section.
    void Save(FILE* file);

    // Statistics readers used by GameSupport Message::REQUEST_PLAYER_STATS.
    // Count for one random-mission type, 0 if absent.
    int GetRandomMissionsCompleted(unsigned char missionType) const;
    int GetRandomMissionsAborted(unsigned char missionType) const;
    int GetRandomMissionsFailed(unsigned char missionType) const;
    // Visited-list sizes.
    int GetBasesVisitedCount() const;
    int GetHolesVisitedCount() const;
    int GetSystemsVisitedCount() const;
    // The float totals truncated to int.
    int GetTotalCashEarned() const;
    int GetTotalTimePlayed() const;
    // Number of ship types killed.
    unsigned int GetShipTypesKilledCount() const;
    // The player-stats ship-kill table: one entry per ship type, in key order.
    void CopyShipTypesKilled(PlayerStatsShipKills* out) const;
    // Count of the first m_Rumors record whose RumorID is id, 0 when none.
    unsigned int FindRumor(unsigned int id) const;
    // ++Count of the first m_Rumors record for id, else a new record {id, 1} at the end.
    void AddRumor(unsigned int id);
    // A bar character was talked to. npcID 0 -> nothing. The first m_Vnpcs record {baseID,
    // npcID}: none, or TalkCount == 0 -> a new record {baseID, npcID, 1, VNPC_MISSION_NONE}
    // at the end; else a MissionState other than VNPC_MISSION_ACTIVE -> VNPC_MISSION_NONE,
    // and ++TalkCount.
    void RecordVnpcTalk(unsigned int baseID, unsigned int npcID);
    // m_LiveMissionID, else the first non-zero m_LiveMissionID among the group members that
    // have a state, else 0.
    unsigned int GetGroupLiveMission() const;
    // Returns m_NextVendorOfferID and post-increments it: the id of a new mission vendor
    // offer.
    unsigned int AllocateVendorOfferID();
    // pub::Player::InspectCash + pub::Player::GetAssetValue of the player, returned in double
    // as (double)cash + asset value. Callers: SpaceSupport loot; CStory has its own copy of
    // the sum.
    double GetWorth() const;

    // Only caller Act_AdjAcct: pub::Player::AdjustCash(m_PlayerID, amount).
    void AdjustCash(int amount);

    // Mission end.
    // pub::Player::RewardGroup(m_PlayerID, amount).
    void RewardGroup(int amount);
    // pub::Player::GetGroupSize(m_PlayerID) into a local preset to 1.
    unsigned int GetGroupSize() const;
    // m_LiveMissionID, the live mission controller.
    unsigned int GetLiveMission() const;
    // m_Vnpcs records in VNPC_MISSION_ACTIVE take vnpcState (VnpcMissionState); then the
    // player (or, with group, every group member that has a state) leaves its mission.
    void EndLiveMission(unsigned int unused, int vnpcState, bool group);

    // Random-mission support.
    // Return m_EncounterFlags.
    unsigned int GetFlags() const;
    // m_EncounterFlags = flags.
    void SetFlags(unsigned int flags);
    // m_MissionAreaTimeout = countdown.
    void SetCountdown(float countdown);
    // *out = pub::Player::GetName(m_PlayerID); returns out.
    std::wstring* GetName(std::wstring* out) const;
    // True for the player himself, else pub::Player::IsGroupMember.
    bool IsGroupMember(unsigned int otherPlayerID) const;
    // pub::Player::GetGroupMembers(m_PlayerID, *out).
    void GetGroupMembers(std::vector<unsigned int>* out) const;
    // m_LiveMissionID = *controllerID, Message::PLAYER_MISSION_CHANGED {controller, player} to
    // every controller, then pub::Player::SetMsnID(m_PlayerID, m_LiveMissionID, subID or
    // m_PlayerID, notify, notifyArg).
    void JoinMission(unsigned int const* controllerID, unsigned int subID, bool notify,
                     unsigned int notifyArg);
    // ++ the per-type count of Stats.RandomMissionsCompleted / RandomMissionsAborted /
    // RandomMissionsFailed; absent -> 1.
    void CountRandomMissionCompleted(unsigned char missionType);
    void CountRandomMissionAborted(unsigned char missionType);
    void CountRandomMissionFailed(unsigned char missionType);

    // SpaceSupport support.
    // m_ManeuverBehaviorID = value (SpaceSupport FORMATION_LEAVE with 0, PLAYER_MANEUVER with
    // PlayerManeuverMessage::BehaviorID).
    void SetManeuverBehaviorID(unsigned int value);
    // m_ManeuverTargetID = value (SpaceSupport Message::OBJECT_DESTROYED with 0 when it holds
    // the destroyed object, PLAYER_MANEUVER with PlayerManeuverMessage::TargetID).
    void SetManeuverTargetID(unsigned int value);
    // m_ManeuverBehaviorID. With GetManeuverTargetID the goto guide reads the pair
    // PLAYER_MANEUVER stores.
    unsigned int GetManeuverBehaviorID() const;
    unsigned int GetManeuverTargetID() const;
    // SpaceSupport Message::OBJECT_DESTROYED with the killed ship's arch:
    // ++ Stats.ShipTypesKilled[shipArchID], a new entry starting at 1.
    void CountShipTypeKilled(unsigned int shipArchID);
    // The vnpc record {vnpcOwner, *vnpc} gets VNPC_MISSION_ACTIVE (vnpcOwner 0 or an empty
    // vnpc: none); then every group member with a state joins controllerID as JoinMission does
    // (m_LiveMissionID, Message::PLAYER_MISSION_CHANGED to controller 0, pub::Player::SetMsnID
    // with subID = this player's id, or the member's when that is 0).
    void JoinMissionAsGroup(unsigned int controllerID, unsigned int vnpcOwner,
                            IDString const* vnpc, bool notify, unsigned int notifyArg);
    // The first vnpc record {baseID, *npcID} -> *outValue = its MissionState, true; false
    // (outValue untouched) when there is none.
    bool FindVnpcMissionState(unsigned int baseID, unsigned int const* npcID,
                              unsigned int* outValue) const;
    // TalkCount of the first vnpc record {baseID, npcID}, 0 when there is none.
    unsigned int GetVnpcTalkCount(unsigned int baseID, unsigned int npcID) const;

    // Rank and next-rank cash from the PTough scale table.
    void RecalculateRank();

    // The state has a ship object.
    bool HasShip() const;

    // Read the [mPlayer] section (the counterpart of Save).
    void Load(INIReader* reader);
    // Store m_MissionNumber; with advanceRank, the chapters that finish a rank step the
    // player rank first.
    void SetMissionNumber(unsigned int missionNumber, unsigned int advanceRank);

private:
    // EndLiveMission's leave-mission step: m_LiveMissionID = 0, the PLAYER_MISSION_CHANGED
    // message, then pub::Player::SetMsnID.
    void LeaveLiveMission();
};

CContentPlayerState* FindContentPlayerState(unsigned int playerID);
// The first player state in key order, or null (Act_DockRequest).
CContentPlayerState* GetFirstContentPlayerState();
// The player whose ship object carries this id, or null.
CContentPlayerState* FindContentPlayerStateByShip(unsigned int const* shipID);
// The first player state in key order whose live mission is *controllerID, or null. Caller
// CSystemInfo::FindObjectIDByName.
CContentPlayerState* FindContentPlayerStateByLiveMission(unsigned int const* controllerID);
// The player-state map itself, for the SpaceSupport code that walks it (inline in the
// original).
std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates();
// SpaceSupport Message::SPACE_EXIT / Message::SYSTEM_EXIT: the system's record (not
// null-tested) has players.
bool IsContentSystemOccupied(unsigned int systemID);
// CGameSupport::OnPlayerLoad: drop the old state (virtual delete) and insert a new one.
CContentPlayerState* ReplaceContentPlayerState(unsigned int playerID);
// GameSupport Message::PLAYER_LOGOUT: delete and erase the player's state, if any.
void RemoveContentPlayerState(unsigned int playerID);
// Walk of the player-state map in key order (GameSupport heartbeat).
void UpdateAllContentPlayerTimes(float deltaTime);

// Load [PlayerToughnessScale] / ptough_graph_pt.
void LoadPlayerToughnessScale(INIReader* reader);

