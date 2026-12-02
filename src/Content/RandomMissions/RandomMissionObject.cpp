// The random mission object: CRandomMissionObject, the TU38 mission object that every random
// mission controller derives from (players, objectives, reputation, group changes and the state
// machine events).
//
// Declared in RandomMissionObject.h.
//
// Retail: Content.dll, TU47 (06f4a780-06f4ed80).

#include "RandomMissions/RandomMissionObject.h"

#include "RandomMissions/RandomMissionDB.h"

#include "RandomMissions/RandomMission.h"
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentSort.h"        // ContentSort (VC6 std::sort, FUN_06f4a9f0's tail)
#include "Core/ContentStageNames.h"
#include "NPCs/Cargo.h"              // PickFactionShipLineArch (TU44)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53)
#include "Encounters/EncounterParams.h"    // EncounterShip
#include "Encounters/Formations.h"         // SetMatrixIdentity
#include "NPCs/FactionProps.h"
#include "Missions/MissionObjList.h"     // CreateObjListDirective, CObjListGotoShip (TU40)
#include "NPCs/NpcNames.h"           // NpcNameRequest / BuildNpcName (TU42)
#include "NPCs/NpcShip.h"            // CContentNpcShipParams (TU43)
#include "NPCs/NpcArchetypes.h"           // NpcShipArch
#include "Missions/ObjListDirective.h"
#include "Encounters/RandomEncounters.h"   // TU31 classes
#include "Core/ContentRef.h"          // RefHandle (FUN_06f28e10 holders)
#include "SpaceSupport/SpacePaths.h"         // BuildNNPath (FUN_06f5ea40)
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/Csys.h"        // Transform, Matrix (pub::SpaceObj::GetEmptyPos / GetLocation)
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::IsPosEmpty / GetEmptyPos
#include "Resources/StringIDs.h"
#include "Port/BitCast.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string.h>

// ---------------------------------------------------------------------------------------
// TU47 -- the random mission object base (CRandomMissionObject, RandomMissionObject.h).
// ---------------------------------------------------------------------------------------

namespace
{
    // DAT_06fd0c8c: live random mission objects. Retail never reads it.
    int g_RmMissionObjectCount = 0;

    // .rdata DAT_06fb5810 (1.0f): a position counts as set when one axis squared exceeds it.
    float const RM_POSITION_AXIS_SQ = 1.0f;
    // .rdata DAT_06fb8570 (1.0e6f): squared reach of the first path objective (1000 units).
    double const RM_PATH_REACH_SQ = 1000000.0;
    // .rdata DAT_06fbb23c (0.25f): +0x14 of the victory / failure music.
    float const RM_MUSIC_FADE = 0.25f;

    // The axis tests of FUN_06f4b870 and FUN_06f4b9e0: any axis whose square is not
    // <= 1.0f (unordered included) makes the position usable.
    bool RmHasPosition(Vector const& position)
    {
        return !(position.x * position.x <= RM_POSITION_AXIS_SQ) ||
               !(position.y * position.y <= RM_POSITION_AXIS_SQ) ||
               !(position.z * position.z <= RM_POSITION_AXIS_SQ);
    }

    // FUN_06f4d200: (rand() * Range) / 32768 as a signed shift.
    int RmRandomBelow(int range)
    {
        int const product = rand() * range;
        return (product + ((product >> 31) & 0x7fff)) >> 15;
    }

    // The music local of FUN_06f4c6f0 / FUN_06f4c9c0.
    pub::Audio::Tryptich RmMissionMusic(char const* nickname)
    {
        pub::Audio::Tryptich music;
        music.spaceMusic = 0;
        music.dangerMusic = 0;
        music.battleMusic = 0;
        music.overrideMusic = pub::GetNicknameID(nickname);
        music.playOnce = 1;
        music.fadeBits = BitCast<unsigned int>(RM_MUSIC_FADE);
        return music;
    }
}

