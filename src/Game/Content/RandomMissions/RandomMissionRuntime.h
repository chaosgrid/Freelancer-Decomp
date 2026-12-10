// The random-mission runtime objects: the trigger state machines and the machine group, the
// parametrised texts and objectives, the message types and the name tables.
//
// The triggers and the machine group are the CStateMachineMessageHandler derivatives the
// runtime machine is built on; beside them are the parametrised texts and objectives, the
// message types and the three name tables the runtime and the generator share. Bodies are in
// RandomMissionRuntime.cpp and RandomMissionTriggers.cpp.
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionDB.h"
#include "Common/INIReader.h"
#include "Common/StateMachine.h"

#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// Name tables ({name, value} rows, RmNamedValue from RandomMissionDB.h).
// ---------------------------------------------------------------------------------------

// 15 rows: the RmTextParam names. Read by CRmParamText::Parse and the generator's offer
// texts.
extern RmNamedValue const g_RmTextParamNames[15];

// The text parameters (names as in g_RmTextParamNames) the offers' GetTextParam fills into a
// FmtStr.
enum RmTextParam
{
    RM_TEXT_PARAM_NONE = 0,                    // FSTRING_PARAM_NONE
    RM_TEXT_PARAM_OFFER_GROUP = 1,              // OFFER_GROUP
    RM_TEXT_PARAM_HOSTILE_GROUP = 2,            // HOSTILE_GROUP
    RM_TEXT_PARAM_BIG_SOLAR = 3,                // BIG_SOLAR
    RM_TEXT_PARAM_OTHER_SOLAR = 4,              // OTHER_SOLAR
    RM_TEXT_PARAM_CRITICAL_LOOT = 5,            // CRITICAL_LOOT
    RM_TEXT_PARAM_TARGET_FULL_NAME = 6,          // TARGET_FULL_NAME
    RM_TEXT_PARAM_REWARD_MONEY = 7,             // REWARD_MONEY
    RM_TEXT_PARAM_FACTION_REWARD = 8,           // FACTION_REWARD
    RM_TEXT_PARAM_FACTION_HIT = 9,              // FACTION_HIT
    RM_TEXT_PARAM_TIME_TO_RETURN_TO_BATTLE = 10,   // TIME_TO_RETURN_TO_BATTLE
    RM_TEXT_PARAM_MISSION_DIFFICULTY = 11,      // MISSION_DIFFICULTY
    RM_TEXT_PARAM_OFFER_BASE = 12,              // OFFER_BASE
    RM_TEXT_PARAM_TARGET_ZONE = 13,             // TARGET_ZONE
    RM_TEXT_PARAM_TARGET_SYSTEM = 14,           // TARGET_SYSTEM
};

// 17 rows: comm_sequence trigger names, read by the generator.
extern RmNamedValue const g_RmCommTriggerNames[17];

// 12 rows: comm_sequence speaker/target names, read by the generator.
extern RmNamedValue const g_RmCommTargetNames[12];

// The comm sequence triggers (g_RmCommTriggerNames, VignetteParams.ini) the vignette machine
// passes to CRmOfferComponent::SendConversations. Names are the VignetteParams.ini strings.
enum RmCommTrigger
{
    RM_COMM_IN_SPACE_IN_SYSTEM = 1,                      // IN_SPACE_IN_SYSTEM
    RM_COMM_IN_SPACE_NOT_IN_SYSTEM = 2,                   // IN_SPACE_NOT_IN_SYSTEM
    RM_COMM_PRE_BATTLE_SPAWN_RANGE = 3,                  // PLAYER_IN_PRE_BATTLE_SPAWN_RANGE
    RM_COMM_KILLED_ALL_GOING_TO_MAIN = 4,                 // SUCCESS_KILLED_ALL_GOING_TO_MAIN
    RM_COMM_NOT_KILLED_ALL_GOING_TO_MAIN = 5,              // SUCCESS_NOT_KILLED_ALL_GOING_TO_MAIN
    RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE = 6,            // PLAYER_IN_MAIN_BATTLE_SOLAR_SPAWN_RANGE
    RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE = 7,             // PLAYER_IN_MAIN_BATTLE_SHIP_SPAWN_RANGE
    RM_COMM_FIRST_FRIENDLY_SPAWN = 8,                   // FIRST_FRIENDLY_SPAWN
    RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN = 9,              // FIRST_DEFENSIVE_SHIP_SPAWN
    RM_COMM_FIRST_BIG_SHIP_SPAWN = 10,                   // FIRST_BIG_SHIP_SPAWN
    RM_COMM_LEFT_COMBAT_AREA = 11,                      // LEFT_COMBAT_AREA
    RM_COMM_REENTERED_COMBAT_AREA = 12,                 // REENTERED_COMBAT_AREA
    RM_COMM_GLOBAL_SUCCESS = 13,                       // GLOBAL_SUCCESS
    RM_COMM_GLOBAL_FAIL_COMBAT_RANGE = 14,               // GLOBAL_FAIL_COMBAT_RANGE
    RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT = 15,     // GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT
    RM_COMM_GLOBAL_FAIL_OTHER = 16,                     // GLOBAL_FAIL_OTHER
};

