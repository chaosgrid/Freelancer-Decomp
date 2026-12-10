// The random-mission controller objects: CRandomMissionObject, the base of every random
// mission controller, and CDestroyMission, the "DestroyMission" controller.
//
// CRandomMissionObject has its bodies in RandomMissionObject.cpp; CDestroyMission is the
// controller that CreateInstance builds, with bodies in DestroyMission.cpp. A random mission
// object is a CMissionObject and a CStateMachineGroup. The class names are the port's.
//
// Retail: Content.dll.

#pragma once

#include "Missions/MissionObject.h"
#include "RandomMission.h"
#include "RandomMissionDB.h"
#include "Common/StateMachine.h"

#include <map>
#include <string>
#include <vector>

struct CContentPlayerState;
struct CRandomMissionData;
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// The random mission object base. Only CDestroyMission derives from it.
// ---------------------------------------------------------------------------------------
class CRandomMissionObject : public CMissionObject, public CStateMachineGroup
{
public:
    // inData is the controller's create parms (the CDestroyMission's mission data).
    CRandomMissionObject(unsigned int const* inControllerID, CRandomMissionData* inData);
    ~CRandomMissionObject() override;

    // ---- CMissionObject overrides ----
    // The base record with its force-resend flag cleared.
    CMissionPlayer* GetOrCreatePlayer(unsigned int inPlayerID) override;
    // Rebuilds the player map / vector from the new player's group.
    void SetPlayer(unsigned int inPlayerID) override;
    // The message goes to the state machine group as a CSMControllerEvent; the CMissionObject
    // body runs from OnStateEvent.
    void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;
    // EndMission keeps the CMissionObject body.
    // Victory music, completed statistics, reputation, then the CMissionObject body.
    void OnMissionSucceed() override;

    virtual std::vector<CContentPlayerState*>* GetPlayerStates();
    virtual std::map<unsigned int, CContentPlayerState*>* GetPlayerStateMap();
    // The NNOBJ_COUNT "other players" objective of player.
    virtual bool UpdatePlayerCountObjective(CMissionPlayer* player, bool* changed);
    // --, ++ and read m_PlayerCount.
    virtual int DecrementPlayerCount();
    virtual int IncrementPlayerCount();
    virtual int GetPlayerCount();
    // The mission failed (reason 1 = aborted).
    virtual void FailMission(int reason);
    // inPlayerID leaves the mission.
    virtual void RemoveMissionPlayer(unsigned int inPlayerID, int reason);
    // RefreshObjectives for every player.
    virtual void RefreshAllObjectives();
    // UpdatePathObjectives, UpdateDockedObjective and (multiplayer) UpdatePlayerCountObjective,
    // then resend.
    virtual void RefreshObjectives(unsigned int inPlayerID);
    // The "return to space" nav marker objective of a docked player.
    virtual bool UpdateDockedObjective(CMissionPlayer* player, bool* changed);
    // The path objectives to the mission's system (GetTargetSystemID).
    virtual bool UpdatePathObjectives(CMissionPlayer* player, bool* changed);
    // Reputation change towards group, once per player name and group unless force.
    virtual void ChangePlayerReputation(unsigned int inPlayerID, unsigned int group, float delta,
                                        bool force, bool empathy);
    // Reputation change with empathy, always.
    virtual void ChangePlayerReputationAlways(unsigned int inPlayerID, unsigned int group,
                                              float delta);
    // ChangePlayerReputation (force false) for every player of the map.
    virtual void ChangeGroupReputation(unsigned int group, float delta, bool empathy);
    // ChangePlayerReputationAlways for every player of the map.
    virtual void ChangeGroupReputationAlways(unsigned int group, float delta);

protected:
    // The "any state" handler of the controller messages. Called directly by the
    // CDestroyMission override with state -1.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // The mission flags of a mapped player for systemID.
    void UpdatePlayerSystemFlags(unsigned int inPlayerID, unsigned int systemID);
    // PLAYER_LOAD for a mapped player (rejoin).
    void RejoinPlayer(unsigned int inPlayerID);
    // ABORT_MISSION of a player.
    void OnPlayerLeftGroup(unsigned int const* inPlayerID);
    // GROUP_MEMBER_JOINED.
    void AddGroupMember(unsigned int inPlayerID);
    // An m_ReputationChanges entry at or after the player's name holds group.
    bool HasReputationEntry(unsigned int inPlayerID, unsigned int group);
    // The unique-name insert of SetPlayer and AddGroupMember: m_PlayerCount grows while fewer
    // than 8 names are listed. The name is the caller's local: the original frees it at the
    // end of each SetPlayer loop pass but only at the very end of AddGroupMember.
    void AddPlayerName(std::wstring const& name);

