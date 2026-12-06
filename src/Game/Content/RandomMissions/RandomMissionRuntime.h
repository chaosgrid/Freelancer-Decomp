// The random-mission runtime objects: the trigger state machines and the machine group, the
// parametrised texts and objectives, the message types and the name tables.
//
// TU57 holds the StateMachine / MessageHandler derivatives (triggers, machine group) that the
// TU61 runtime machine is built on; TU61 the parametrised texts and objectives, the message
// types and the three .data name tables TU61 and TU63 share. Bodies are in
// RandomMissionRuntime.cpp and RandomMissionTriggers.cpp.
//
// Retail: Content.dll, TU57 and TU61.

#pragma once

#include "RandomMissionDB.h"
#include "Common/INIReader.h"                 // Vector
#include "Common/StateMachine.h"

#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// .data name tables ({name, value} rows, RmNamedValue from RandomMissionDB.h).
// ---------------------------------------------------------------------------------------

// .data PTR_s_FSTRING_PARAM_NONE_06fce868, 15 rows: FSTRING_PARAM_NONE 0,
// OFFER_GROUP 1, HOSTILE_GROUP 2, BIG_SOLAR 3, OTHER_SOLAR 4, CRITICAL_LOOT 5,
// TARGET_FULL_NAME 6, REWARD_MONEY 7, FACTION_REWARD 8, FACTION_HIT 9,
// TIME_TO_RETURN_TO_BATTLE 10, MISSION_DIFFICULTY 11, OFFER_BASE 12, TARGET_ZONE 13,
// TARGET_SYSTEM 14. Readers: FUN_06f84540, FUN_06f99010.
extern RmNamedValue const g_RmTextParamNames[15];

// The text parameters (g_RmTextParamNames, the retail strings) the offers' GetTextParam fills
// into a FmtStr.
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

// .data PTR_DAT_06fce780, 17 rows: comm_sequence trigger names.
// Reader: FUN_06f98df0.
extern RmNamedValue const g_RmCommTriggerNames[17];

// .data PTR_DAT_06fce808, 12 rows: comm_sequence speaker/target names.
// Reader: FUN_06f98df0.
extern RmNamedValue const g_RmCommTargetNames[12];

// The comm sequence triggers (g_RmCommTriggerNames, VignetteParams.ini) the vignette machine
// passes to CRmOfferComponent::SendConversations. Names are the retail strings.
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