// The comm sequence speakers / targets (g_RmCommTargetNames): RM_TARGET_BASE..
// RM_TARGET_FRIENDLY_SHIP speak, RM_TARGET_PLAYER..RM_TARGET_PLAYERS_OUT_OF_SYSTEM listen
// (CRmRuntimeMachine::ResolveLine). Names are the VignetteParams.ini strings.
enum RmCommTarget
{
    RM_TARGET_NONE = 0,                               // NONE
    RM_TARGET_BASE = 1,                               // BASE
    RM_TARGET_BIG_SOLAR = 2,                           // BIG_SOLAR
    RM_TARGET_BIG_SHIP = 3,                            // BIG_SHIP
    RM_TARGET_DEFENSIVE_SHIP = 4,                      // DEFENSIVE_SHIP
    RM_TARGET_FRIENDLY_SHIP = 5,                       // FRIENDLY_SHIP
    RM_TARGET_PLAYER = 6,                             // PLAYER
    RM_TARGET_ALL_PLAYERS = 7,                         // ALL_PLAYERS
    RM_TARGET_PLAYERS_IN_RANGE = 8,                     // PLAYERS_IN_RANGE
    RM_TARGET_PLAYERS_OUT_OF_RANGE = 9,                  // PLAYERS_OUT_OF_RANGE
    RM_TARGET_PLAYERS_IN_SYSTEM = 10,                   // PLAYERS_IN_SYSTEM
    RM_TARGET_PLAYERS_OUT_OF_SYSTEM = 11,                // PLAYERS_OUT_OF_SYSTEM
};

// ---------------------------------------------------------------------------------------
// State machine message types, each made by CStateMachineMessage::GenerateUniqueMessageType()
// at static initialisation, in this order. Named after their senders and readers
// (CDestroyMission, the sub-machines, the vignette machine).
// ---------------------------------------------------------------------------------------
extern unsigned int const RM_MSG_START_MACHINE;       // DestroyMission -> a runtime machine
extern unsigned int const RM_MSG_MACHINE_STARTED;     // machine -> mission, now running
extern unsigned int const RM_MSG_MACHINE_SUCCEEDED;   // machine done, next one may start
extern unsigned int const RM_MSG_MACHINE_FAILED;      // machine failed (CRmMachineFailedMessage)
extern unsigned int const RM_MSG_REFRESH_OBJECTIVES;  // the mission's objectives refreshed
// Ship machine -> runtime machine (CRmShipMessage {group, ship}): a ship destroyed; every
// member of its group destroyed; the group's last alive flagged member died.
extern unsigned int const RM_MSG_SHIP_DESTROYED;
extern unsigned int const RM_MSG_GROUP_DESTROYED;
extern unsigned int const RM_MSG_GROUP_TARGETS_DESTROYED;
extern unsigned int const RM_MSG_SOLAR_DESTROYED;         // solar machine, CRmSolarMessage
// Loot machine -> runtime machine (CRmLootMessage {loot, value}).
extern unsigned int const RM_MSG_CRITICAL_LOOT_SPAWNED;    // SpawnLoot, a critical loot created
extern unsigned int const RM_MSG_LOOT_DESTROYED;          // OBJECT_DESTROYED with DESTROY_FUSE
extern unsigned int const RM_MSG_LOOT_PICKED_UP;           // LOOT_ACQUIRED, all units taken {loot, ship}
extern unsigned int const RM_MSG_CRITICAL_LOOT_GONE;       // no alive critical loot left
extern unsigned int const RM_MSG_LOOT_HOLDER_DOCKED;       // DOCK_EVENT (CRmLootPlayerMessage)
extern unsigned int const RM_MSG_LOOT_DROPPED;            // reply to RM_MSG_DROP_LOOT {loot, ship}
extern unsigned int const RM_MSG_LOOT_LOST;               // OBJECT_DESTROYED with DESTROY_VANISH
extern unsigned int const RM_MSG_COUNTDOWN_TICK;          // vignette machine's 5 s "return to battle" tick
extern unsigned int const RM_MSG_SPAWN_GROUP;             // CRmCookieMessage, a delayed group (serial)
extern unsigned int const RM_MSG_CONVERSATION;           // CRmConversationMessage, to the GCS
extern unsigned int const RM_MSG_PLAYER_LEFT;             // DestroyMission, CRmPlayerLeftMessage
extern unsigned int const RM_MSG_DROP_LOOT;               // vignette -> loot machine {loot, holder ship}

