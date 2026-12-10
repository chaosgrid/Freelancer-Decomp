// The random-mission runtime machine: one per offer of a DestroyMission
// (CDestroyMission::CreateRuntimeMachines through CreateRmRuntimeMachine).
//
// The machine is a machine group (CRmMachineGroup) holding three sub-machines that keep the
// records of what it spawned (solars, ships, loot), the mission objectives it shows, and the
// triggers of its comm sequences. Bodies in RandomMissionMachine.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Missions/MissionObject.h"
#include "RandomMission.h"
#include "RandomMissionOffer.h"
#include "RandomMissionRuntime.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

class CContentNpcShip;              // ContentNpcShip.h
class CRandomMissionObject;         // RandomMissionObject.h
struct CContentPlayerState;         // ContentPlayerState.h

// =======================================================================================
// Messages of the sub-machines. The message type is the caller's (the RM_MSG_* constants).
// =======================================================================================

// A solar the solar machine tracked was destroyed (RM_MSG_SOLAR_DESTROYED).
class CRmSolarMessage : public CStateMachineMessage
{
public:
    CRmSolarMessage(unsigned int type, unsigned int inObjectID);
    CStateMachineMessage* Clone() const override;

    unsigned int ObjectID;
};

// Loot events (RM_MSG_CRITICAL_LOOT_SPAWNED, RM_MSG_LOOT_DESTROYED, RM_MSG_LOOT_PICKED_UP,
// RM_MSG_CRITICAL_LOOT_GONE, RM_MSG_LOOT_DROPPED, RM_MSG_LOOT_LOST) and RM_MSG_DROP_LOOT.
class CRmLootMessage : public CStateMachineMessage
{
public:
    CRmLootMessage(unsigned int type, unsigned int inObjectID, unsigned int inValue);
    CStateMachineMessage* Clone() const override;

    unsigned int ObjectID;
    unsigned int Value;                             // a player id, a count or 0
};

// The loot machine's answer to a DOCK_EVENT (RM_MSG_LOOT_HOLDER_DOCKED).
class CRmLootPlayerMessage : public CStateMachineMessage
{
public:
    CRmLootPlayerMessage(unsigned int type, unsigned int inObjectID, unsigned int inShipID,
                         unsigned int inBaseID);
    CStateMachineMessage* Clone() const override;

    unsigned int ObjectID;
    unsigned int ShipID;                            // DockEventMessage::ShipID
    unsigned int BaseID;                            // DockEventMessage::BaseID
};

// Ship events of the ship machine (RM_MSG_SHIP_DESTROYED, RM_MSG_GROUP_DESTROYED,
// RM_MSG_GROUP_TARGETS_DESTROYED).
class CRmShipMessage : public CStateMachineMessage
{
public:
    CRmShipMessage(unsigned int type, unsigned int inGroup, unsigned int inObjectID);
    CStateMachineMessage* Clone() const override;

    unsigned int Group;                             // the ship record's Group
    unsigned int ObjectID;
};

// RM_MSG_SPAWN_GROUP: a delayed ship group, Cookie being the group's serial. Sent by
// CRmVignetteMachine::SpawnGroupWithTriggers and the vignette states.
class CRmCookieMessage : public CStateMachineMessage
{
public:
    explicit CRmCookieMessage(unsigned int inCookie);
    CStateMachineMessage* Clone() const override;

    unsigned int Cookie;
};

// A comm sequence conversation on its way to the runtime machine (RM_MSG_CONVERSATION). Built
// on the stack by CRmOfferComponent::SendConversations; the destructor deletes the
// conversation and Clone clones it. Clone does not test its new copy for null.
class CRmConversationMessage : public CStateMachineMessage
{
public:
    // Keeps a Clone of source.
    explicit CRmConversationMessage(CRmConversationBase* source);
    // The shallow member copy; Clone replaces Conversation with its own Clone afterwards.
    CRmConversationMessage(CRmConversationMessage const& other) = default;
    CRmConversationMessage& operator=(CRmConversationMessage const&) = delete;
    ~CRmConversationMessage() override;
    CStateMachineMessage* Clone() const override;

    CRmConversationBase* Conversation;              // owned
};