// FUN_06f4b0d0. The TU38 base is FUN_06f0e3e0, the group ctor takes DAT_06fcf254. SetPlayer
// (slot 18) and the TU38 GetOrCreatePlayer (slot 2, FUN_06f1b6d0) are called directly, not
// virtually.
CRandomMissionObject::CRandomMissionObject(unsigned int const* inControllerID,
                                           CRandomMissionData* inData)
    : CMissionObject(inControllerID, inData)
    , CStateMachineGroup(g_MessageRouter)
    , m_Data(inData)
{
    m_MissionOffer = m_Data->m_Description;
    m_HeartbeatInterval = 1.0f;
    pub::Controller::SetHeartbeatInterval(m_ControllerID, 1.0f);
    CRandomMissionObject::SetPlayer(m_Data->m_PlayerID);
    ++g_RmMissionObjectCount;
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CMissionPlayer* record = CMissionObject::GetOrCreatePlayer(m_PlayerStates[index]->m_PlayerID);
        if (record->GetForceResendObjectives())
            record->SetForceResendObjectives(false);
        record->SendPlaceholderObjective();
    }
    {
        // The empty FmtStr is destroyed before the second message.
        FmtStr empty;
        pub::Player::DisplayMissionMessage(m_Data->m_PlayerID, empty,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    pub::Player::DisplayMissionMessage(m_Data->m_PlayerID, m_MissionOffer, MISSION_MSG_HISTORY,
                                       true);
}

// FUN_06f4b460. Retail order: +0x224, +0x20c, +0x1fc, the parms holder +0x1f8 (FUN_06fa0330
// inlined), +0x1e4, the group, the TU38 base (FUN_06f0ed00) -- the port's reverse
// declaration order.
CRandomMissionObject::~CRandomMissionObject()
{
    --g_RmMissionObjectCount;
}

// LAB_06f4b650. No null test on the record.
CMissionPlayer* CRandomMissionObject::GetOrCreatePlayer(unsigned int inPlayerID)
{
    CMissionPlayer* record = CMissionObject::GetOrCreatePlayer(inPlayerID);
    if (record->GetForceResendObjectives())
        record->SetForceResendObjectives(false);
    return record;
}

// FUN_06f4c3b0. The TU38 base body is FUN_06f1ca50. No null tests on the group
// (FUN_06f481c0) or on the member states.
void CRandomMissionObject::SetPlayer(unsigned int inPlayerID)
{
    m_PlayerStateMap.clear();
    m_PlayerStates.clear();
    CMissionObject::SetPlayer(inPlayerID);
    if (inPlayerID == 0)
    {
        m_PlayerID = 0;
        m_PlayerState = nullptr;
        return;
    }
    std::vector<unsigned int> members;
    m_PlayerState->GetGroupMembers(&members);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentPlayerState* state = FindContentPlayerState(members[index]);
        m_PlayerStateMap.insert(
            std::map<unsigned int, CContentPlayerState*>::value_type(members[index], state));
        m_PlayerStates.push_back(state);
        std::wstring name;
        state->GetName(&name);
        AddPlayerName(name);
    }
}

// Inlined twice in retail (in SetPlayer and in FUN_06f4cb76's range). The count grows only
// while fewer than 8 names are listed; the second lookup (FUN_06f4daa0) is retail's.
void CRandomMissionObject::AddPlayerName(std::wstring const& name)
{
    if (std::find(m_PlayerNames.begin(), m_PlayerNames.end(), name) != m_PlayerNames.end())
        return;
    if (m_PlayerNames.size() < 8)
        ++m_PlayerCount;
    if (std::find(m_PlayerNames.begin(), m_PlayerNames.end(), name) == m_PlayerNames.end())
        m_PlayerNames.insert(m_PlayerNames.end(), name);
}

// LAB_06f4b680. The TU38 body is reached from OnStateEvent.
void CRandomMissionObject::HandleMissionMessage(pub::Controller::Message messageID,
                                                void const* messageParms)
{
    // SMControllerEvent (common_net.h, Common.dll's export) keeps the message id as a plain int
    // in its +0x08 field (named ControllerId there); the readers in OnStateEvent cast it back.
    CSMControllerEvent event((int)messageID, messageParms);
    Process(&event);
}