// =======================================================================================
// The trigger state machines and the machine group the runtime machine is built on
// (RandomMissionTriggers.cpp). The vignette machine is their only user.
// =======================================================================================

struct CContentPlayerState;         // ContentPlayerState.h

// The "trigger fired" message type.
extern unsigned int const RM_MSG_TRIGGER_FIRED;

// Trigger fired. Built on the stack by CRmTrigger::Fire and sent to the trigger's owner.
class CRmTriggerFiredMessage : public CStateMachineMessage
{
public:
    CRmTriggerFiredMessage(unsigned int inCookie, bool inFinal, unsigned int inActivator);
    // A failed new returns null.
    CStateMachineMessage* Clone() const override;

    unsigned int Cookie;            // the trigger's m_Cookie
    bool Final;                    // the trigger will not fire again
    unsigned int Activator;         // the trigger's m_Activator
};

// CRmTrigger's states (OnStateEvent dispatches them to OnIdle..OnDone).
enum RmTriggerState
{
    RM_TRIGGER_IDLE = 0,        // OnIdle: enter -> RM_TRIGGER_ARMED
    RM_TRIGGER_ARMED = 1,       // OnArmed: the subclass's condition -> RM_TRIGGER_FIRED
    // OnFired: Fire, then RM_TRIGGER_DONE / RM_TRIGGER_REARM_WAIT / RM_TRIGGER_ARMED
    RM_TRIGGER_FIRED = 2,
    RM_TRIGGER_REARM_WAIT = 3,   // OnRearmWait: m_RearmDelay passed -> RM_TRIGGER_ARMED
    RM_TRIGGER_DONE = 4,        // OnDone
};

// A trigger: a state machine that sends a CRmTriggerFiredMessage to its owner once the
// subclass's condition (OnArmed) holds. The three trigger classes below and the two in
// RandomMissionMachine.h supply OnArmed.
class CRmTrigger : public CStateMachineMessageHandler
{
public:
    // Registers with the content message router.
    CRmTrigger(unsigned int inCookie, unsigned int inOwnerID, bool inOneShot,
               float inRearmDelay);

    // RM_TRIGGER_IDLE..RM_TRIGGER_DONE -> OnIdle..OnDone with (event, state); always false.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    virtual void SetActivator(unsigned int inActivator);
    virtual bool OnIdle(CSMEventData const* event, int const& state);
    virtual bool OnArmed(CSMEventData const* event, int const& state) = 0;
    virtual bool OnFired(CSMEventData const* event, int const& state);
    virtual bool OnRearmWait(CSMEventData const* event, int const& state);
    virtual bool OnDone(CSMEventData const* event, int const& state);
    virtual void Fire();

private:
    unsigned int m_OwnerID;           // handler id the fired message goes to
    unsigned int m_Activator = 0;     // SetActivator (a ship id from the subclasses)
    bool m_OneShot;                  // fired -> RM_TRIGGER_DONE instead of re-arming
    float m_RearmDelay;               // > 0: wait this long (RM_TRIGGER_REARM_WAIT) before re-arming
    double m_LastFireTime;            // the game time of the last Fire (only read after it)
    unsigned int m_Cookie;            // echoed in the fired message
};