// =======================================================================================
// Records of the spawned objects.
// =======================================================================================

// CRmSpawnRecord::State values.
enum RmRecordState
{
    RM_RECORD_ALIVE = 2,
    // OBJECT_DESTROYED (a loot record: DESTROY_FUSE or DESTROY_VANISH)
    RM_RECORD_DESTROYED = 3,
    // A loot record's OBJECT_DESTROYED with any other cause, in practice DESTROY_TRACTORED: a
    // player took it.
    RM_RECORD_TRACTORED = 4,
};


// The base of the records the sub-machines keep of each spawned object.
class CRmSpawnRecord
{
public:
    CRmSpawnRecord();
    virtual ~CRmSpawnRecord();

    bool Hostile = true;                           // hostile to players
    FixedString<0x30> Name;
    // RmRecordState (RM_RECORD_TRACTORED only for loot).
    int State = RM_RECORD_ALIVE;
    unsigned int Flags = 0;                         // RmRecordFlags
    // The attitude towards the players (SetPlayerAttitudes); -2.0 means none.
    float Attitude = -2.0f;
    unsigned int ObjectID = 0;                      // the SpaceObj id
    // Set only on ship records (read by CRmVignetteMachine::Shutdown and SetPlayerAttitudes).
    CContentNpcShip* NpcShip = nullptr;
    std::vector<RmLootSpawn> Loot;
};

// A spawned solar; built by CRmRuntimeMachine::SpawnSolar and kept by the solar machine.
class CRmSolarRecord : public CRmSpawnRecord
{
public:
    int SolarType = -1;                             // RmSolarSpawn::SolarType
    int Reputation = -1;                            // the pub::Reputation::Alloc handle
};

// A spawned ship; built by CRmRuntimeMachine::SpawnShipGroup and kept by the ship machine.
class CRmShipRecord : public CRmSpawnRecord
{
public:
    // CRmShipSpawn::ShipKind: RM_SHIP_KIND_BIG or RM_SHIP_KIND_DEFENSIVE, the ResolveLine
    // speakers RM_TARGET_BIG_SHIP / RM_TARGET_DEFENSIVE_SHIP. BuildRmShips gives the big kind
    // only to the first ship of a block with a target ship.
    int Kind = 0;
    unsigned int Group = 0;                         // the ship group's serial
};

// A spawned critical loot; built by CRmRuntimeMachine::SpawnLoot and kept by the loot machine.
class CRmLootRecord : public CRmSpawnRecord
{
public:
    // The object the loot was spawned next to (RmLootSpawn::Info.OwnerObjID);
    // CRmLootMachine::Query filters on it.
    unsigned int ParentID = 0;
    int Units = 0;                                  // the loot's units left (LOOT_ACQUIRED)
    int Kind = 0;                                   // RmLootSpawn::Kind (RmLootKind)
    int CriticalLootMode = 0;                       // RmLootSpawn::CriticalLootMode
    unsigned int HolderID = 0;                      // the player holding it, 0 = none
    unsigned short CargoSlot = 0;                   // SUBOBJ_ID_NONE or the LOOT_ACQUIRED slot
    // The good (LOOT_ACQUIRED); GetArchetypeID turns it back into loot.
    unsigned int GoodID = 0;
};

// A list of records. A sub-machine's Records list owns its records; the lists the queries of
// the sub-machines return are non-owning copies.
class CRmRecordList
{
public:
    CRmRecordList() = default;
    virtual ~CRmRecordList() = default;
    // Deletes every record (the nodes stay).
    virtual void DeleteAll();
    // The first record with ObjectID == id; 0 never matches.
    virtual CRmSpawnRecord* FindByID(unsigned int id);
    // The first record whose name equals inName (strcmp).
    virtual CRmSpawnRecord* FindByName(FixedString<0x30> inName);

    std::list<CRmSpawnRecord*> Records;
};

// =======================================================================================
// Sub-machines: each keeps the records of one kind of spawned object and reports their events
// to the runtime machine that owns it.
// =======================================================================================
class CRmSubMachine : public CStateMachineMessageHandler
{
public:
    explicit CRmSubMachine(unsigned int inOwnerID);