// The comm sequence speakers / targets (g_RmCommTargetNames, PTR_DAT_06fce808): 1..5 speak,
// 6..11 listen (CRmRuntimeMachine::ResolveLine). Names are the retail strings.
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
// TU61 state machine message types. The TU61 static initialisers LAB_06f842a0 ...
// LAB_06f84520 (one per global, in this order) each inline
// StateMachineMessage::GenerateUniqueMessageType(). Named after their senders and readers
// (DestroyMission LAB_06eef740, the sub-machines, the vignette machine FUN_06f8c460).
// ---------------------------------------------------------------------------------------
extern unsigned int const RM_MSG_START_MACHINE;       // DAT_06fd3bbc: DestroyMission -> a runtime machine
extern unsigned int const RM_MSG_MACHINE_STARTED;     // DAT_06fd3bb8: machine -> mission, now running
extern unsigned int const RM_MSG_MACHINE_SUCCEEDED;   // DAT_06fd3bb4: machine done, next one may start
extern unsigned int const RM_MSG_MACHINE_FAILED;      // DAT_06fd3bb0: machine failed (reason at +0x1c)
extern unsigned int const RM_MSG_REFRESH_OBJECTIVES;  // DAT_06fd3bac: mission +0x25c = 1, objectives refreshed
// DAT_06fd3ba8..ba0: ship machine -> runtime machine (CRmShipMessage {group, ship}): a ship
// destroyed; every member of its group destroyed; the group's last alive flagged member died.
extern unsigned int const RM_MSG_SHIP_DESTROYED;          // DAT_06fd3ba8
extern unsigned int const RM_MSG_GROUP_DESTROYED;         // DAT_06fd3ba4
extern unsigned int const RM_MSG_GROUP_TARGETS_DESTROYED;  // DAT_06fd3ba0
extern unsigned int const RM_MSG_SOLAR_DESTROYED;         // DAT_06fd3b9c: solar machine, CRmSolarMessage
// DAT_06fd3b98..b80: loot machine -> runtime machine (CRmLootMessage {loot, value}).
extern unsigned int const RM_MSG_CRITICAL_LOOT_SPAWNED;    // DAT_06fd3b98: SpawnLoot, a critical loot created
extern unsigned int const RM_MSG_LOOT_DESTROYED;          // DAT_06fd3b94: message 0x39 cause 1
extern unsigned int const RM_MSG_LOOT_PICKED_UP;           // DAT_06fd3b90: message 0x18, all units taken {loot, ship}
extern unsigned int const RM_MSG_CRITICAL_LOOT_GONE;       // DAT_06fd3b8c: no alive critical loot left
extern unsigned int const RM_MSG_LOOT_HOLDER_DOCKED;       // DAT_06fd3b88: message 0x27 (CRmLootPlayerMessage)
extern unsigned int const RM_MSG_LOOT_DROPPED;            // DAT_06fd3b84: reply to RM_MSG_DROP_LOOT {loot, ship}
extern unsigned int const RM_MSG_LOOT_LOST;               // DAT_06fd3b80: message 0x39 cause 0
extern unsigned int const RM_MSG_COUNTDOWN_TICK;          // DAT_06fd3b7c: vignette machine's 5 s "return to battle" tick
extern unsigned int const RM_MSG_SPAWN_GROUP;             // DAT_06fd3b78: CRmCookieMessage, a delayed group (serial)
extern unsigned int const RM_MSG_CONVERSATION;           // DAT_06fd3b74: CRmConversationMessage, to the GCS
extern unsigned int const RM_MSG_PLAYER_LEFT;             // DAT_06fd3b70: DestroyMission, controller message 9
extern unsigned int const RM_MSG_DROP_LOOT;               // DAT_06fd3b6c: vignette -> loot machine {loot, holder ship}

// =======================================================================================
// TU57 (RandomMissionTriggers.cpp): the trigger state machines and the machine group the
// TU61 runtime machine (FUN_06f89a00) is built on. Every user is in TU61
// (FUN_06f8beb0, FUN_06f8c460).
// =======================================================================================

struct CContentPlayerState;         // ContentPlayerState.h

// DAT_06fd3a18 (static init LAB_06f70fd0): the "trigger fired" message type.
extern unsigned int const RM_MSG_TRIGGER_FIRED;

// TU57 -- trigger fired (retail 0x28 bytes, vtable 06fbbde4: [0] FUN_06f86dc0, the deleting
// dtor shared by the TU61 messages, [1] clone FUN_06f71840). Built on the stack by
// CRmTrigger::Fire and sent to the trigger's owner.
class CRmTriggerFiredMessage : public CStateMachineMessage
{
public:
    CRmTriggerFiredMessage(unsigned int inCookie, bool inFinal, unsigned int inActivator);
    // FUN_06f71840: StateMachineMessage::operator new(0x28); a failed new returns null.
    CStateMachineMessage* Clone() const override;

    unsigned int m_Cookie;            // +0x1c the trigger's Cookie
    bool m_Final;                    // +0x20 the trigger will not fire again
    unsigned int m_Activator;         // +0x24 the trigger's Activator
};