    // Player name -> group whose reputation ChangePlayerReputation already changed.
    std::multimap<std::wstring, unsigned int> m_ReputationChanges;
    // The controller's create parms, one reference.
    RmRef<CRandomMissionData> m_Data;
    // The player states of the map below, in key order (rebuilt on every change).
    std::vector<CContentPlayerState*> m_PlayerStates;
    // Player id -> player state.
    std::map<unsigned int, CContentPlayerState*> m_PlayerStateMap;
    // Players counted for the NNOBJ_COUNT objective (see AddPlayerName).
    int m_PlayerCount = 0;
    // The names seen.
    std::vector<std::wstring> m_PlayerNames;
    // Seconds since the start (OnStateEvent, HEARTBEAT); -1.0f once it reached the mission's
    // FlagTime (360.0f), after which the system flags are no longer updated.
    float m_ElapsedTime = 0.0f;
    // RmFailReason stored by the DestroyMission state machine.
    int m_FailReason = RM_FAIL_UNKNOWN_0;
};

// ---------------------------------------------------------------------------------------
// The "DestroyMission" controller.
// ---------------------------------------------------------------------------------------
// CDestroyMission's states.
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
    CDestroyMission(unsigned int const* inControllerID, CRandomMissionData* inData);
    ~CDestroyMission() override;

    // The first runtime machine's GetSystemID, else the system id of m_DestSystem.
    int GetTargetSystemID() override;
    // The jump preference of m_MissionData.
    int GetJumpPreference() override;
    // False, where the CMissionObject body answers true.
    bool FailOnPlayerDeath() override;
    // Shutdown of every running machine, then the CMissionObject body.
    void EndMission() override;
    // The mission reward set, then the CRandomMissionObject body.
    void OnMissionSucceed() override;
    // The reason text to the first player, then the CRandomMissionObject body.
    void FailMission(int reason) override;
    // The reason text to the player, then the CRandomMissionObject body.
    void RemoveMissionPlayer(unsigned int inPlayerID, int reason) override;
    // The resource id of a fail reason (0..14), else 1.
    virtual unsigned int GetReasonIDs(int reason);

protected:
    // The DestroyMissionState states and the "any state" messages.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // A runtime machine per offer of the mission, added to the group; the new handler ids go
    // to m_PendingMachines.
    void CreateRuntimeMachines();

    // One reference.
    RmRef<CRandomMissionData> m_MissionData;
    CSystemInfo* m_DestSystem = nullptr;                  // FindSystemInfo(&DestSys)
    // The owned objective list; its Owner starts 0.
    MissionOwnedObjectiveList m_Objectives;
    // The original has a byte here that RM_MSG_REFRESH_OBJECTIVES sets to 1; nothing reads it.
    std::vector<unsigned int> m_PendingMachines;          // ids not started yet
    std::vector<unsigned int> m_StartingMachines;         // ids sent RM_MSG_START_MACHINE
    std::vector<unsigned int> m_RunningMachines;          // ids that answered RM_MSG_MACHINE_STARTED
};
