// The random-mission controller objects: CRandomMissionObject, the base of every random
// mission controller, and CDestroyMission, the "DestroyMission" controller.
//
// CRandomMissionObject (TU47) has its bodies in RandomMissionObject.cpp; CDestroyMission (TU27) is
// the controller that CreateInstance (FUN_06eeec50) builds, with bodies in DestroyMission.cpp.
// Retail layout: the TU38 mission object (0x1b0 bytes, CMissionObject) followed by a Common
// StateMachineGroup at +0x1b0 (its StateMachine vtable at +0x1b0, its MessageHandler vtable at
// +0x1c0, 0x34 bytes). The port expresses that as the second base class. Retail has no RTTI in
// Content.dll; the class names are the port's.
//
// Retail: Content.dll, TU47 and TU27.

#pragma once

#include "Missions/MissionObject.h"
#include "RandomMission.h"      // CRandomMissionData
#include "RandomMissionDB.h"    // RmRef
#include "Common/StateMachine.h"  // CStateMachineGroup

#include <map>
#include <string>
#include <vector>

struct CContentPlayerState;
struct CRandomMissionData;
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// TU47 -- random mission object base (retail 0x240 bytes). Ctor FUN_06f4b0d0, dtor
// FUN_06f4b460, deleting dtor FUN_06f4b300. Vtables: 06fbb288 (45 slots), StateMachine side
// 06fbb26c (slot 2 = FUN_06f4bf30), MessageHandler side 06fbb258. Only DestroyMission
// derives from it (its ctor is the only caller of 06f4b0d0).
// ---------------------------------------------------------------------------------------
class CRandomMissionObject : public CMissionObject, public CStateMachineGroup
{
public:
    // FUN_06f4b0d0: InData is the controller's create parms (the TU27 mission).
    CRandomMissionObject(unsigned int const* inControllerID, CRandomMissionData* inData);
    // FUN_06f4b460 (called by the deleting dtor FUN_06f4b300).
    ~CRandomMissionObject() override;

    // ---- TU38 slots this class replaces ----
    // Slot 2, LAB_06f4b650: the base record (FUN_06f1b6d0) with its force-resend flag cleared.
    CMissionPlayer* GetOrCreatePlayer(unsigned int inPlayerID) override;
    // Slot 18, FUN_06f4c3b0: rebuild the player map / vector from the new player's group.
    void SetPlayer(unsigned int inPlayerID) override;
    // Slot 21, LAB_06f4b680: the message goes to the state machine group as an
    // SMControllerEvent; the TU38 body runs from OnStateEvent.
    void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;
    // Slot 22 is 06f4cd40, a thunk to the TU38 body FUN_06f0fc40: no override.
    // Slot 23, FUN_06f4c9c0: victory music, completed statistics, reputation, then the TU38 body.
    void OnMissionSucceed() override;