    // SendImmediateMessage to the owner; public so the runtime machine can reach the
    // protected CMessageHandler member.
    void SendToOwner(CStateMachineMessage* message);

    unsigned int GetOwnerID() const { return m_OwnerID; }

private:
    unsigned int m_OwnerID;                         // the runtime machine's handler id
};

// The solar machine (CRmRuntimeMachine::m_Solars).
class CRmSolarMachine : public CRmSubMachine
{
public:
    explicit CRmSolarMachine(unsigned int inOwnerID);
    // Records.DeleteAll, then the members and the bases.
    ~CRmSolarMachine() override;

    // State 0, OBJECT_DESTROYED of a record -> RM_RECORD_DESTROYED and an
    // RM_MSG_SOLAR_DESTROYED CRmSolarMessage to the owner.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // The records with kind (-1 = any) == SolarType, inState (0 = any) == State and
    // mask (0 = any) & Flags.
    CRmRecordList Query(int kind, int inState, unsigned int mask);

    CRmRecordList Records;
};

// The ship machine (CRmRuntimeMachine::m_Ships).
class CRmShipMachine : public CRmSubMachine
{
public:
    explicit CRmShipMachine(unsigned int inOwnerID);
    ~CRmShipMachine() override;

    // State 0, OBJECT_DESTROYED of a record -> RM_RECORD_DESTROYED and the group's messages.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // kind (0 = any), inState (0 = any), mask (0 = any).
    CRmRecordList Query(int kind, int inState, unsigned int mask);
    // The records of group (-1 gives an empty list).
    CRmRecordList QueryGroup(unsigned int group);

    CRmRecordList Records;
};

// The loot machine (CRmRuntimeMachine::m_Loot).
class CRmLootMachine : public CRmSubMachine
{
public:
    explicit CRmLootMachine(unsigned int inOwnerID);
    ~CRmLootMachine() override;

    // State 0; RM_MSG_DROP_LOOT and the controller messages OBJECT_DESTROYED, LOOT_ACQUIRED,
    // DOCK_EVENT and SYSTEM_UNLOADED.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // Every argument 0 = any; compared in the order inParentID, inHolderID,
    // inCriticalLootMode, kind, inState.
    CRmRecordList Query(int inCriticalLootMode, int kind, unsigned int inParentID, int inState,
                        unsigned int inHolderID);

    CRmRecordList Records;
};

// =======================================================================================
// Triggers on the ship records (CRmTrigger, RandomMissionRuntime.h). Built only by
// CRmVignetteMachine and added to it with CRmMachineGroup::AddAndRecordStateMachine.
// =======================================================================================

// Fires once at most m_Threshold records of the list are alive.
class CRmShipCountTrigger : public CRmTrigger
{
public:
    // The base with m_OneShot true and m_RearmDelay 1.0.
    CRmShipCountTrigger(unsigned int inCookie, unsigned int inOwnerID, CRmRecordList* inRecords,
                        int inThreshold);

    // In RM_TRIGGER_ARMED, on an enter event or OBJECT_DESTROYED, CountAlive() <= m_Threshold
    // -> RM_TRIGGER_FIRED; true for both, false for anything else.
    bool OnArmed(CSMEventData const* event, int const& state) override;
    // The records with Hostile set and State RM_RECORD_ALIVE.
    virtual int CountAlive();

private:
    CRmRecordList* m_Records;                         // the ship machine's list
    int m_Threshold;
};

// Fires on the health of the records of one ship kind.
class CRmShipHealthTrigger : public CRmTrigger
{
public:
    // The base with m_OneShot true and m_RearmDelay 1.0.
    CRmShipHealthTrigger(unsigned int inCookie, unsigned int inOwnerID, CRmRecordList* inRecords,
                         int inThreshold, int inKind);

    // In RM_TRIGGER_ARMED: an enter event -> RM_TRIGGER_FIRED when GetLowestHealth() is not -1
    // and <= m_Threshold (true); OBJECT_DAMAGED of a record of m_Kind -> RM_TRIGGER_FIRED with
    // that record as the activator when the percent drop is below m_Threshold (true).
    bool OnArmed(CSMEventData const* event, int const& state) override;
    // The lowest health percent (pub::SpaceObj::GetHealth, current / max * 100 truncated) of
    // the alive records (Hostile, RM_RECORD_ALIVE) of m_Kind; -1 without one.
    virtual int GetLowestHealth();

private:
    CRmRecordList* m_Records;                         // the ship machine's list
    int m_Threshold;
    int m_Kind;                                       // CRmShipRecord::Kind
};