// Fires when a player ship of the system comes within the radius of the centre.
class CRmProximityTrigger : public CRmTrigger
{
public:
    // The base with m_OneShot true and m_RearmDelay 1.0.
    CRmProximityTrigger(unsigned int inCookie, unsigned int inOwnerID, unsigned int inSystemID,
                        Vector const* inCenter, float inRadius,
                        std::vector<CContentPlayerState*> const* inPlayers);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    Vector m_Center;
    float m_RadiusSq;
    unsigned int m_SystemID;
    std::vector<CContentPlayerState*> const* m_Players;  // the runtime machine's list
};

// Fires m_Delay seconds after it is armed.
class CRmTimerTrigger : public CRmTrigger
{
public:
    // The base with m_OneShot true and m_RearmDelay 1.0.
    CRmTimerTrigger(unsigned int inCookie, unsigned int inOwnerID, float inDelay);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    float m_Delay;
};

// Fires once no player ship of the system is within the radius of the centre; the activator
// is the last such ship closer than 1e10 squared units. Same members as CRmProximityTrigger.
class CRmProximityLeaveTrigger : public CRmTrigger
{
public:
    // As CRmProximityTrigger's.
    CRmProximityLeaveTrigger(unsigned int inCookie, unsigned int inOwnerID,
                             unsigned int inSystemID, Vector const* inCenter, float inRadius,
                             std::vector<CContentPlayerState*> const* inPlayers);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    Vector m_Center;
    float m_RadiusSq;
    unsigned int m_SystemID;
    std::vector<CContentPlayerState*> const* m_Players;
};

// Machine group: the base of the runtime machine. Member machines are kept by handler id:
// m_Machines live as long as the group, m_StateMachines only until the next state change.
class CRmMachineGroup : public CStateMachineGroup
{
public:
    explicit CRmMachineGroup(IMessageRouter* inRouter);
    // Every id of m_Machines, then of m_StateMachines, goes to RemoveStateMachine (front
    // first); then ~CStateMachineGroup.
    ~CRmMachineGroup() override;

    // AddStateMachine(machine), then its handler id appended to m_StateMachines.
    void AddAndRecordStateMachine(CStateMachineMessageHandler* machine);
    // The same into m_Machines.
    void AddMachine(CStateMachineMessageHandler* machine);
    // RemoveStateMachine(id); then id is removed from m_StateMachines, or, when it is not
    // there, from m_Machines.
    void RemoveMachine(unsigned int id);

protected:
    // While a change is pending: OnStateEvent with an exit event, every m_StateMachines id
    // removed, the new state, OnStateEvent with an enter event.
    void HandleStateChange() override;

    std::vector<unsigned int> m_Machines;
    std::vector<unsigned int> m_StateMachines;
};

// ---------------------------------------------------------------------------------------
// Messages with one field after the CStateMachineMessage.
// ---------------------------------------------------------------------------------------

// Sent by a runtime machine when it fails; DestroyMission keeps the reason for FailMission.
class CRmMachineFailedMessage : public CStateMachineMessage
{
public:
    explicit CRmMachineFailedMessage(int inReason);
    CStateMachineMessage* Clone() const override;

    int Reason;
};

// DestroyMission sends it to every running machine when a player leaves.
class CRmPlayerLeftMessage : public CStateMachineMessage
{
public:
    explicit CRmPlayerLeftMessage(unsigned int inPlayerID);
    CStateMachineMessage* Clone() const override;

    unsigned int PlayerID;
};

// ---------------------------------------------------------------------------------------
// Text with parameters: a mad lib string id and the parameters (g_RmTextParamNames values)
// filled into it. The objective classes below derive from it.
// ---------------------------------------------------------------------------------------
class IRmTextParamSource;           // RandomMissionOffer.h

struct CRmParamText
{
protected:
    FmtStr m_Text;                   // built by Build
public:
    int StrID;
protected:
    std::vector<int> m_Params;        // g_RmTextParamNames values

public:
    CRmParamText();
    virtual ~CRmParamText();
    virtual void Parse(INIReader* reader, unsigned int index);
    // Builds m_Text once (mad lib StrID, source's GetTextParam per parameter) and returns
    // &m_Text.
    virtual FmtStr* Build(IRmTextParamSource* source);
    virtual bool IsEmpty() const;

    std::vector<int> const& GetParams() const { return m_Params; }
};