// FUN_06f4c9c0; the TU38 body is FUN_06f0fda0. No flag reset here (unlike FailMission).
void CRandomMissionObject::OnMissionSucceed()
{
    pub::Audio::Tryptich const music = RmMissionMusic("music_victory");
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CContentPlayerState* state = m_PlayerStates[index];
        state->CountRandomMissionCompleted(m_MissionType);
        if (state->m_ShipObject != nullptr)
            pub::Audio::SetMusic(state->m_PlayerID, music);
    }
    unsigned int const group = (unsigned int)m_Data->m_OfferGroup;
    float const rate = GetFactionEventRate(group, 1);
    ChangeGroupReputationAlways(group, rate);
    CMissionObject::OnMissionSucceed();
}

// LAB_06f4b6c0.
std::vector<CContentPlayerState*>* CRandomMissionObject::GetPlayerStates()
{
    return &m_PlayerStates;
}

// LAB_06f4b6d0.
std::map<unsigned int, CContentPlayerState*>* CRandomMissionObject::GetPlayerStateMap()
{
    return &m_PlayerStateMap;
}

// LAB_06f4b7b0. A single listed name leaves *bChanged as it is. Objectives.Add is
// FUN_06f1cc40 (no null test).
bool CRandomMissionObject::UpdatePlayerCountObjective(CMissionPlayer* player, bool* changed)
{
    if (m_PlayerNames.size() == 1)
        return *changed;
    std::list<CMissionObjective*>& list = player->m_Objectives.m_Objectives;
    std::list<CMissionObjective*>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        if ((*it)->GetType() == NNOBJ_TYPE8)
            break;
    }
    if (it != list.end())
    {
        CNNObjectiveType8* existing = static_cast<CNNObjectiveType8*>(*it);
        if (m_PlayerCount <= 0 || existing->m_Value == (unsigned int)(m_PlayerCount - 1))
            return *changed;

        existing->m_Value = (unsigned int)(m_PlayerCount - 1);
        existing->m_Objective.type |= 0x50;
        existing->BuildDescription();
        *changed = true;
        return *changed;
    }
    CNNObjectiveType8* created = static_cast<CNNObjectiveType8*>(player->m_Objectives.Add(8, this));
    created->m_Objective.type = 0x58;
    created->m_Hidden = 0;
    created->m_IDs = 0x331a;
    created->m_Value = (unsigned int)(m_PlayerCount - 1);
    created->BuildDescription();
    *changed = true;
    return *changed;
}

// LAB_06f4bd00.
int CRandomMissionObject::DecrementPlayerCount()
{
    --m_PlayerCount;
    return m_PlayerCount;
}

// LAB_06f4bd10.
int CRandomMissionObject::IncrementPlayerCount()
{
    ++m_PlayerCount;
    return m_PlayerCount;
}

// LAB_06f4bd20.
int CRandomMissionObject::GetPlayerCount()
{
    return m_PlayerCount;
}

// FUN_06f4c6f0. Reason 1 is an abort. ClearObjectives is FUN_06f1b3d0.
void CRandomMissionObject::FailMission(int reason)
{
    pub::Audio::Tryptich const music = RmMissionMusic("music_failure");
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CContentPlayerState* state = m_PlayerStates[index];
        state->SetFlags(0);
        if (reason == 1)
            state->CountRandomMissionAborted(m_MissionType);
        else
            state->CountRandomMissionFailed(m_MissionType);
        if (state->m_ShipObject != nullptr)
            pub::Audio::SetMusic(state->m_PlayerID, music);
    }
    unsigned int const group = (unsigned int)m_Data->m_OfferGroup;
    float const rate = GetFactionEventRate(group, reason == 1 ? 3 : 2);
    ChangeGroupReputation(group, rate, reason != 1);
    ClearObjectives();
    EndMission();
    CContentPlayerState* owner = FindContentPlayerState(m_PlayerID);
    if (owner != nullptr && owner->GetLiveMission() == m_ControllerID)
        owner->EndLiveMission(m_ControllerID, VNPC_MISSION_FAILED, true);
}