// =======================================================================================
// The runtime machine base: the machine group of one offer, with its three sub-machines, its
// objectives and the text parameters of its offer. Only CRmVignetteMachine derives from it.
// =======================================================================================
class CRmRuntimeMachine : public CRmMachineGroup, public IRmTextParamSource
{
public:
    explicit CRmRuntimeMachine(CRmOffer* inOffer);
    // The offer released, the objective vector freed, the objective list (with its
    // objectives), then ~CRmMachineGroup (which removes the sub-machines by id).
    ~CRmRuntimeMachine() override;

    // Empty here. The mission's EndMission calls it.
    virtual void Shutdown();
    // The system of the first objective that has one, else the offer's system id.
    virtual unsigned int GetSystemID();
    virtual CRmSpawnRecord* FindSolarByName(FixedString<0x30> inName);
    virtual CRmSpawnRecord* FindShipByName(FixedString<0x30> inName);
    // Fills the speaker (speaker true) or the listeners of line from its kinds
    // (RmCommLine::Speaker / RmCommSequence::Target).
    virtual bool ResolveLine(bool speaker, CRmLine* line, CContentPlayerState* player);
    // False in RM_STATE_SUCCEEDED, RM_STATE_FAILED and RM_STATE_DONE (the mission save asks
    // it).
    virtual bool CanSave();
    // RM_STATE_IDLE and an enter event -> RM_STATE_WAIT_START.
    virtual bool OnIdle(CSMEventData const* event, int const& state);
    // RM_STATE_WAIT_START and RM_MSG_START_MACHINE for this machine -> RM_STATE_STARTED.
    virtual bool OnWaitStart(CSMEventData const* event, int const& state);
    // RM_STATE_STARTED and an enter event -> RM_STATE_START.
    virtual bool OnStarted(CSMEventData const* event, int const& state);
    // UpdatePlayerObjectives for every mission player in this machine's system; then
    // m_ObjectivesChanged = false.
    virtual void RefreshObjectives();
    // CMissionPlayer::SendPlaceholderObjective for every mission player.
    virtual void SendPlaceholderObjectives();
    // Rebuilds one player's objective list.
    virtual void UpdatePlayerObjectives(unsigned int inPlayerID);
    // The path objectives towards the first objective.
    virtual bool UpdatePathObjectives(CMissionPlayer* player, bool* changed);
    // The player's attitudes (SetPlayerAttitudes) and the CRmObjectiveTargets objectives
    // rebuilt for it.
    virtual void OnPlayerJoined(unsigned int inPlayerID);
    // Every ship / solar attitude towards player.
    virtual void SetPlayerAttitudes(CContentPlayerState* player);
    // SpawnSolar for every solar of solars.
    virtual void SpawnSolars(std::list<RmSolarSpawn>* solars);
    // Creates one solar and its record.
    virtual bool SpawnSolar(RmSolarSpawn* solar);
    // Creates a ship group and its records. notFirst: the group is not the first of its
    // component.
    virtual bool SpawnShipGroup(RmShipGroup* group, bool notFirst);
    // Creates one loot and its record.
    virtual bool SpawnLoot(RmLootSpawn* loot);
    // SpawnLoot for every loot of record, parented to it.
    virtual void SpawnRecordLoot(CRmSpawnRecord* record);
    // The mission succeeded (CRmVignetteMachine::OnSucceeded).
    virtual void OnSucceeded() = 0;

    // The mission's player states (CRandomMissionObject::GetPlayerStates).
    std::vector<CContentPlayerState*>* GetMissionPlayers();
    // The mission's player map (CRandomMissionObject::GetPlayerStateMap).
    std::map<unsigned int, CContentPlayerState*>* GetMissionPlayerMap();

protected:
    // RM_STATE_IDLE..RM_STATE_STARTED -> OnIdle, OnWaitStart, OnStarted; always false.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // The mission objective of objective appended (and objective kept).
    void AddObjective(int key, CRmObjective* objective);
    // The same inserted before where.
    void InsertObjective(int key, CRmObjective* objective,
                         std::vector<CRmObjective*>::iterator where);
    // The objective of key rebuilt in place; false without one.
    bool RebuildObjective(int key);
    // The objective of key dropped; false without one.
    bool RemoveObjective(int key);
    // The objective of key, or end.
    std::vector<CRmObjective*>::iterator FindObjective(int key);