    // ---- slots 29..44 ----
    // Slot 29, LAB_06f4b6c0: &+0x1fc.
    virtual std::vector<CContentPlayerState*>* GetPlayerStates();
    // Slot 30, LAB_06f4b6d0: &+0x20c.
    virtual std::map<unsigned int, CContentPlayerState*>* GetPlayerStateMap();
    // Slot 31, LAB_06f4b7b0: the type 8 "other players" objective of Player.
    virtual bool UpdatePlayerCountObjective(CMissionPlayer* player, bool* changed);
    // Slots 32..34, LAB_06f4bd00 / LAB_06f4bd10 / LAB_06f4bd20: --, ++ and read +0x220.
    virtual int DecrementPlayerCount();
    virtual int IncrementPlayerCount();
    virtual int GetPlayerCount();
    // Slot 35, FUN_06f4c6f0: the mission failed (Reason 1 = aborted).
    virtual void FailMission(int reason);
    // Slot 36, FUN_06f4c830: InPlayerId leaves the mission.
    virtual void RemoveMissionPlayer(unsigned int inPlayerID, int reason);
    // Slot 37, FUN_06f4b6e0: slot 38 for every player.
    virtual void RefreshAllObjectives();
    // Slot 38, LAB_06f4b720: slots 40, 39 and (multiplayer) 31, then resend.
    virtual void RefreshObjectives(unsigned int inPlayerID);
    // Slot 39, LAB_06f4b870: the type 2 "return to space" objective of a docked player.
    virtual bool UpdateDockedObjective(CMissionPlayer* player, bool* changed);
    // Slot 40, FUN_06f4b9e0: the path objectives to the mission's system (slot 8).
    virtual bool UpdatePathObjectives(CMissionPlayer* player, bool* changed);
    // Slot 41, LAB_06f4cd50: reputation change towards Group, once per player name and group
    // unless bForce.
    virtual void ChangePlayerReputation(unsigned int inPlayerID, unsigned int group, float delta,
                                        bool force, bool empathy);
    // Slot 42, LAB_06f4cf50: reputation change with empathy, always.
    virtual void ChangePlayerReputationAlways(unsigned int inPlayerID, unsigned int group,
                                              float delta);
    // Slot 43, FUN_06f4cf80: slot 41 (bForce false) for every player of the map.
    virtual void ChangeGroupReputation(unsigned int group, float delta, bool empathy);
    // Slot 44, FUN_06f4d010: slot 42 for every player of the map.
    virtual void ChangeGroupReputationAlways(unsigned int group, float delta);

protected:
    // StateMachine slot 2, FUN_06f4bf30: the "any state" handler of the controller messages.
    // Called directly by the DestroyMission override (06eef740) with State -1.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // FUN_06f4be60: the +0xd0 mission flags of a mapped player for SystemId.
    void UpdatePlayerSystemFlags(unsigned int inPlayerID, unsigned int systemID);
    // FUN_06f4bd30: message 5 for a mapped player (rejoin).
    void RejoinPlayer(unsigned int inPlayerID);
    // FUN_06f4c610: message 0x24 (group left).
    void OnPlayerLeftGroup(unsigned int const* inPlayerID);
    // FUN_06f4caa0: message 0xa (a group member joins).
    void AddGroupMember(unsigned int inPlayerID);
    // FUN_06f4d090: a +0x1e4 entry at or after the player's name holds Group.
    bool HasReputationEntry(unsigned int inPlayerID, unsigned int group);
    // The unique-name insert inlined in FUN_06f4c3b0 and FUN_06f4caa0: +0x220 grows while
    // fewer than 8 names are listed. The name (FUN_06f480e0) is the caller's local: retail
    // frees it at the end of each SetPlayer loop pass but only at the very end of
    // AddGroupMember.
    void AddPlayerName(std::wstring const& name);

    // +0x1e4 multimap (ctor FUN_06f4df60 with the multi flag 1): player name -> group whose
    // reputation slot 41 already changed.
    std::multimap<std::wstring, unsigned int> m_ReputationChanges;
    // +0x1f8: the controller's create parms, one reference in a holder (the holder dtor
    // FUN_06fa0330 runs after +0x1fc, inlined).
    RmRef<CRandomMissionData> m_Data;
    // +0x1fc: the player states of the map below, in key order (rebuilt on every change).
    std::vector<CContentPlayerState*> m_PlayerStates;
    // +0x20c map (ctor FUN_06f4dae0): player id -> player state.
    std::map<unsigned int, CContentPlayerState*> m_PlayerStateMap;
    // +0x220: players counted for the type 8 objective (see AddPlayerName).
    int m_PlayerCount = 0;
    // +0x224: the names seen (vector of wstring, elements destroyed by FUN_06f4eaf0).
    std::vector<std::wstring> m_PlayerNames;
    // +0x234: seconds since the start (OnStateEvent, message 0x20); -1.0f once it reached the
    // mission's +0x48 (360.0f), after which the +0xd0 system flags are no longer updated.
    // Ctor 0.
    float m_ElapsedTime = 0.0f;
    // +0x23c: RmFailReason stored by the DestroyMission state machine.
    int m_FailReason = RM_FAIL_UNKNOWN_0;
};