// TU57 -- trigger (retail 0x40 bytes; vtable 06fbbda4, 11 slots: [0] scalar deleting dtor
// FUN_06f71720 (dtor FUN_06f713a0: ~MessageHandler, ~StateMachine), [1] process (import),
// [2] OnStateEvent LAB_06f71090, [3] handle_state_change (import), [4]..[10] below; MessageHandler
// side 06fbbdd0 ([0] LAB_06f71fa0 = this - 0x10 -> FUN_06f71720, [1]..[4] imports)).
// States: 0 idle, 1 armed (the subclass's condition, slot 6), 2 fired, 3 waiting to re-arm,
// 4 done. Slot 6 is purecall here: TU57's three subclasses and TU61's (06fbca40, 06fbca84)
// supply it.
// CRmTrigger's states (LAB_06f71090 dispatches them to slots 5..9).
enum RmTriggerState
{
    RM_TRIGGER_IDLE = 0,        // OnIdle: enter -> RM_TRIGGER_ARMED
    RM_TRIGGER_ARMED = 1,       // OnArmed: the subclass's condition -> RM_TRIGGER_FIRED
    RM_TRIGGER_FIRED = 2,       // OnFired: Fire, then RM_TRIGGER_DONE / RM_TRIGGER_REARM_WAIT /
                              // RM_TRIGGER_ARMED
    RM_TRIGGER_REARM_WAIT = 3,   // OnRearmWait: m_RearmDelay passed -> RM_TRIGGER_ARMED
    RM_TRIGGER_DONE = 4,        // OnDone
};

class CRmTrigger : public CStateMachineMessageHandler
{
public:
    // FUN_06f70ff0: MessageHandler(DAT_06fcf254) at +0x10.
    CRmTrigger(unsigned int inCookie, unsigned int inOwnerID, bool inOneShot,
               float inRearmDelay);

    // LAB_06f71090: State 0..4 -> slots 5..9 with (Event, State); always false.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    virtual void SetActivator(unsigned int inActivator);            // [4] FUN_06f71080
    virtual bool OnIdle(CSMEventData const* event, int const& state);    // [5] LAB_06f71100
    virtual bool OnArmed(CSMEventData const* event, int const& state) = 0; // [6] purecall
    virtual bool OnFired(CSMEventData const* event, int const& state);   // [7] LAB_06f71140
    virtual bool OnRearmWait(CSMEventData const* event, int const& state); // [8] FUN_06f711c0
    virtual bool OnDone(CSMEventData const* event, int const& state);    // [9] LAB_06f9a6f0
    virtual void Fire();                                            // [10] LAB_06f71240

private:
    unsigned int m_OwnerID;           // +0x1c handler id the fired message goes to
    unsigned int m_Activator = 0;     // +0x20 SetActivator (a ship id from the subclasses)
    bool m_OneShot;                  // +0x24 fired -> state 4 instead of re-arming
    float m_RearmDelay;               // +0x28 > 0: wait this long (state 3) before re-arming
    double m_LastFireTime;            // +0x30 the game time of the last Fire (only read after it)
    unsigned int m_Cookie;            // +0x38 echoed in the fired message
};

// TU57 -- fires when a player ship of System comes within Radius of Center (retail 0x58,
// vtable 06fbbdec, [6] = LAB_06f713f0; MessageHandler side 06fbbe18). ctor FUN_06f712e0.
class CRmProximityTrigger : public CRmTrigger
{
public:
    // FUN_06f712e0: the base inline with m_OneShot 1 and m_RearmDelay 1.0.
    CRmProximityTrigger(unsigned int inCookie, unsigned int inOwnerID, unsigned int inSystemID,
                        Vector const* inCenter, float inRadius,
                        std::vector<CContentPlayerState*> const* inPlayers);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    Vector m_Center;                  // +0x40
    float m_RadiusSq;                 // +0x4c
    unsigned int m_SystemID;          // +0x50
    std::vector<CContentPlayerState*> const* m_Players;  // +0x54 (the TU61 machine's list)
};