// ---------------------------------------------------------------------------------------
// Objective text: CRmParamText with the objective calls. The runtime machine keeps the
// objectives of its offer components (CRmObjectiveMap) in m_ActiveObjectives and turns each
// into a mission objective through CreateMissionObjective. Derived: CRmObjectiveNavMarker and,
// below it, CRmObjectiveTargets and CRmObjectiveCountdown.
// ---------------------------------------------------------------------------------------
class CMissionObject;               // MissionObject.h
class CMissionObjective;            // MissionObjective.h
class CRmRuntimeMachine;            // RandomMissionMachine.h

// The objective keys: CRmObjectiveText::Parse maps each VignetteParams.ini objective_text name
// to one; CRandomMissionGenerator::BuildObjectives files them in an offer component's
// CRmObjectiveMap, folding the pb_ / mb_ ship keys onto RM_OBJ_KILL_SHIPS /
// RM_OBJ_KILL_BIG_SHIPS / RM_OBJ_DONT_KILL_SHIPS; the runtime machine adds and removes them by
// key.
enum RmObjectiveKey
{
    RM_OBJ_GUIDE_TO_PRE_BATTLE = 1,              // "guide_to_pre_battle"
    RM_OBJ_GUIDE_TO_MAIN_BATTLE = 2,             // "guide_to_main_battle"
    RM_OBJ_GUIDE_TO_MAIN_FROM_PRE = 3,            // "guide_to_main_from_pre" (shown as RM_OBJ_GUIDE_TO_MAIN_BATTLE)
    RM_OBJ_KILL_BIG_SOLAR = 4,                  // "kill_big_solar"
    RM_OBJ_KILL_OTHER_SOLARS = 5,               // "kill_other_solars"
    RM_OBJ_KILL_SHIPS = 6,                     // pb_ / mb_ "kill_ships": the defensive ships
    RM_OBJ_KILL_BIG_SHIPS = 7,                  // pb_ / mb_ "kill_big_ships"
    RM_OBJ_DONT_KILL_SHIPS = 8,                 // pb_ / mb_ "dont_kill_ships"
    RM_OBJ_RETURN_TO_BATTLE = 9,                // "return_to_battle": the countdown
    RM_OBJ_DESTROY_LOOT = 0xa,                 // "destroy_loot"
    RM_OBJ_TRACTOR_LOOT = 0xb,                 // "TractorLoot"
    RM_OBJ_RETURN_LOOT = 0xc,                  // "return_loot": the dock of the offer base
    RM_OBJ_JETTISON_LOOT = 0xd,                // "jettison_loot"
    RM_OBJ_PB_KILL_SHIPS = 0x13,                // "pb_kill_ships" (target component)
    RM_OBJ_PB_KILL_BIG_SHIPS = 0x14,             // "pb_kill_big_ships"
    RM_OBJ_PB_DONT_KILL_SHIPS = 0x15,            // "pb_dont_kill_ships"
    RM_OBJ_MB_KILL_SHIPS = 0x16,                // "mb_kill_ships" (ship component)
    RM_OBJ_MB_KILL_BIG_SHIPS = 0x17,             // "mb_kill_big_ships"
    RM_OBJ_MB_DONT_KILL_SHIPS = 0x18,            // "mb_dont_kill_ships"
};

class CRmObjective : public CRmParamText
{
public:
    // The base part of the derived constructors.
    CRmObjective() = default;

    // A new member copy; null when new fails.
    virtual CRmObjective* Clone() const;
    virtual int GetType() const;
    // An NNOBJ_TEXT mission objective whose Type is m_ObjectiveType and whose text is Build
    // with machine as the text-parameter source (null without a machine).
    virtual CMissionObjective* CreateMissionObjective(CMissionObject* inMission,
                                                      CRmRuntimeMachine* machine);
    // No position.
    virtual bool GetPosition(Vector* out);
    // Nothing.
    virtual void SetPosition(Vector inPosition);
    // No system.
    virtual bool GetSystemID(unsigned int* out);

    void SetObjectiveType(int value) { m_ObjectiveType = value; }

private:
    // The mission objective's Type (pub::Player::MissionObjective, 0x3a by default).
    int m_ObjectiveType = 0x3a;
public:
    int Key = 0;                    // the CRmObjectiveMap key (AddObjective writes it)
private:
    // Never read: the base SetPosition ignores its argument and CRmObjectiveNavMarker keeps
    // its own m_MarkerPosition; only the copies carry it along.
    Vector m_Position = {};
    // The original has a byte here that the constructors zero and the Clones copy; nothing
    // reads it.
};