    // The position in m_Objectives of the m_ActiveObjectives entry where (one more when a path
    // objective is in the list).
    std::list<CMissionObjective*>::iterator ObjectiveListPosition(
        std::vector<CRmObjective*>::iterator where);

    CRmSolarMachine* m_Solars = nullptr;              // owned by the group
    CRmShipMachine* m_Ships = nullptr;                // owned by the group
    CRmLootMachine* m_Loot = nullptr;                 // owned by the group
    // The mission objectives built from m_ActiveObjectives (CreateMissionObjective), in the
    // same order after an optional run of path objectives at the front.
    MissionObjectiveList m_Objectives;
    bool m_ObjectivesChanged = false;
    std::vector<CRmObjective*> m_ActiveObjectives;
    // The mission (CRmOffer::Mission, written by CDestroyMission::CreateRuntimeMachines before
    // the factory).
    CRandomMissionObject* m_Mission;
    // The offer, one reference.
    RmRef<CRmOffer> m_Offer;
    Vector m_Position = {};                           // the centre of the mission area
    // The combat area radius: 3500.0 from the ctor, RM_STATE_START and RM_STATE_MAIN_BATTLE,
    // g_RmVignetteOuterRadius (9500.0) from the exit of RM_STATE_TARGET_BATTLE. The area
    // triggers use it +- 250.
    float m_AreaRadius = 3500.0f;
    // The comm sequences RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN, RM_COMM_FIRST_BIG_SHIP_SPAWN and
    // RM_COMM_FIRST_FRIENDLY_SPAWN were sent (SpawnGroupWithTriggers).
    unsigned char m_DefensiveShipSpawnSent = 0;
    unsigned char m_BigShipSpawnSent = 0;
    unsigned char m_FriendlySpawnSent = 0;
    // A player reached the 10000 range of the target or the main battle (an exclusion sphere
    // was added); a DOCK_EVENT fails the mission only after it.
    unsigned char m_AreaReached = 0;
    // The fail reason the failed state sends.
    RmFailReason m_FailReason = RM_FAIL_UNKNOWN_0;
};

// 30.0, set to 45.0 by the first runtime machine built outside single player: the "return to
// the combat area" countdown of the vignette machine.
extern float g_RmMultiplayerDelay;

// The runtime machine's states (RM_STATE_IDLE..RM_STATE_START the base's, the others the
// vignette machine's). State 4 is never entered.
enum RmMachineState
{
    RM_STATE_IDLE = 0,                // enter -> RM_STATE_WAIT_START
    RM_STATE_WAIT_START = 1,           // RM_MSG_START_MACHINE -> RM_STATE_STARTED
    RM_STATE_STARTED = 2,             // enter -> RM_STATE_START
    RM_STATE_START = 3,               // HandleStart
    RM_STATE_SUCCEEDED = 5,           // HandleSucceeded
    RM_STATE_FAILED = 6,              // HandleFailed
    RM_STATE_DONE = 7,                // HandleDone
    RM_STATE_PRE_BATTLE = 8,           // HandlePreBattle
    RM_STATE_TARGET_BATTLE = 9,        // HandleTargetBattle
    RM_STATE_APPROACH_MAIN = 10,       // HandleApproachMain
    RM_STATE_MAIN_BATTLE = 11,         // HandleMainBattle
    RM_STATE_CRITICAL_LOOT = 12,       // HandleCriticalLoot
};

// =======================================================================================
// The vignette runtime machine, the one machine CreateRmRuntimeMachine builds.
// =======================================================================================
class CRmVignetteMachine : public CRmRuntimeMachine
{
public:
    explicit CRmVignetteMachine(CRmVignetteOffer* inOffer);
    ~CRmVignetteMachine() override;