// FUN_06f4c830. Retail erases the map's find result without an end test (FUN_06f20e00); the
// port erases by key. Retail does not test the state before the count / EndLiveMission calls;
// the port returns for a missing state.
void CRandomMissionObject::RemoveMissionPlayer(unsigned int inPlayerID, int reason)
{
    unsigned int const group = (unsigned int)m_Data->m_OfferGroup;
    float const rate = GetFactionEventRate(group, reason == 1 ? 3 : 2);
    ChangePlayerReputation(inPlayerID, group, rate, false, true);
    RemovePlayerByID(inPlayerID);
    m_PlayerStateMap.erase(inPlayerID);
    m_PlayerStates.clear();
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        m_PlayerStates.push_back(it->second);
    if (!m_PlayerStateMap.empty())
        CMissionObject::SetPlayer(m_PlayerStateMap.begin()->first);
    else
        CMissionObject::SetPlayer(0);
    // Retail tests the state only around SetFlags and uses it untested below (06f4c830); the
    // port returns when the player has no state.
    CContentPlayerState* state = FindContentPlayerState(inPlayerID);
    if (state == nullptr)
        return;
    state->SetFlags(0);
    if (reason == 1)
    {
        state->CountRandomMissionAborted(m_MissionType);
        state->EndLiveMission(m_ControllerID, VNPC_MISSION_ABORTED, false);
        return;
    }
    if (reason == 0xe)
        return;
    state->CountRandomMissionFailed(m_MissionType);
    state->EndLiveMission(m_ControllerID, VNPC_MISSION_FAILED, false);
}

// FUN_06f4b6e0.
void CRandomMissionObject::RefreshAllObjectives()
{
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
        RefreshObjectives(m_PlayerStates[index]->m_PlayerID);
}

// LAB_06f4b720. SendObjectives is FUN_06f1d110.
void CRandomMissionObject::RefreshObjectives(unsigned int inPlayerID)
{
    CMissionPlayer* record = GetOrCreatePlayer(inPlayerID);
    if (record == nullptr)
        return;
    bool pathChanged = false;
    bool dockedChanged = false;
    bool countChanged = false;
    UpdatePathObjectives(record, &pathChanged);
    UpdateDockedObjective(record, &dockedChanged);
    if (!pub::SinglePlayer())
        UpdatePlayerCountObjective(record, &countChanged);
    if (dockedChanged || pathChanged || countChanged)
        record->SendObjectives();
}

// LAB_06f4b870: the "docked" objective (ids 0x3319) is shown while the player has no ship.
// CreateMissionObjective is FUN_06f19cd0 (no null test).
bool CRandomMissionObject::UpdateDockedObjective(CMissionPlayer* player, bool* changed)
{
    *changed = false;
    CMissionObjective* front = player->m_Objectives.GetFront();
    if (player->m_PlayerState->m_ShipObject == nullptr)
    {
        if (front != nullptr && front->m_IDs == 0x3319)
            return *changed;
        CContentPlayerState* state = FindContentPlayerState(player->m_PlayerID);
        if (state == nullptr)
            return false;
        Vector position;
        state->GetPosition(&position);
        if (!RmHasPosition(position))
            return false;
        CMissionObjective* created = nullptr;
        CreateMissionObjective(NNOBJ_NAVMARKER, this, &created);
        created->m_Hidden = 0;
        created->m_IDs = 0x3319;
        created->m_Objective.type = 0x10;
        CNNObjectiveNavMarker* marker = static_cast<CNNObjectiveNavMarker*>(created);
        marker->m_Marker.systemID = state->GetSystemID();
        marker->m_Marker.field04 = 0;
        marker->m_Marker.position = position;
        player->m_Objectives.m_Objectives.push_front(created);
        *changed = true;
        return *changed;
    }
    if (front != nullptr && front->m_IDs == 0x3319)
    {
        player->m_Objectives.PopFront();
        *changed = true;
    }
    return *changed;
}