// TU57 -- fires Delay seconds after it is armed (retail 0x48, vtable 06fbbe2c, [6] =
// LAB_06f71560; MessageHandler side 06fbbe58). ctor FUN_06f714d0.
class CRmTimerTrigger : public CRmTrigger
{
public:
    // FUN_06f714d0: the base inline with m_OneShot 1 and m_RearmDelay 1.0.
    CRmTimerTrigger(unsigned int inCookie, unsigned int inOwnerID, float inDelay);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    float m_Delay;                    // +0x40
};

// TU57 -- fires once no player ship of System is within Radius of Center; the activator is
// the last such ship closer than 1e10 squared units (retail 0x58, vtable 06fbbe6c, [6] =
// LAB_06f71740; MessageHandler side 06fbbe98). ctor FUN_06f71660 (same layout as
// CRmProximityTrigger).
class CRmProximityLeaveTrigger : public CRmTrigger
{
public:
    // FUN_06f71660: as FUN_06f712e0.
    CRmProximityLeaveTrigger(unsigned int inCookie, unsigned int inOwnerID,
                             unsigned int inSystemID, Vector const* inCenter, float inRadius,
                             std::vector<CContentPlayerState*> const* inPlayers);
    bool OnArmed(CSMEventData const* event, int const& state) override;

private:
    Vector m_Center;                  // +0x40
    float m_RadiusSq;                 // +0x4c
    unsigned int m_SystemID;          // +0x50
    std::vector<CContentPlayerState*> const* m_Players;  // +0x54
};

// TU57 -- machine group (retail 0x54 bytes; vtable 06fbbec0: [0] scalar deleting dtor
// FUN_06f71900 (dtor FUN_06f71920), [1] process (import), [2] purecall, [3]
// handle_state_change LAB_06f71a30, [4]..[6] the StateMachineGroup add / remove imports;
// MessageHandler side 06fbbeac ([0] LAB_06f71fb0 = this - 0x10 -> FUN_06f71900)). Base of
// the TU61 runtime machine (ctor FUN_06f89a00). Member machines are kept by handler id:
// Machines live as long as the group, m_StateMachines only until the next state change.
class CRmMachineGroup : public CStateMachineGroup
{
public:
    // FUN_06f718b0.
    explicit CRmMachineGroup(IMessageRouter* inRouter);
    // FUN_06f71920: every id of Machines, then of m_StateMachines, goes to
    // remove_state_machine(unsigned) (front first); then ~StateMachineGroup.
    ~CRmMachineGroup() override;

    // FUN_06f71bd0: add_state_machine(Machine), then its handler id appended to m_StateMachines.
    void AddAndRecordStateMachine(CStateMachineMessageHandler* machine);
    // FUN_06f71da0: the same into Machines.
    void AddMachine(CStateMachineMessageHandler* machine);
    // FUN_06f71af0: remove_state_machine(Id); then Id is removed from m_StateMachines, or, when
    // it is not there, from Machines (FUN_06f71f70).
    void RemoveMachine(unsigned int id);

protected:
    // LAB_06f71a30: while a change is pending: slot 2 with an exit event (type 2), every
    // m_StateMachines id removed, the new state, slot 2 with an enter event (type 1).
    void HandleStateChange() override;

    std::vector<unsigned int> m_Machines;         // +0x34 (alloc byte) / +0x38..+0x40
    std::vector<unsigned int> m_StateMachines;    // +0x44 (alloc byte) / +0x48..+0x50
};

// ---------------------------------------------------------------------------------------
// TU61 messages with one dword after the StateMachineMessage (0x20 bytes). Every one of
// these classes shares the deleting dtor FUN_06f86dc0 (FUN_06f86ac0 resets the vptr to
// Content's copy of the StateMachineMessage table 06fb7730, then
// StateMachineMessage::operator delete); clone = operator new(0x20) (the exported
// StateMachineMessage::operator new), the exported copy ctor and the +0x1c copy.
// ---------------------------------------------------------------------------------------