// ---------------------------------------------------------------------------------------
// Objective with a nav marker (GetType 2). Build appends the marker (system, value, position
// as a FmtStr::NavMarker) to the text. Neither constructor writes the marker.
// ---------------------------------------------------------------------------------------
class CRmObjectiveNavMarker : public CRmObjective
{
public:
    // The CRmObjective defaults.
    CRmObjectiveNavMarker() = default;
    // The defaults, then StrID and the parameters of source.
    explicit CRmObjectiveNavMarker(CRmParamText const* source);

    // CRmParamText::Build, and when the text was rebuilt the marker appended after
    // EndMadLib.
    FmtStr* Build(IRmTextParamSource* source) override;
    // A new member copy.
    CRmObjective* Clone() const override;
    int GetType() const override;
    bool GetPosition(Vector* out) override;
    void SetPosition(Vector inPosition) override;
    bool GetSystemID(unsigned int* out) override;
    // The three marker fields.
    virtual void SetMarker(unsigned int inSystemID, int inValue, Vector inPosition);

protected:
    // The original's constructors leave the marker unset; here it starts at 0.
    unsigned int m_MarkerSystemID = 0;    // NavMarker SystemID
    int m_MarkerValue = 0;                // NavMarker Field04 (0x44d from the generator)
    Vector m_MarkerPosition = {};         // NavMarker Position
};

// ---------------------------------------------------------------------------------------
// Objective that marks objects for the players (GetType 3).
// ---------------------------------------------------------------------------------------
struct CContentPlayerState;         // ContentPlayerState.h
class CRmRecordList;                // RandomMissionMachine.h

class CRmObjectiveTargets : public CRmObjectiveNavMarker
{
public:
    // As CRmObjectiveNavMarker's. The original leaves m_Players unset; here it starts null.
    explicit CRmObjectiveTargets(CRmParamText const* source);
    // Every id unmarked for every player of m_Players.
    ~CRmObjectiveTargets() override;

    // CRmParamText's Build (no nav marker), not CRmObjectiveNavMarker's.
    FmtStr* Build(IRmTextParamSource* source) override
    {
        return CRmParamText::Build(source);
    }
    // A new member copy.
    CRmObjective* Clone() const override;
    int GetType() const override;
    // The marker (value 0), inPlayers kept, the text reset; the old ids unmarked for
    // inPlayers, the new ids marked.
    virtual void SetTargets(std::vector<unsigned int> const* inIDs,
                            std::vector<CContentPlayerState*>* inPlayers, unsigned int inSystemID,
                            Vector inPosition);
    // SetTargets with the ids of records' records that are alive (RM_RECORD_ALIVE) and have a
    // bit of mask in Flags.
    virtual void SetTargetRecords(CRmRecordList* records,
                                  std::vector<CContentPlayerState*>* inPlayers,
                                  unsigned int mask, unsigned int inSystemID, Vector inPosition);

    std::vector<unsigned int> const& GetIDs() const { return m_IDs; }

private:
    std::vector<unsigned int> m_IDs;     // marked objects
    // The players the ids are marked for (the runtime machine's mission players).
    std::vector<CContentPlayerState*>* m_Players = nullptr;
};

// ---------------------------------------------------------------------------------------
// Countdown objective (GetType 4): the "return to the combat area" timer of the vignette
// machine, built there with m_ObjectiveType 0xda. No constructor or destructor of its own.
// ---------------------------------------------------------------------------------------
class CRmObjectiveCountdown : public CRmObjectiveNavMarker
{
public:
    // CRmObjective's Clone, not CRmObjectiveNavMarker's: a clone is a plain CRmObjective
    // (GetType 1).
    CRmObjective* Clone() const override
    {
        return CRmObjective::Clone();
    }
    // Built once; the marker only when the position is away from the origin, then
    // AppendInt(m_Seconds).
    FmtStr* Build(IRmTextParamSource* source) override;
    int GetType() const override;
    // The marker position, only when it is away from the origin.
    bool GetPosition(Vector* out) override;
    // The text reset; the marker only for a position away from the origin; m_Seconds always.
    virtual void SetCountdown(int inSeconds, unsigned int inSystemID, int inValue,
                              Vector inPosition);

private:
    // The seconds shown (AppendInt). The original leaves it unset at construction; here it
    // starts at 0.
    int m_Seconds = 0;
};