// FUN_06f4b9e0. In a trade lane (FUN_06f57710), once per trip, a first type 5 objective
// within 1000 units is popped; otherwise the path is rebuilt towards the next jump of the
// route (FUN_06f29c10, FUN_06f2a190). The early returns that leave *bChanged unset are
// retail's.
bool CRandomMissionObject::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    unsigned int const targetSystem = (unsigned int)GetTargetSystemID();
    if (targetSystem == 0)
    {
        *changed = false;
        return false;
    }
    CContentPlayerState* state = FindContentPlayerState(player->m_PlayerID);
    if (state == nullptr)
        return false;
    Vector position;
    state->GetPosition(&position);
    if (!RmHasPosition(position))
        return false;
    MissionObjectiveList* list = &player->m_Objectives;
    CSystemInfo* system = state->GetSystemRecord();
    if (system == nullptr || system->m_SystemID == targetSystem)
    {
        *changed = false;
        return false;
    }
    CContentPlayerShip* ship = state->m_ShipObject;
    if (ship != nullptr && ship->IsInTradeLane())
    {
        if (player->m_TradelanePathChecked != 0)
            return *changed;
        player->m_TradelanePathChecked = 1;
        if (list->m_Objectives.empty())
            return *changed;
        CMissionObjective* front = list->GetFront();
        if (front->GetType() != NNOBJ_TYPE5)
            return *changed;
        Vector now;
        state->GetPosition(&now);
        CNNObjectiveType5 const* leg = static_cast<CNNObjectiveType5 const*>(front);
        Vector const legPoint = leg->m_Marker.position;
        // FUN_06eb7810: each difference is stored as a float; the sum y*y + z*z + x*x stays
        // on the x87 stack. Unordered keeps the objective.
        float const deltaX = now.x - legPoint.x;
        float const deltaY = now.y - legPoint.y;
        float const deltaZ = now.z - legPoint.z;
        double const distanceSq = (double)deltaY * deltaY +
                                  (double)deltaZ * deltaZ +
                                  (double)deltaX * deltaX;
        if (!(distanceSq <= RM_PATH_REACH_SQ))
            return *changed;
        list->PopFront();
        *changed = true;
        return true;
    }
    player->m_TradelanePathChecked = 0;
    unsigned int const jumpObject =
        GetNextHopConnectionObject(system->m_SystemID, targetSystem, GetJumpPreference());
    // Retail's stack slot keeps whatever it held when FUN_06f2a190 finds no connection.
    Vector jumpPosition = {0.0f, 0.0f, 0.0f};
    GetConnectionPosition(system->m_SystemID, jumpObject, &jumpPosition);
    std::list<NNPathLeg> legs;
    // BuildNNPath is FUN_06f5ea40; its result is not read.
    float const noRange = 0.0f;
    BuildNNPath(system, &position, &jumpPosition, &legs, 0x19, &noRange, 1);
    *changed = BuildPathObjectives(system, &legs, list, 0x330e + RmRandomBelow(5), IDS_BLANK, IDS_OBJECTIVE_DOCK_JUMPGATE,
                                    jumpObject, 0x5a, 9, 0x1a, nullptr);
    return *changed;
}

// LAB_06f4cd50. ApplyFactionReputationChange is FUN_06f50c50.
void CRandomMissionObject::ChangePlayerReputation(unsigned int inPlayerID, unsigned int group,
                                                  float delta, bool force, bool empathy)
{
    if (!force && HasReputationEntry(inPlayerID, group))
        return;
    std::wstring name;
    pub::Player::GetName(inPlayerID, name);
    // The pair lives to the end of the function; the insert takes a converted
    // pair<const wstring, uint> copy that dies right after the insert (FUN_06f4d7c0).
    std::pair<std::wstring, unsigned int> const entry(name, group);
    m_ReputationChanges.insert(std::multimap<std::wstring, unsigned int>::value_type(entry));
    // Retail reads the result into the bForce argument slot.
    int reputation = 0;
    pub::Player::GetRep(inPlayerID, reputation);
    ApplyFactionReputationChange(reputation, delta, group, empathy);
}

// LAB_06f4cf50.
void CRandomMissionObject::ChangePlayerReputationAlways(unsigned int inPlayerID, unsigned int group,
                                                        float delta)
{
    int reputation = 0;
    pub::Player::GetRep(inPlayerID, reputation);
    ApplyFactionReputationChange(reputation, delta, group, true);
}

// FUN_06f4cf80.
void CRandomMissionObject::ChangeGroupReputation(unsigned int group, float delta, bool empathy)
{
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        ChangePlayerReputation(it->first, group, delta, false, empathy);
}

// FUN_06f4d010.
void CRandomMissionObject::ChangeGroupReputationAlways(unsigned int group, float delta)
{
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        ChangePlayerReputationAlways(it->first, group, delta);
}