// Vtable 06fbc81c: ctor FUN_06f86d90, clone FUN_06f86de0. Sent by a runtime machine when it
// fails; DestroyMission keeps the reason for slot 35.
class CRmMachineFailedMessage : public CStateMachineMessage
{
public:
    explicit CRmMachineFailedMessage(int inReason);
    CStateMachineMessage* Clone() const override;

    int m_Reason;                                     // +0x1c
};

// Vtable 06fbc824: ctor FUN_06f86e40, clone FUN_06f86e70. DestroyMission sends it to every
// running machine on controller message 9.
class CRmPlayerLeftMessage : public CStateMachineMessage
{
public:
    explicit CRmPlayerLeftMessage(unsigned int inPlayerID);
    CStateMachineMessage* Clone() const override;

    unsigned int m_PlayerID;                          // +0x1c
};

// ---------------------------------------------------------------------------------------
// TU61 -- text with parameters (retail 0x30 bytes, vtable 06fbc700):
//   [0] scalar deleting dtor FUN_06f86100 (dtor FUN_06f85550), [1] Parse FUN_06f84540,
//   [2] Build LAB_06f84740, [3] IsEmpty LAB_06f85430.
// Derived TU61 text classes (vtables 06fbc6d8 / 06fbc710 / 06fbc73c / 06fbc770) extend this
// four-slot head.
// ---------------------------------------------------------------------------------------
class IRmTextParamSource;           // RandomMissionOffer.h

struct CRmParamText
{
protected:
    FmtStr m_Text;                   // +0x04 built by slot 2
    int m_StrID;                      // +0x1c
    std::vector<int> m_Params;        // +0x20 (alloc byte) / +0x24..+0x2c g_RmTextParamNames values

public:
    CRmParamText();
    virtual ~CRmParamText();                                  // FUN_06f85550
    virtual void Parse(INIReader* reader, unsigned int index); // FUN_06f84540
    // Slot 2, LAB_06f84740: builds Text once (mad lib StrId, Source slot 0 per
    // parameter) and returns &Text.
    virtual FmtStr* Build(IRmTextParamSource* source);
    virtual bool IsEmpty() const;                             // LAB_06f85430

    int GetStrID() const { return m_StrID; }
    void SetStrID(int value) { m_StrID = value; }
    std::vector<int> const& GetParams() const { return m_Params; }
};

// ---------------------------------------------------------------------------------------
// TU61 -- objective text (retail 0x48 bytes, vtable 06fbc6d8): CRmParamText and six slots.
// The runtime machine keeps the objectives of its offer components (CRmObjectiveMap) in its
// +0x7c vector and turns each into a mission objective through slot 6. Derived vtables
// 06fbc710 (11 slots; ctors FUN_06f855f0 from a text, FUN_06f90a50) and, below it, 06fbc73c
// (13 slots, CRmObjectiveType3) and 06fbc770 (12 slots, CRmObjectiveType4).
// ---------------------------------------------------------------------------------------
class CMissionObject;               // MissionObject.h
class CMissionObjective;            // MissionObjective.h
class CRmRuntimeMachine;            // RandomMissionMachine.h

// The objective keys: CRmObjectiveText::Parse (FUN_06f99560) maps each VignetteParams.ini
// objective_text name to one; CRandomMissionGenerator::BuildObjectives (FUN_06f9dee0) files
// them in an offer component's CRmObjectiveMap, folding the pb_ / mb_ ship keys onto
// 6 / 7 / 8; the runtime machine adds and removes them by key.
enum RmObjectiveKey
{
    RM_OBJ_GUIDE_TO_PRE_BATTLE = 1,              // "guide_to_pre_battle"
    RM_OBJ_GUIDE_TO_MAIN_BATTLE = 2,             // "guide_to_main_battle"
    RM_OBJ_GUIDE_TO_MAIN_FROM_PRE = 3,            // "guide_to_main_from_pre" (shown as key 2)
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
    // The base part of the derived ctors (inlined in FUN_06f90a50 and FUN_06f855f0).
    CRmObjective() = default;