// ---------------------------------------------------------------------------------------
// TU27 -- the "DestroyMission" controller (retail 0x29c bytes). Ctor FUN_06eef3d0,
// dtor FUN_06eef550, deleting dtor FUN_06eef530. Vtables: 06fb7658 (46 slots; replaces 1, 8,
// 9, 12, 22, 23, 35, 36 and adds 45), StateMachine side 06fb7638 (slot 2 = LAB_06eef740),
// MessageHandler side 06fb7624.
// ---------------------------------------------------------------------------------------
// CDestroyMission's states (LAB_06eef740).
enum DestroyMissionState
{
    DM_STATE_BRIEF = 0,       // the title, then a 1.1 s timeout -> DM_STATE_LAUNCH
    DM_STATE_LAUNCH = 1,      // enter: create the runtime machines, start the first
    DM_STATE_RUNNING = 2,     // the machines run one after another
    DM_STATE_SUCCEEDED = 3,   // enter: OnMissionSucceed
    DM_STATE_FAILED = 4,      // enter: FailMission(m_FailReason)
};

class CDestroyMission : public CRandomMissionObject
{
public:
    // FUN_06eef3d0.
    CDestroyMission(unsigned int const* inControllerID, CRandomMissionData* inData);
    // FUN_06eef550.
    ~CDestroyMission() override;

    // Slot 8, LAB_06eef6e0: the first runtime machine's slot 8, else the system id of +0x244.
    int GetTargetSystemID() override;
    // Slot 9, LAB_06eef730: the jump preference of the mission (+0x240 +0x50).
    int GetJumpPreference() override;
    // Slot 12: LAB_06ea1480 (false) where the TU47 table has LAB_06ea1460 (true).
    bool FailOnPlayerDeath() override;
    // Slot 22, FUN_06ef0480: slot 7 of every +0x28c machine, then the TU38 body.
    void EndMission() override;
    // Slot 23, LAB_06ef0460: +0x10 = the mission reward, then the TU47 body.
    void OnMissionSucceed() override;
    // Slot 35, FUN_06ef02a0: the reason text to the first player, then the TU47 body.
    void FailMission(int reason) override;
    // Slot 36, FUN_06ef0390: the reason text to the player, then the TU47 body.
    void RemoveMissionPlayer(unsigned int inPlayerID, int reason) override;
    // Slot 45, LAB_06ef01d0: the resource id of a fail reason (0..14), else 1.
    virtual unsigned int GetReasonIDs(int reason);

protected:
    // StateMachine slot 2, LAB_06eef740: states 0 (brief), 1 (launch the runtime
    // machines), 2 (running), 3 (succeeded), 4 (failed) and the "any state" messages.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // FUN_06ef0100: a runtime machine per offer of the mission, added to the group; the new
    // handler ids go to +0x26c.
    void CreateRuntimeMachines();

    // +0x240: one reference in a holder (the holder dtor FUN_06fa0330 runs after the +0x248
    // list, inlined).
    RmRef<CRandomMissionData> m_MissionData;
    CSystemInfo* m_DestSystem = nullptr;                  // +0x244 FindSystemInfo(&DestSys)
    // +0x248: the owned objective list (FUN_06f1ca70, derived vptr 06fb478c); its Owner
    // (+0x258) starts 0.
    MissionOwnedObjectiveList m_Objectives;
    // +0x25c: set to 1 by message DAT_06fd3bac (LAB_06eef740, 06eef8af: StateMachine
    // subobject +0xac). Retail's ctor leaves it as heap garbage; the port starts it at 0.
    // No reader in TU27 (06eee000-06ef2100, the only code that knows this layout).
    unsigned char Field_0x25c = 0;
    std::vector<unsigned int> m_PendingMachines;          // +0x26c ids not started yet
    std::vector<unsigned int> m_StartingMachines;         // +0x27c ids sent DAT_06fd3bbc
    std::vector<unsigned int> m_RunningMachines;          // +0x28c ids that answered DAT_06fd3bb8
};