// FUN_06f4d090. Retail quirk: the walk from the name's first entry runs to the END of the
// multimap, not of the name's range: any entry from there on with value Group answers true.
bool CRandomMissionObject::HasReputationEntry(unsigned int inPlayerID, unsigned int group)
{
    std::wstring name;
    pub::Player::GetName(inPlayerID, name);
    std::multimap<std::wstring, unsigned int>::iterator it = m_ReputationChanges.lower_bound(name);
    if (it != m_ReputationChanges.end() && name < it->first)
        it = m_ReputationChanges.end();
    for (; it != m_ReputationChanges.end(); ++it)
    {
        if (it->second == group)
            return true;
    }
    return false;
}

// FUN_06f4be60. pub::GetSystem writes into the argument slot, so a failed lookup compares
// equal to SystemId.
void CRandomMissionObject::UpdatePlayerSystemFlags(unsigned int inPlayerID, unsigned int systemID)
{
    std::map<unsigned int, CContentPlayerState*>::iterator entry = m_PlayerStateMap.find(inPlayerID);
    if (entry == m_PlayerStateMap.end())
        return;
    CContentPlayerState* state = entry->second;
    if (systemID == m_Data->m_DestSys)
    {
        if (state->m_ShipObject != nullptr)
            state->SetFlags(state->GetFlags() | PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM);
        return;
    }
    unsigned int offerSystem = systemID;
    pub::GetSystem(offerSystem, m_Data->m_OfferBase);
    if (systemID == offerSystem)
    {
        if (state->m_ShipObject != nullptr)
            state->SetFlags(state->GetFlags() | PLAYER_FLAG_MISSION_AREA);
        return;
    }
    if (state->m_ShipObject != nullptr)
        state->SetFlags(state->GetFlags() &
                        ~(PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM));
}

// FUN_06f4bd30. No null test on the player state (FUN_06f49b00); JoinMission is FUN_06f48ba0.
void CRandomMissionObject::RejoinPlayer(unsigned int inPlayerID)
{
    CContentPlayerState* state = FindContentPlayerState(inPlayerID);
    if (m_PlayerID == inPlayerID)
        m_PlayerState = state;
    state->JoinMission(&m_ControllerID, state->m_PlayerID, false, 0);
    m_PlayerStateMap.insert(std::map<unsigned int, CContentPlayerState*>::value_type(inPlayerID, nullptr))
        .first->second = state;
    m_PlayerStates.clear();
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        m_PlayerStates.push_back(FindContentPlayerState(it->first));
    CMissionPlayer* record = FindPlayer(inPlayerID);
    if (record != nullptr)
    {
        record->m_PlayerState = state;
        RemovePlayer(record);
    }
}

// FUN_06f4c610: alone in his group, the player aborts the mission.
void CRandomMissionObject::OnPlayerLeftGroup(unsigned int const* inPlayerID)
{
    std::map<unsigned int, CContentPlayerState*>::iterator entry = m_PlayerStateMap.find(*inPlayerID);
    if (entry == m_PlayerStateMap.end())
        return;
    std::vector<unsigned int> members;
    entry->second->GetGroupMembers(&members);
    if (members.size() > 1)
        pub::Player::RemoveFromGroup(*inPlayerID);
    else
        FailMission(1);
}

// FUN_06f4caa0. Unlike the ctor, the two mission messages are not broadcast.
void CRandomMissionObject::AddGroupMember(unsigned int inPlayerID)
{
    if (m_PlayerStateMap.find(inPlayerID) != m_PlayerStateMap.end())
        return;
    if (m_PlayerStates.empty())
        return;
    if (!m_PlayerStates[0]->IsGroupMember(inPlayerID))
        return;
    CContentPlayerState* found = FindContentPlayerState(inPlayerID);
    std::map<unsigned int, CContentPlayerState*>::iterator entry =
        m_PlayerStateMap.insert(std::map<unsigned int, CContentPlayerState*>::value_type(inPlayerID, found))
            .first;
    CContentPlayerState* state = entry->second;
    m_PlayerStates.push_back(state);
    // The name local lives to the end of the function.
    std::wstring name;
    state->GetName(&name);
    AddPlayerName(name);
    state->JoinMission(&m_ControllerID, 0, false, 0);
    GetOrCreatePlayer(state->m_PlayerID)->SendPlaceholderObjective();
    unsigned int const target = state->m_PlayerID;
    {
        // The empty FmtStr dies before the second message.
        FmtStr empty;
        pub::Player::DisplayMissionMessage(target, empty, MISSION_MSG_PRUNE_HISTORY,
                                           false);
    }
    pub::Player::DisplayMissionMessage(target, m_MissionOffer, MISSION_MSG_HISTORY, false);
}