    // Slot 4, FUN_06f85440: new 0x48 member copy; null when new fails.
    virtual CRmObjective* Clone() const;
    // Slot 5, LAB_06ee9e10 (ICF): 1.
    virtual int GetType() const;
    // Slot 6, LAB_06f85590: a type 7 mission objective whose Type is m_ObjectiveType and whose
    // text is slot 2 built with Machine's text-parameter source (+0x54; null without a
    // machine).
    virtual CMissionObjective* CreateMissionObjective(CMissionObject* inMission,
                                                      CRmRuntimeMachine* machine);
    // Slot 7, LAB_06ea1470 (ICF): no position.
    virtual bool GetPosition(Vector* out);
    // Slot 8, LAB_06f85580: nothing.
    virtual void SetPosition(Vector inPosition);
    // Slot 9, LAB_06ea1470 (ICF): no system.
    virtual bool GetSystemID(unsigned int* out);

    void SetObjectiveType(int value) { m_ObjectiveType = value; }
    int GetKey() const { return m_Key; }
    void SetKey(int value) { m_Key = value; }

private:
    // +0x30: the mission objective's Type (pub::Player::MissionObjective, 0x3a by default).
    int m_ObjectiveType = 0x3a;
    int m_Key = 0;                    // +0x34 the CRmObjectiveMap key (FUN_06f8ade0 writes it)
    Vector m_Position = {};           // +0x38 TODO: reader (only the copies touch it)
    // +0x44: 0 from the ctors (06f85642, 06f85925, 06f90acd), copied by the Clones
    // (06f85511, 06f85860, 06f85b63); no other byte access at +0x44 in TU61.
    unsigned char Field_0x44 = 0;
};

// ---------------------------------------------------------------------------------------
// TU61 -- objective with a nav marker (retail 0x5c bytes, vtable 06fbc710; GetType 2). The
// marker (+0x48 system, +0x4c value, +0x50 position = FmtStr::NavMarker) is appended to the
// text by slot 2. Ctors FUN_06f855f0 (from a text) and FUN_06f90a50 (empty); neither writes
// the marker.
// ---------------------------------------------------------------------------------------
class CRmObjectiveType2 : public CRmObjective
{
public:
    // FUN_06f90a50: the CRmObjective defaults, vtable 06fbc710.
    CRmObjectiveType2() = default;
    // FUN_06f855f0: the defaults, then StrId and Params of Source.
    explicit CRmObjectiveType2(CRmParamText const* source);

    // Slot 2, LAB_06f860a0: CRmParamText::Build, and when the text was rebuilt the marker
    // appended after end_mad_lib.
    FmtStr* Build(IRmTextParamSource* source) override;
    // Slot 4, FUN_06f85790: new 0x5c member copy.
    CRmObjective* Clone() const override;
    // Slot 5, LAB_06ee9660 (ICF): 2.
    int GetType() const override;
    // Slot 7, LAB_06f86060.
    bool GetPosition(Vector* out) override;
    // Slot 8, LAB_06f86080.
    void SetPosition(Vector inPosition) override;
    // Slot 9, LAB_06f858b0.
    bool GetSystemID(unsigned int* out) override;
    // Slot 10, LAB_06f86030: the three marker fields.
    virtual void SetMarker(unsigned int inSystemID, int inValue, Vector inPosition);

protected:
    // +0x48..+0x5b: not written by the ctors (heap garbage in retail); the port starts at 0.
    unsigned int m_MarkerSystemID = 0;    // +0x48 NavMarker word 0
    int m_MarkerValue = 0;                // +0x4c NavMarker word 1 (0x44d from the generator)
    Vector m_MarkerPosition = {};         // +0x50 NavMarker words 2..4
};