    // The vignette offer's text parameters.
    bool GetTextParam(int param, FmtStr* out) override;

    // Frees the zones, wakes the ships, releases the solars, destroys the critical loot.
    void Shutdown() override;
    // The reward text to the first player; the players near the mission area get
    // PLAYER_FLAG_MISSION_AREA and 120 seconds.
    void OnSucceeded() override;
    // Every mark of this machine's objects removed for players, and the critical loot taken
    // from the players holding it.
    virtual void UnmarkObjects(std::vector<CContentPlayerState*> const* players);

protected:
    // RandomMissionVignette.cpp: the "any state" messages (state < 0), RM_STATE_IDLE..
    // RM_STATE_STARTED through OnIdle, OnWaitStart and OnStarted (false), then the vignette
    // states, one Handle* function each.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

private:
    // The pieces of OnStateEvent, one per state (RandomMissionVignette.cpp).
    bool HandleAnyState(CSMEventData const* event);
    bool HandleStart(CSMEventData const* event);             // RM_STATE_START
    bool HandlePreBattle(CSMEventData const* event);         // RM_STATE_PRE_BATTLE
    bool HandleTargetBattle(CSMEventData const* event);      // RM_STATE_TARGET_BATTLE
    bool HandleApproachMain(CSMEventData const* event);      // RM_STATE_APPROACH_MAIN
    bool HandleMainBattle(CSMEventData const* event);        // RM_STATE_MAIN_BATTLE
    bool HandleCriticalLoot(CSMEventData const* event);      // RM_STATE_CRITICAL_LOOT
    bool HandleSucceeded(CSMEventData const* event);         // RM_STATE_SUCCEEDED
    bool HandleFailed(CSMEventData const* event);            // RM_STATE_FAILED
    bool HandleDone(CSMEventData const* event);              // RM_STATE_DONE

    // RM_OBJ_KILL_SHIPS and RM_OBJ_KILL_BIG_SHIPS dropped; every alive flagged ship loses its
    // flags and its mark for every mission player.
    void ClearShipTargets();
    // The same for RM_OBJ_KILL_BIG_SOLAR / RM_OBJ_KILL_OTHER_SOLARS and the solars.
    void ClearSolarTargets();
    // Spawns the ship group serial of component (SpawnShipGroup) unless it was spawned, marks
    // its targets (MarkGroupTargets), sends the first-spawn comm sequences, and arms the
    // triggers that spawn the next group (with cookie).
    void SpawnGroupWithTriggers(unsigned int serial, CRmShipComponent* component,
                                unsigned int cookie);
    // After the flagged ships of a kind died, RM_OBJ_KILL_BIG_SHIPS (big ships) or
    // RM_OBJ_KILL_SHIPS (defensive ships) is dropped.
    void OnFlaggedShipsLost(unsigned int objectID);
    // One of RM_OBJ_KILL_BIG_SHIPS, RM_OBJ_KILL_BIG_SOLAR, RM_OBJ_KILL_SHIPS and
    // RM_OBJ_KILL_OTHER_SOLARS is active.
    bool HasTargetObjectives();
    // RM_COMM_IN_SPACE_IN_SYSTEM or RM_COMM_IN_SPACE_NOT_IN_SYSTEM for a mission player with a
    // ship.
    void SendSystemConversations(unsigned int inPlayerID, unsigned int systemID);
    // The target objective (RM_OBJ_KILL_SHIPS / RM_OBJ_KILL_BIG_SHIPS) of a spawned group and
    // the RM_OBJ_DONT_KILL_SHIPS objective.
    void MarkGroupTargets(CRmRecordList* members, CRmObjectiveMap* map);

    // The original has a dword here that the factory zeroes; nothing reads it.
    // The game time the players left the combat area (GetContentGameTime, stored as float),
    // -1.0 while they are in it.
    float m_LeftAreaTime = -1.0f;
    RmRef<CRmVignetteOffer> m_VignetteOffer;         // one reference
};

// 3500.0 + 6000.0: the combat area radius from the main battle on.
extern float g_RmVignetteOuterRadius;

// A runtime machine for offer when its machine type is an RmMachineType (always a vignette
// machine), else none; *out = the machine (null when none). True when one was built.
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out);