// FUN_06f4bf30. Only for the "any state" call (State < 0); every controller event (type 4) is
// answered true. Unordered ElapsedTime / m_FlagTime compares skip the flag update and keep
// adding frame time. The TU38 body is FUN_06f0f150.
bool CRandomMissionObject::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (m_PlayerStates.empty())
        return false;
    if (state >= 0)
        return false;
    using pub::Controller::Message;
    // A type 4 event's +0x08 int is the controller message id (see HandleMissionMessage); it is
    // read, and cast back to Message, only after the type test.
    CSMControllerEvent const* message = static_cast<CSMControllerEvent const*>(event);
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::SYSTEM_ENTER)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_ElapsedTime <= m_Data->m_FlagTime)
            UpdatePlayerSystemFlags(parms[2], parms[0]);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::SPACE_ENTER)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_PlayerStateMap.find(parms[1]) != m_PlayerStateMap.end())
        {
            GetOrCreatePlayer(parms[1])->ClearObjectives();
            RefreshObjectives(parms[1]);
        }
        if (m_ElapsedTime <= m_Data->m_FlagTime)
            UpdatePlayerSystemFlags(parms[1], parms[0]);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::HEARTBEAT)
    {
        bool count = false;
        if (pub::SinglePlayer() && m_PlayerState->m_ShipObject != nullptr)
            count = true;
        else if (!pub::SinglePlayer())
            count = true;
        if (count && m_ElapsedTime != -1.0f)
        {
            if (!(m_ElapsedTime >= m_Data->m_FlagTime))
            {
                m_ElapsedTime += *static_cast<float const*>(message->m_DataPtr);
            }
            else
            {
                m_ElapsedTime = -1.0f;
                for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
                    m_PlayerStates[index]->SetFlags(m_PlayerStates[index]->GetFlags() &
                                                 ~PLAYER_FLAG_MISSION_AREA);
            }
        }
        CMissionObject::HandleMissionMessage((Message)message->m_ControllerID,
                                             message->m_DataPtr);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::ABORT_MISSION)
    {
        OnPlayerLeftGroup(static_cast<unsigned int const*>(message->m_DataPtr));
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::OBJECT_DESTROYED)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_PlayerStateMap.find(parms[3]) == m_PlayerStateMap.end())
            return true;
        if (DecrementPlayerCount() > 0)
            return true;
        if (pub::SinglePlayer())
            FailMission(2);
        else
            FailMission(3);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::FORMATION_LEADER_CHANGED)
        return true;
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::PLAYER_LOAD)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_PlayerStateMap.find(parms[0]) == m_PlayerStateMap.end())
            return true;
        RejoinPlayer(parms[0]);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::GROUP_MEMBER_JOINED)
    {
        AddGroupMember(*static_cast<unsigned int const*>(message->m_DataPtr));
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::PLAYER_LOGOUT)
    {
        unsigned int const leaving = *static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_PlayerStateMap.find(leaving) != m_PlayerStateMap.end())
            RemoveMissionPlayer(leaving, 0xe);
        CMissionObject::HandleMissionMessage((Message)message->m_ControllerID,
                                             message->m_DataPtr);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)message->m_ControllerID == Message::GROUP_MEMBER_LEFT)
    {
        unsigned int const leaving = *static_cast<unsigned int const*>(message->m_DataPtr);
        if (m_PlayerStateMap.find(leaving) != m_PlayerStateMap.end())
            RemoveMissionPlayer(leaving, 1);
        CMissionObject::HandleMissionMessage((Message)message->m_ControllerID,
                                             message->m_DataPtr);
        return true;
    }
    if (event->GetEventType() == SMET_CONTROLLER)
    {
        CMissionObject::HandleMissionMessage((Message)message->m_ControllerID,
                                             message->m_DataPtr);
        return true;
    }
    return false;
}