// ---------------------------------------------------------------------------------------
// TU61 -- objective that marks objects for the players (retail 0x70 bytes, vtable 06fbc73c;
// GetType 3). ctor FUN_06f858c0 (from a text), dtor FUN_06f85f60 (deleting FUN_06f85c20).
// ---------------------------------------------------------------------------------------
struct CContentPlayerState;         // ContentPlayerState.h
class CRmRecordList;                // RandomMissionMachine.h

class CRmObjectiveType3 : public CRmObjectiveType2
{
public:
    // FUN_06f858c0: as CRmObjectiveType2's; +0x6c not written (the port starts it null).
    explicit CRmObjectiveType3(CRmParamText const* source);
    // FUN_06f85f60: every id unmarked for every player of Players.
    ~CRmObjectiveType3() override;

    // Slot 2 of 06fbc73c is CRmParamText's LAB_06f84740 (no nav marker), not
    // CRmObjectiveType2's 06f860a0.
    FmtStr* Build(IRmTextParamSource* source) override
    {
        return CRmParamText::Build(source);
    }
    // Slot 4, FUN_06f85aa0: new 0x70 member copy.
    CRmObjective* Clone() const override;
    // Slot 5, LAB_06f5e540 (ICF): 3.
    int GetType() const override;
    // Slot 11, LAB_06f85d90: the marker (value 0), InPlayers kept, the text reset; the old
    // ids unmarked for InPlayers, the new ids marked.
    virtual void SetTargets(std::vector<unsigned int> const* inIDs,
                            std::vector<CContentPlayerState*>* inPlayers, unsigned int inSystemID,
                            Vector inPosition);
    // Slot 12, LAB_06f85c40: slot 11 with the ids of Records' records that are
    // alive (State 2) and have a bit of Mask in Flags.
    virtual void SetTargetRecords(CRmRecordList* records,
                                  std::vector<CContentPlayerState*>* inPlayers,
                                  unsigned int mask, unsigned int inSystemID, Vector inPosition);

    std::vector<unsigned int> const& GetIDs() const { return m_IDs; }

private:
    std::vector<unsigned int> m_IDs;     // +0x5c (alloc byte) / +0x60..+0x68 marked objects
    // +0x6c: the players the ids are marked for (the runtime machine's mission players).
    std::vector<CContentPlayerState*>* m_Players = nullptr;
};

// ---------------------------------------------------------------------------------------
// TU61 -- countdown objective (retail 0x60 bytes, vtable 06fbc770, 12 slots; GetType 4): the
// "return to the combat area" timer of the vignette machine (built inline in FUN_06f8c460:
// operator new(0x60), FUN_06f90a50, m_ObjectiveType 0xda). No ctor or dtor of its own: slot 0
// is CRmParamText's deleting dtor FUN_06f86100.
// ---------------------------------------------------------------------------------------
class CRmObjectiveType4 : public CRmObjectiveType2
{
public:
    // Slot 4 of 06fbc770 is CRmObjective's FUN_06f85440 (not CRmObjectiveType2's 06f85790): a
    // clone is a plain 0x48 CRmObjective (GetType 1).
    CRmObjective* Clone() const override
    {
        return CRmObjective::Clone();
    }
    // Slot 2, LAB_06f86230: built once; the marker only when the position is away from the
    // origin, then append_int(Seconds).
    FmtStr* Build(IRmTextParamSource* source) override;
    // Slot 5, LAB_06f25080 (ICF): 4.
    int GetType() const override;
    // Slot 7, LAB_06f861c0: the marker position, only when it is away from the origin.
    bool GetPosition(Vector* out) override;
    // Slot 11, LAB_06f86120: the text reset; the marker only for a position away from the
    // origin; Seconds always.
    virtual void SetCountdown(int inSeconds, unsigned int inSystemID, int inValue,
                              Vector inPosition);

private:
    // +0x5c: the seconds shown (append_int). Not written by the construction (heap garbage in
    // retail); the port starts it at 0.
    int m_Seconds = 0;
};
