// The mission object base class declared in MissionObject.h: message handling, the player
// slots, the objective updates, the label and object lookups, the jumpers and the random
// encounters.
//
// The mission player is in MissionPlayer.cpp, spawning in MissionObjectSpawn.cpp, the mission
// loader in MissionObjectLoad.cpp and the NN path in MissionNNPath.cpp. The objectives are in
// MissionObjective.cpp, the snapshot and save half of the class in MissionObjectSave.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "MissionObject.h"

// TU38 static IDs 06f0e000..06f0e1e0, then "default" 06f0e200.
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"

#include "Core/ContentInternal.h"    // ID_VALUE_MASK
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"             // CContentGuide (mission ship slot +0x68)
#include "SpaceSupport/DockQueues.h"         // RemoveFromFormation / FormFormation (TU53)
#include "Encounters/RandomEncounters.h"   // TU31 CRandEncParams / CRandEncPopulator
#include "Universe/SystemConnections.h"  // TU41 GetConnectionGotoSystem (FUN_06f2a240)
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Port/MsvcrtCompat.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"     // ObjectDestroyedMessage

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string.h>

// TU38 mission object base (see MissionObject.h).

// Helpers local to this file.
namespace
{
    // LAB_06f0e240.
    FixedString<0x30> MakePlayerLabel()
    {
        FixedString<0x30> label;
        label.data[0] = '\0';
        label = "Player";
        return label;
    }
} // namespace

// LAB_06f0e220: DAT_06fd06c4.
extern unsigned int const ID_LOCAL_OBJECTIVE = CreateID("LOCAL_OBJECTIVE");
// LAB_06f0e240: DAT_06fd0690.
extern FixedString<0x30> const PLAYER_LABEL = MakePlayerLabel();
// LAB_06f0e290: DAT_06fd068c.
extern unsigned int const ID_MISSION_RANDOM_ENCOUNTER = CreateID("Mission_Random_Encounter");

// FUN_06f683b0: GetType writes into the first argument's stack slot, hence the seeded Type.
bool __cdecl IsSpaceObjTypeSet(unsigned int objID, CSystemInfo* unused)
{
    (void)unused;
    unsigned int type = objID;
    if (pub::SpaceObj::GetType(objID, type) != 0)
        return false;
    return (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0;
}

// FUN_06f0e3e0. The heartbeat interval is 0x3d088889 (1/30 s).
CMissionObject::CMissionObject(unsigned int const* inControllerID, void const* parms)
    : m_ControllerID(*inControllerID)
    , m_PlayerState(nullptr)
    , m_PlayerID(0)
    , m_Reward(0)
    , m_HeartbeatInterval(0.0333333351f)
    , m_TriggerSavePending(0)
    , m_PendingDestroy(0)
    , m_JumpPending(0)
    , m_JumpTimer(-1.0f)
    , m_MissionType(7)
    , m_Destroyed(0)
    , m_ObjectiveResendTimer(0.0f)
    , Field_0x88(0)
    , m_JumpDelay(3)
{
    (void)parms;
    Field_0x38.Clear();
    pub::Controller::SetHeartbeatInterval(m_ControllerID, m_HeartbeatInterval);
}

// FUN_06f0e770 -> FUN_06f0ed00. The vtable is reset to 06fb85d8 first, so the slot calls below
// are this class's bodies; the members' destructors do the rest of the teardown.
CMissionObject::~CMissionObject()
{
    m_RandEncs.clear();
    while (!m_Players.empty() && m_Players.begin()->second != nullptr)
        CMissionObject::RemovePlayer(CMissionObject::FindPlayer(m_Players.begin()->second->GetPlayerID()));
    // A jumper out of every system (state not 0) is owned by nobody else.
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (it->npc == nullptr || it->state == JUMPER_IN_SYSTEM)
            continue;
        delete it->npc;
        it->npc = nullptr;
        it->state = JUMPER_IN_SYSTEM;
    }
}

// FUN_06f0f100. Slot 21 is vtbl +0x54.
void CMissionObject::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    if (m_Destroyed != 0)
        return;
    if (m_PendingDestroy == 0)
    {
        HandleMissionMessage(messageID, messageParms);
        if (m_PendingDestroy == 0)
            return;
    }
    pub::Controller::Destroy(m_ControllerID);
    m_Destroyed = 1;
}

// LAB_06ea1450.
int CMissionObject::Slot07() { return 0; }
int CMissionObject::GetTargetSystemID() { return 0; }
int CMissionObject::GetJumpPreference() { return 0; }
int CMissionObject::Slot10() { return 0; }

// Helpers local to this file.
namespace
{
    // The position triple of a NavMarker (+8..+0x13 of FmtStr::NavMarker).
    Vector GetMarkerPosition(FmtStr::NavMarker const& marker)
    {
        return marker.position;
    }

    // One axis of the slot 11 "leg unchanged" test against 1.0f (DAT_06fb5810) in x87
    // precision; only "<=" counts as close (unordered does not).
    bool IsAxisClose(float point, float marker)
    {
        double const delta = (double)point - (double)marker;
        return delta * delta <= 1.0;
    }
} // namespace

// The type 5 objective fields slot 11 writes: +0x38 reputation, +0x3c the connection's
// system, marker +0x40 the current system, +0x44 = 1, +0x48 the point.
void CNNObjectiveType5::FillPath(int repInstance, unsigned int gotoSystemID,
                                 unsigned int currentSystemID, Vector const& point)
{
    m_RepInstance = repInstance;
    m_SystemID = gotoSystemID;
    m_Marker.position = point;
    m_Marker.field04 = 1;
    m_Marker.systemID = currentSystemID;
}

// LAB_06f1b9f0. Ins is read after the erase. GotoSystemId is the far side of Target's
// connection (FUN_06f2a240) when Target is set and that succeeds. A kind 0 leg's first
// objective takes FirstType/FirstIds on the first leg, LegType/LegIds after; a leg of any
// other kind keeps the default objective.
bool CMissionObject::BuildPathObjectives(CSystemInfo* system, std::list<NNPathLeg>* legs,
                                         MissionObjectiveList* list, int firstIDs, int legIDs,
                                         int targetIDs, unsigned int targetObjectID, int firstType,
                                         int legType, int targetType,
                                         std::list<CMissionObjective*>::iterator const* where)
{
    std::list<CMissionObjective*>& nodes = list->GetMutableObjectives();
    std::list<CMissionObjective*>::iterator first = nodes.begin();
    for (; first != nodes.end(); ++first)
    {
        if ((*first)->GetType() == NNOBJ_TYPE5)
            break;
    }

    if (legs->size() == 0)
    {
        if (first == nodes.end())
            return false;
        std::list<CMissionObjective*>::iterator runEnd = first;
        while (runEnd != nodes.end() && (*runEnd)->GetType() == NNOBJ_TYPE5)
            ++runEnd;
        list->EraseRange(first, runEnd);
        return true;
    }

    if (first != nodes.end() && (*first)->GetType() == NNOBJ_TYPE5)
    {
        NNPathLeg const& firstLeg = legs->front();
        Vector const& point = firstLeg.kind == NN_PATH_LEG_FLIGHT ? firstLeg.pointB : firstLeg.pointA;
        Vector const markerPosition =
            GetMarkerPosition(static_cast<CNNObjectiveType5*>(*first)->GetMarker());
        if (IsAxisClose(point.x, markerPosition.x) && IsAxisClose(point.y, markerPosition.y) &&
            IsAxisClose(point.z, markerPosition.z))
        {
            return false;
        }
        std::list<CMissionObjective*>::iterator runEnd = first;
        while (runEnd != nodes.end() && (*runEnd)->GetType() == NNOBJ_TYPE5)
            ++runEnd;
        list->EraseRange(first, runEnd);
    }

    std::list<CMissionObjective*>::iterator ins = where != nullptr ? *where : nodes.begin();

    unsigned int gotoSystemID = system->GetSystemID();
    if (targetObjectID != 0)
    {
        if (GetConnectionGotoSystem(system->GetSystemID(), targetObjectID, &gotoSystemID) != 0)
            gotoSystemID = system->GetSystemID();
    }

    std::list<NNPathLeg>::iterator legIt = legs->begin();
    for (; legIt != legs->end(); ++legIt)
    {
        CMissionObjective* created = nullptr;
        if (CreateMissionObjective(NNOBJ_TYPE5, this, &created))
            nodes.insert(ins, created);
        CNNObjectiveType5* objective = static_cast<CNNObjectiveType5*>(created);

        if (legIt->kind == NN_PATH_LEG_TRADE_LANE)
        {
            if (legIt == legs->begin())
            {
                objective->SetObjectiveType((unsigned int)firstType);
                objective->SetIDs(firstIDs);
            }
            else
            {
                objective->SetObjectiveType((unsigned int)legType);
                objective->SetIDs(legIDs);
            }
            int repA = -1;
            pub::SpaceObj::GetRep(legIt->objectA, repA);
            objective->FillPath(repA, gotoSystemID, system->GetSystemID(), legIt->pointA);

            int repB = -1;
            pub::SpaceObj::GetRep(legIt->objectB, repB);
            CMissionObjective* createdB = nullptr;
            if (CreateMissionObjective(NNOBJ_TYPE5, this, &createdB))
                nodes.insert(ins, createdB);
            CNNObjectiveType5* objectiveB = static_cast<CNNObjectiveType5*>(createdB);
            objectiveB->SetObjectiveType((unsigned int)legType);
            objectiveB->SetIDs(legIDs);
            objectiveB->FillPath(repB, gotoSystemID, system->GetSystemID(), legIt->pointB);
        }
        else if (legIt->kind == NN_PATH_LEG_FLIGHT)
        {
            int rep = -1;
            if (targetObjectID != 0)
                pub::SpaceObj::GetRep(targetObjectID, rep);
            objective->SetIDs(targetIDs);
            objective->SetObjectiveType((unsigned int)targetType);
            objective->FillPath(rep, gotoSystemID, system->GetSystemID(), legIt->pointB);
        }
    }
    return true;
}

// LAB_06ea1460.
bool CMissionObject::FailOnPlayerDeath() { return true; }
// LAB_06ea1470.
bool CMissionObject::FailOnGroupMemberDeath(unsigned int arg) { (void)arg; return false; }
bool CMissionObject::FailOnSoloPlayerDeath() { return true; }
// LAB_06ea1480.
bool CMissionObject::FailOnPlayerLeave() { return false; }
bool CMissionObject::FailOnGroupMemberLeave(unsigned int arg) { (void)arg; return false; }
bool CMissionObject::Slot17() { return true; }

// ---------------------------------------------------------------------------------------
// CMissionObject player slots
// ---------------------------------------------------------------------------------------

// FUN_06f1b6d0.
CMissionPlayer* CMissionObject::GetOrCreatePlayer(unsigned int inPlayerID)
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.find(inPlayerID);
    if (it != m_Players.end())
        return it->second;
    CContentPlayerState* state = FindContentPlayerState(inPlayerID);
    if (state == nullptr)
        return nullptr;
    // In multiplayer the player must be in a system.
    if (!pub::SinglePlayer() && state->GetSystemRecord() == nullptr)
        return nullptr;
    // new(0x3c).
    CMissionPlayer* player = new CMissionPlayer(inPlayerID, this);
    m_Players.insert(std::make_pair(inPlayerID, player));
    return player;
}

// FUN_06f1b830.
CMissionPlayer* CMissionObject::FindPlayer(unsigned int inPlayerID)
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.find(inPlayerID);
    if (it == m_Players.end())
        return nullptr;
    return it->second;
}

// FUN_06f1b8c0: the now empty list is resent before the record goes.
void CMissionObject::RemovePlayer(CMissionPlayer* player)
{
    if (player == nullptr)
        return;
    player->GetObjectives().Clear();
    player->SendObjectives();
    m_Players.erase(player->GetPlayerID());
    delete player;
}

// FUN_06f1b8a0.
void CMissionObject::RemovePlayerByID(unsigned int inPlayerID)
{
    RemovePlayer(FindPlayer(inPlayerID));
}

// LAB_06f1b890.
CMissionPlayer* CMissionObject::GetFirstPlayer()
{
    if (m_Players.empty())
        return nullptr;
    return m_Players.begin()->second;
}

// FUN_06f0fc40. The +0xd0 loot records are not touched.
void CMissionObject::EndMission()
{
    CMissionPlayer* player = GetFirstPlayer();
    while (player != nullptr)
    {
        RemovePlayerByID(player->GetPlayerID());
        player = GetFirstPlayer();
    }
    m_MissionTitle.Reset();
    m_MissionOffer.Reset();
    m_MissionNpcs.clear();
    m_NpcObjects.clear();
    m_MissionShips.clear();
    m_ObjLists.clear();
    m_MetaBehaviors.clear();
    m_MissionSolars.clear();
    m_RandEncs.clear();
    m_PendingDestroy = 1;
}

// FUN_06f1ca50.
void CMissionObject::SetPlayer(unsigned int inPlayerID)
{
    m_PlayerID = inPlayerID;
    m_PlayerState = FindContentPlayerState(inPlayerID);
}

// Variables local to this file.
namespace
{
    // DAT_06fce594 (.data, initial 1): the objective resend timer runs (msg 2 clears, 0x36 sets).
    bool g_ObjectiveTimerRunning = true;
} // namespace

// FUN_06f1b4f0. Messages 2 / 0x36 for this mission's player stop / restart the timer. Every
// 180 s (DAT_06fb8df8; unordered skips) the objectives are force-resent; SendObjectives
// zeroes the timer.
void CMissionObject::UpdateObjectiveTimer(pub::Controller::Message messageID,
                                          void const* messageParms)
{
    if (messageID == pub::Controller::Message::BASE_EXIT)
    {
        pub::Controller::BaseMessage const* const baseExit =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseExit->playerID == m_PlayerID && (m_PlayerID & ID_VALUE_MASK) != 0)
            g_ObjectiveTimerRunning = false;
        return;
    }
    if (messageID == pub::Controller::Message::SPACE_ENTER)
    {
        pub::Controller::SpaceEnterMessage const* const spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms);
        if (spaceEnter->playerID == m_PlayerID && (m_PlayerID & ID_VALUE_MASK) != 0)
            g_ObjectiveTimerRunning = true;
        return;
    }
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;
    if (!g_ObjectiveTimerRunning)
        return;
    // The compare uses the unrounded x87 sum (FST keeps ST0); a double sum of two floats is
    // exact here.
    double const sum = (double)(*static_cast<float const*>(messageParms)) +
                       (double)m_ObjectiveResendTimer;
    m_ObjectiveResendTimer = (float)sum;
    if (!(sum >= 180.0))
        return;
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
    {
        CMissionPlayer* player = FindPlayer(it->first);
        if (player == nullptr)
            continue;
        player->SetForceResendObjectives(true);
        player->SendObjectives();
        player->SetForceResendObjectives(false);
    }
}

// FUN_06f1b260.
bool CMissionObject::SetObjectiveVisible(unsigned int const* nicknameID, bool visible)
{
    bool found = false;
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
    {
        CMissionPlayer* player = it->second;
        if (player == nullptr)
            continue;
        std::list<CMissionObjective*>::const_iterator objIt = player->GetObjectives().GetObjectives().begin();
        for (; objIt != player->GetObjectives().GetObjectives().end(); ++objIt)
        {
            if (*nicknameID != (*objIt)->GetNickname().m_ID)
                continue;
            (*objIt)->SetHidden(visible ? 0 : 1);
            found = true;
            break;
        }
    }
    return found;
}

// FUN_06f1b310: no early exit, every match of every player.
void CMissionObject::SetObjectiveState(unsigned int const* nicknameID, int state)
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
    {
        CMissionPlayer* player = it->second;
        if (player == nullptr)
            continue;
        std::list<CMissionObjective*>::const_iterator objIt = player->GetObjectives().GetObjectives().begin();
        for (; objIt != player->GetObjectives().GetObjectives().end(); ++objIt)
        {
            CMissionObjective* objective = *objIt;
            if (*nicknameID != objective->GetNickname().m_ID)
                continue;
            objective->SetObjectiveType((unsigned int)state);
            if (objective->GetIndex() > -1)
                pub::Player::SetMissionObjectiveState(player->GetPlayerID(), m_ControllerID,
                                                      objective->GetIndex(),
                                                      (unsigned int)state);
        }
    }
}

// FUN_06f1b3d0: no null test on the records.
void CMissionObject::ClearObjectives()
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
    {
        CMissionPlayer* player = it->second;
        player->GetObjectives().Clear();
        player->SendObjectives();
    }
}

// FUN_06f1b480: null records skipped.
void CMissionObject::HideAllObjectives()
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
    {
        CMissionPlayer* player = it->second;
        if (player == nullptr)
            continue;
        std::list<CMissionObjective*>::const_iterator objIt = player->GetObjectives().GetObjectives().begin();
        for (; objIt != player->GetObjectives().GetObjectives().end(); ++objIt)
            (*objIt)->SetHidden(1);
    }
}

// FUN_06f1b610.
void CMissionObject::RenumberAllObjectives()
{
    std::map<unsigned int, CMissionPlayer*>::iterator it = m_Players.begin();
    for (; it != m_Players.end(); ++it)
        RenumberObjectives(it->first);
}

// FUN_06f1b670: the record is not null-tested.
void CMissionObject::RenumberObjectives(unsigned int inPlayerID)
{
    CMissionPlayer* player = FindPlayer(inPlayerID);
    int nextIndex = 0;
    std::list<CMissionObjective*>::const_iterator objIt = player->GetObjectives().GetObjectives().begin();
    for (; objIt != player->GetObjectives().GetObjectives().end(); ++objIt)
    {
        CMissionObjective* objective = *objIt;
        if (objective->GetHidden() != 0)
        {
            objective->SetIndex(-1);
            continue;
        }
        if (nextIndex != 0)
            objective->SetObjectiveType(10);
        objective->SetIndex(nextIndex);
        ++nextIndex;
    }
    player->SendObjectives();
}

// FUN_06ea1490.
void CMissionObject::Slot20(unsigned int arg0, unsigned int arg1)
{
    (void)arg0;
    (void)arg1;
}

// FUN_06f0f150. Every case ends at the common tail, which forwards the message to slot 19
// while this is the player's live mission.
void CMissionObject::HandleMissionMessage(pub::Controller::Message messageID,
                                          void const* messageParms)
{
    using pub::Controller::Message;
    // No player state: return without the tail.
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (messageID != Message::PLAYER_LOGOUT && messageID != Message::GROUP_MEMBER_LEFT)
        NotifyRandEncs(messageID, messageParms);

    unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
    switch (messageID)
    {
    case Message::PLAYER_SAVE:
        // Single player only, skipped while a trigger save is pending.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        if (static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms)->playerID != m_PlayerID)
            break;
        if (!pub::SinglePlayer())
            break;
        if (m_TriggerSavePending != 0)
            break;
        if (m_PlayerState->GetShipObject() != nullptr)
            SnapshotMissionObjects();
        {
            FILE* file = static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms)->file;
            SaveMission(file);
            SaveRandEncs(file);
        }
        break;

    case Message::PLAYER_LOAD:
    {
        // The reader's state is kept around the load.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        pub::Controller::PlayerLoadMessage const* const load =
            static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
        if (load->playerID != m_PlayerID)
            break;
        INIReader* reader = load->reader;
        INIReader::State saved;
        reader->GetState(saved);
        reader->Reset();
        LoadMissionSave(reader);
        reader->SetState(saved);
        break;
    }

    case Message::PLAYER_LAUNCH:
        // Single player only: every +0x134 name is spawned again, then the list is emptied.
        if (!pub::SinglePlayer())
            break;
        if (static_cast<pub::Controller::PlayerLaunchMessage const*>(messageParms)->playerID != m_PlayerID)
            break;
        {
            std::list<FixedString<0x30>>::iterator it = m_RespawnSolars.begin();
            for (; it != m_RespawnSolars.end(); ++it)
                SpawnMissionSolar(&*it, nullptr);
        }
        m_RespawnSolars.clear();
        break;

    case Message::PLAYER_LOGOUT:
    case Message::GROUP_MEMBER_LEFT:
    {
        RemovePlayerByID(parms[0]);
        std::vector<unsigned int>::iterator docked =
            std::find(m_DockedPlayerIDs.begin(), m_DockedPlayerIDs.end(), parms[0]);
        if (docked != m_DockedPlayerIDs.end())
            m_DockedPlayerIDs.erase(docked);
        bool fail = false;
        if (m_PlayerID == parms[0])
        {
            // The mission's own player: fail, or hand the mission to the first remaining
            // record's player.
            if (FailOnPlayerLeave())
            {
                fail = true;
            }
            else
            {
                CMissionPlayer* first = GetFirstPlayer();
                if (first != nullptr)
                    SetPlayer(first->GetPlayerID());
                else
                    SetPlayer(0);
            }
        }
        else if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->IsGroupMember(parms[0]) &&
                 FailOnGroupMemberLeave(parms[0]))
        {
            fail = true;
        }
        if (fail)
        {
            OnMissionFail();
            SetPlayer(0);
        }
        if (m_PlayerState == nullptr)
            m_PendingDestroy = 1;
        break;
    }

    case Message::GROUP_MEMBER_JOINED:
        // A group member of the player joins the mission (FUN_06f48ba0); retail does not
        // null-test the member's state.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        if (!m_PlayerState->IsGroupMember(parms[0]))
            break;
        FindContentPlayerState(parms[0])->JoinMission(&m_ControllerID, m_PlayerID, false, 0);
        break;

    case Message::HEARTBEAT:
        UpdateJumpers(*static_cast<float const*>(messageParms));
        break;

    case Message::ABORT_MISSION:
    {
        if (static_cast<pub::Controller::AbortMissionMessage const*>(messageParms)->playerID != m_PlayerID)
            break;
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        // GetLiveMission = FUN_06f487c0 (cached state +0xd8).
        if (m_PlayerState->GetLiveMission() != m_ControllerID)
            break;
        OnMissionFail();
        break;
    }

    case Message::SHIP_LEFT_SYSTEM:
        OnShipJump(&static_cast<pub::Controller::ShipLeftSystemMessage const*>(messageParms)->shipID);
        break;

    case Message::JUMP_IN_COMPLETE:
        // A pending jump starts its timer.
        if (m_JumpPending != 0)
            m_JumpTimer = 0.0f;
        break;

    case Message::Msg0x27:
    {
        // The player whose ship docked (FUN_06f49bc0, for a landing and for a mooring alike) is
        // listed as docked: the ship leaves space without the player losing it.
        CContentPlayerState* docked =
            FindContentPlayerStateByShip(&static_cast<pub::Controller::DockEventMessage const*>(messageParms)->shipID);
        if (docked == nullptr)
            break;
        unsigned int dockedID = docked->GetPlayerID();
        m_DockedPlayerIDs.push_back(dockedID);
        break;
    }

    case Message::SPACE_ENTER:
    {
        // Single player: the respawn keeps the hit points unless the player launched from a
        // base (type 0x20 or 0x100).
        pub::Controller::SpaceEnterMessage const* const spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms);
        std::vector<unsigned int>::iterator docked =
            std::find(m_DockedPlayerIDs.begin(), m_DockedPlayerIDs.end(), spaceEnter->playerID);
        if (docked != m_DockedPlayerIDs.end())
            m_DockedPlayerIDs.erase(docked);
        if (spaceEnter->playerID != m_PlayerID)
            break;
        if (!pub::SinglePlayer())
            break;
        bool keepHitPoints = true;
        if ((spaceEnter->launchObjID & ID_VALUE_MASK) != 0)
        {
            unsigned int type;
            pub::SpaceObj::GetType(spaceEnter->launchObjID, type);
            if ((type & OBJ_DOCKING_RING) != 0 || (type & OBJ_STATION) != 0)
                keepHitPoints = false;
        }
        RespawnMissionObjects(keepHitPoints);
        ApplyVibeInfos();
        break;
    }

    case Message::SPACE_EXIT:
        if (!pub::SinglePlayer())
            break;
        if (static_cast<pub::Controller::SpaceExitMessage const*>(messageParms)->playerID != m_PlayerID)
            break;
        SnapshotMissionObjects();
        break;

    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(static_cast<ObjectDestroyedMessage const*>(messageParms));
        break;

    case Message::SYSTEM_ENTER:
        PlaceJumpersAtLaunch(static_cast<pub::Controller::SystemEnterMessage const*>(messageParms));
        break;

    case Message::GUIDE_NOT_FOLLOWED:
        if (static_cast<pub::Controller::GuideNotFollowedMessage const*>(messageParms)->noFail == 0)
            OnMissionFail();
        break;

    case Message::FORMATION_LEADER_CHANGED:
        OnFormationLeaderChanged(static_cast<pub::Controller::FormationLeaderChangedMessage const*>(messageParms));
        break;

    case Message::NPC_SHIP_CREATED:
        OnNpcShipCreated(messageParms);
        break;

    default:
        break;
    }

    // The common tail: slot 19 (vtbl +0x4c) while this is the player's live mission.
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (m_PlayerState->GetLiveMission() != m_ControllerID)
        return;
    UpdateObjectiveTimer(messageID, messageParms);
}

// A HandleMissionMessage case (FUN_06f0f150).
void CMissionObject::OnObjectDestroyed(ObjectDestroyedMessage const* destroyed)
{
    // A live mission NPC's ship slot gets its jumper flag back.
    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.find(destroyed->objID);
    if (npcIt != m_NpcObjects.end() && npcIt->second != nullptr)
    {
        CMissionShip* ship = FindMissionShip(&npcIt->second->GetNickname());
        if (ship != nullptr)
            ship->m_Jumper = ship->m_OriginalJumpFlag;
    }
    // The first jumper entry of that SpaceObj is unlinked (its NPC is not null-tested).
    {
        std::list<MissionJumper>::iterator it = m_Jumpers.begin();
        for (; it != m_Jumpers.end(); ++it)
        {
            if (it->npc->GetSpaceObjID() == destroyed->objID)
            {
                m_Jumpers.erase(it);
                break;
            }
        }
    }
    RemoveRandEncMember(&destroyed->objID);
    // RemoveMissionObject = FUN_06f74620, single player only.
    {
        CContentPlayerState* state = FindContentPlayerState(m_PlayerID);
        if (pub::SinglePlayer() && state != nullptr)
        {
            CSystemInfo* system = m_PlayerState->GetSystemRecord();
            if (system != nullptr)
                system->RemoveMissionObject(destroyed->objID);
        }
    }
    // An NPC leaves +0xa4 (its object deleted only when the event names no system: an object
    // destroyed in transit); otherwise a [MsnSolar] / [MsnLoot] record with that id is marked 2
    // (the loot walk only when no solar matched).
    bool const noSystem = (destroyed->systemID & ID_VALUE_MASK) == 0;
    npcIt = m_NpcObjects.find(destroyed->objID);
    if (npcIt != m_NpcObjects.end())
    {
        if (noSystem && npcIt->second != nullptr)
            delete npcIt->second;
        m_NpcObjects.erase(npcIt);
    }
    else
    {
        bool solar = false;
        std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
        for (; solarIt != m_MissionSolars.end(); ++solarIt)
        {
            if (solarIt->m_SpaceObjID != destroyed->objID)
                continue;

            solarIt->m_Spawned = 2;
            solarIt->m_SpaceObjID = 0;
            solar = true;
            break;
        }
        if (!solar)
        {
            std::list<MissionLoot>::iterator lootIt = m_MissionLoots.begin();
            for (; lootIt != m_MissionLoots.end(); ++lootIt)
            {
                if (lootIt->m_SpaceObjID == destroyed->objID)
                {
                    lootIt->m_Spawned = 2;
                    lootIt->m_SpaceObjID = 0;
                    break;
                }
            }
        }
    }
    // Every label entry of that SpaceObj leaves +0xec.
    {
        std::multimap<unsigned int, unsigned int>::iterator it = m_LabelObjects.begin();
        while (it != m_LabelObjects.end())
        {
            if (it->second == destroyed->objID)
                it = m_LabelObjects.erase(it);
            else
                ++it;
        }
    }
    // Nothing more for a docked player (+0xdc): the ship's destruction is no mission failure.
    if (std::find(m_DockedPlayerIDs.begin(), m_DockedPlayerIDs.end(), destroyed->ownerPlayer) !=
        m_DockedPlayerIDs.end())
        return;
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    // IsGroupMember = FUN_06f48190, GetGroupSize = FUN_06f480c0.
    unsigned int shipID = 0;
    if (m_PlayerState->GetShipObject() != nullptr)
        shipID = m_PlayerState->GetShipObject()->GetSpaceObjID();
    if (m_PlayerID == destroyed->ownerPlayer && shipID == destroyed->objID && FailOnPlayerDeath())
    {
        OnMissionFail();
        return;
    }
    if (m_PlayerState->IsGroupMember(destroyed->ownerPlayer) &&
        FailOnGroupMemberDeath(destroyed->ownerPlayer))
    {
        OnMissionFail();
        return;
    }
    if (m_PlayerID == destroyed->ownerPlayer && shipID == destroyed->objID &&
        m_PlayerState->GetGroupSize() == 1 && FailOnSoloPlayerDeath())
        OnMissionFail();
}

// A HandleMissionMessage case (FUN_06f0f150).
void CMissionObject::OnFormationLeaderChanged(pub::Controller::FormationLeaderChangedMessage const* changed)
{
    // The old leader is an NPC of this mission (+0x170). A player record with a visible
    // rep_inst objective whose label resolves (only with a player ship) to the new leader's
    // SpaceObj id renumbers every player, then the walk goes on with the next record.
    CContentSpaceObj const* object = changed->newLeader;
    CContentNpcShip const* npc = static_cast<CContentNpcShip const*>(changed->oldLeader);
    if (npc->GetControllerID() != m_ControllerID)
        return;
    std::map<unsigned int, CMissionPlayer*>::iterator recordIt = m_Players.begin();
    for (; recordIt != m_Players.end(); ++recordIt)
    {
        CMissionPlayer* record = recordIt->second;
        if (record == nullptr)
            continue;
        std::list<CMissionObjective*>::const_iterator objIt = record->GetObjectives().GetObjectives().begin();
        for (; objIt != record->GetObjectives().GetObjectives().end(); ++objIt)
        {
            CMissionObjective* objective = *objIt;
            if (objective->GetHidden() != 0)
                continue;
            if (objective->GetType() != NNOBJ_REP_INST)
                continue;
            FixedString<0x30> const* label = &static_cast<CNNObjectiveRepInst*>(objective)->GetLabel();
            unsigned int const targetID = GetLabelObjectID(label);
            if ((targetID & ID_VALUE_MASK) == 0)
                continue;
            if (targetID != object->GetSpaceObjID())
                continue;
            std::map<unsigned int, CMissionPlayer*>::iterator playerIt = m_Players.begin();
            for (; playerIt != m_Players.end(); ++playerIt)
                RenumberObjectives(playerIt->first);
            break;
        }
    }
}

// A HandleMissionMessage case (FUN_06f0f150).
void CMissionObject::OnNpcShipCreated(void const* messageParms)
{
    CContentNpcShip* const* npcParms = static_cast<CContentNpcShip* const*>(messageParms);
    CContentNpcShip* npc = *npcParms;
    // NPC +0x170 is its controller.
    if (npc->GetControllerID() != m_ControllerID)
        return;
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    // A [MarkObj] name (strcmp) marks the new NPC.
    bool markObjHit = false;
    std::list<FixedString<0x30>>::iterator it = m_MarkObjNames.begin();
    for (; it != m_MarkObjNames.end(); ++it)
    {
        if (std::strcmp(npc->GetNickname().data, it->data) == 0)
        {
            markObjHit = true;
            break;
        }
    }
    if (markObjHit)
        pub::Player::MarkObj(m_PlayerID, npc->GetSpaceObjID(), 1);
    CMissionShip* ship = FindMissionShip(&npc->GetNickname());
    if (ship != nullptr && ship->m_Jumper != 0)
    {
        // FUN_06f1e440 appends {0, 0}, then the new node's npc is set.
        MissionJumper jumper;
        jumper.npc = nullptr;
        jumper.state = JUMPER_IN_SYSTEM;
        m_Jumpers.push_back(jumper);
        m_Jumpers.back().npc = npc;
    }
    AttachRandEncNpc(npcParms);
    // Every label id on the NPC (+0x17c) goes into the +0xec multimap.
    std::list<unsigned int>::const_iterator formIt = npc->GetLabelIDs().begin();
    for (; formIt != npc->GetLabelIDs().end(); ++formIt)
        m_LabelObjects.insert(std::make_pair(*formIt, npc->GetSpaceObjID()));
}

// FUN_06f0fda0. The reward is split by the group size (unsigned division) and paid through
// FUN_06f48050; FUN_06f48a20 ends the mission for the whole group.
void CMissionObject::OnMissionSucceed()
{
    CContentPlayerState* state = FindContentPlayerState(m_PlayerID);
    if (state == nullptr)
    {
        EndMission();
        return;
    }
    unsigned int const groupSize = state->GetGroupSize();
    state->RewardGroup((int)(m_Reward / groupSize));
    ClearObjectives();
    EndMission();
    state->EndLiveMission(m_ControllerID, VNPC_MISSION_SUCCEEDED, true);
}

// FUN_06f0fea0 (ClearObjectives inlined).
void CMissionObject::OnMissionFail()
{
    ClearObjectives();
    CContentPlayerState* state = FindContentPlayerState(m_PlayerID);
    if (state != nullptr && state->GetLiveMission() == m_ControllerID)
    {
        EndMission();
        state->EndLiveMission(m_ControllerID, VNPC_MISSION_FAILED, true);
        return;
    }
    EndMission();
}

// FUN_06eef520.
int CMissionObject::MissionStateFromName(char const* name)
{
    (void)name;
    return -1;
}

// LAB_06ea14a0 (.rdata:06fb384c).
char const* CMissionObject::MissionStateToName(int state)
{
    (void)state;
    return "NOT_IMPLEMENTED";
}

// FUN_06ebf6f0.
void CMissionObject::OnNpcSystemEnter(void const* parms)
{
    (void)parms;
}

// FUN_06f15940.
unsigned int CMissionObject::GetLabelShipID(FixedString<0x30> const* label)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return 0;
    if (m_PlayerState->GetShipObject() == nullptr)
        return 0;
    // "Player" is .rdata:06fb4708.
    if (_stricmp(label->data, "Player") == 0)
    {
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            return 0;
        if (m_PlayerState->GetShipObject() == nullptr)
            return 0;
        return m_PlayerState->GetShipObject()->GetSpaceObjID();
    }
    CContentNpcShip* npc = FindNpcByName(label);
    if (npc == nullptr)
        return 0;
    return npc->GetSpaceObjID();
}

// FUN_06f15710: with a live player ship, the first +0xa4 entry (in key order) whose nickname
// matches (stricmp); a null value or no match falls back to FUN_06f15840.
CContentNpcShip* CMissionObject::FindNpcByName(FixedString<0x30> const* label)
{
    if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->GetShipObject() != nullptr)
    {
        std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.begin();
        for (; it != m_NpcObjects.end(); ++it)
        {
            // Retail reads the nickname before any null test (06f1574d / 06f158a3); the port
            // skips a null entry first.
            if (it->second == nullptr)
                continue;
            if (_stricmp(it->second->GetNickname().data, label->data) != 0)
                continue;
            if (it->second != nullptr)
                return it->second;
            break;
        }
    }
    return FindFormationNpc(label);
}

// FUN_06f15840: in the +0xb8 records named Label, the first slot's NPC that is a formation
// leader (slot 0) or alone (formation -1); else FUN_06f15490.
CContentNpcShip* CMissionObject::FindFormationNpc(FixedString<0x30> const* label)
{
    std::list<MissionShipGroup>::iterator groupIt = m_MissionShips.begin();
    for (; groupIt != m_MissionShips.end(); ++groupIt)
    {
        if (_stricmp(groupIt->nickname.data, label->data) != 0)
            continue;
        std::vector<CMissionShip>::iterator slotIt = groupIt->ships.begin();
        for (; slotIt != groupIt->ships.end(); ++slotIt)
        {
            std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.begin();
            for (; it != m_NpcObjects.end(); ++it)
            {
                // Retail reads the nickname before any null test (06f1574d / 06f158a3); the port
                // skips a null entry first.
                if (it->second == nullptr)
                    continue;
                if (_stricmp(it->second->GetNickname().data, slotIt->m_Nickname.data) == 0)
                    break;
            }
            if (it == m_NpcObjects.end())
                continue;
            CContentNpcShip* npc = it->second;
            if (npc == nullptr)
                continue;
            if (npc->GetFormationSlot() == 0 || npc->GetFormationID() == NO_FORMATION_ID)
                return npc;
        }
    }
    return FindRandEncFormationNpc(label);
}

// FUN_06f15490: the same leader test over the random-encounter formation arms named Label.
CContentNpcShip* CMissionObject::FindRandEncFormationNpc(FixedString<0x30> const* label)
{
    std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
    for (; encIt != m_RandEncs.end(); ++encIt)
    {
        std::list<MissionRandEncArm>::iterator armIt = encIt->arms.begin();
        for (; armIt != encIt->arms.end(); ++armIt)
        {
            if (_stricmp(armIt->name.GetString(), label->data) != 0)
                continue;
            std::list<unsigned int>::iterator idIt = armIt->memberIDs.begin();
            for (; idIt != armIt->memberIDs.end(); ++idIt)
            {
                std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.begin();
                for (; it != m_NpcObjects.end(); ++it)
                {
                    if (it->second->GetSpaceObjID() == *idIt)
                        break;
                }
                if (it == m_NpcObjects.end())
                    continue;
                CContentNpcShip* npc = it->second;
                if (npc == nullptr)
                    continue;
                if (npc->GetFormationSlot() == 0 || npc->GetFormationID() == NO_FORMATION_ID)
                    return npc;
            }
        }
    }
    return nullptr;
}

// FUN_06f15b90 (GetLootID inlined).
unsigned int CMissionObject::GetLabelObjectID(FixedString<0x30> const* label)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return 0;
    if (m_PlayerState->GetShipObject() == nullptr)
        return 0;
    unsigned int shipID = GetLabelShipID(label);
    if ((shipID & ID_VALUE_MASK) != 0)
        return shipID;
    unsigned int lootID = GetLootID(label);
    if ((lootID & ID_VALUE_MASK) != 0)
        return lootID;
    return GetSolarID(label);
}

// FUN_06f15b10 (case-sensitive).
unsigned int CMissionObject::GetLootID(FixedString<0x30> const* label)
{
    std::list<MissionLoot>::iterator it = m_MissionLoots.begin();
    for (; it != m_MissionLoots.end(); ++it)
    {
        if (std::strcmp(it->m_Nickname.data, label->data) == 0)
            return it->m_SpaceObjID;
    }
    return 0;
}

// FUN_06f159f0.
unsigned int CMissionObject::GetSolarID(FixedString<0x30> const* label)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return 0;
    if (m_PlayerState->GetShipObject() == nullptr)
        return 0;
    unsigned int solarID = 0;
    std::list<MissionSolar>::iterator it = m_MissionSolars.begin();
    for (; it != m_MissionSolars.end(); ++it)
    {
        if (std::strcmp(it->m_Nickname.data, label->data) == 0)
        {
            solarID = it->m_SpaceObjID;
            break;
        }
    }
    if ((solarID & ID_VALUE_MASK) != 0)
        return solarID;
    // Else a universe object of that nickname.
    unsigned int nicknameID = pub::GetNicknameID(label->data);
    if (IsSpaceObjTypeSet(nicknameID, m_PlayerState->GetSystemRecord()))
        return nicknameID;
    return 0;
}

// FUN_06f156b0.
CContentNpcShip* CMissionObject::FindNpcByID(unsigned int const* id)
{
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.lower_bound(*id);
    if (it == m_NpcObjects.end() || *id < it->first)
        return nullptr;
    return it->second;
}

// FUN_06f15ae0.
MissionLoot* CMissionObject::FindLootByID(unsigned int const* spaceObjID)
{
    unsigned int const id = *spaceObjID;
    std::list<MissionLoot>::iterator it = m_MissionLoots.begin();
    for (; it != m_MissionLoots.end(); ++it)
    {
        if (it->m_SpaceObjID == id)
            return &*it;
    }
    return nullptr;
}

// FUN_06f15560.
CMissionShip* CMissionObject::FindMissionShip(FixedString<0x30> const* nickname)
{
    std::list<MissionShipGroup>::iterator groupIt = m_MissionShips.begin();
    for (; groupIt != m_MissionShips.end(); ++groupIt)
    {
        std::vector<CMissionShip>::iterator shipIt = groupIt->ships.begin();
        for (; shipIt != groupIt->ships.end(); ++shipIt)
        {
            if (_stricmp(shipIt->m_Nickname.data, nickname->data) == 0)
                return &*shipIt;
        }
    }
    return nullptr;
}

// FUN_06f155f0: a ship slot's [NPC] space_costume, else a [MsnSolar]'s costume (+0x478).
Costume* CMissionObject::GetMissionCostume(FixedString<0x30> const* nickname)
{
    CMissionShip* ship = FindMissionShip(nickname);
    if (ship != nullptr)
    {
        std::map<unsigned int, MsnNpc>::iterator npcIt = m_MissionNpcs.lower_bound(ship->m_NpcID.m_ID);
        if (npcIt == m_MissionNpcs.end() || ship->m_NpcID.m_ID < npcIt->first)
            return nullptr;
        return &npcIt->second.appearance;
    }
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (_stricmp(solarIt->m_Nickname.data, nickname->data) == 0)
            return &solarIt->m_SpaceCostume;
    }
    return nullptr;
}

// FUN_06f159c0.
MissionSolar* CMissionObject::FindSolarByID(unsigned int const* objID)
{
    unsigned int const id = *objID;
    std::list<MissionSolar>::iterator it = m_MissionSolars.begin();
    for (; it != m_MissionSolars.end(); ++it)
    {
        if (it->m_SpaceObjID == id)
            return &*it;
    }
    return nullptr;
}

// FUN_06f15c70: NPC, solar, "Player", then loot.
FixedString<0x30> CMissionObject::GetMissionObjectName(unsigned int const* objID)
{
    FixedString<0x30> name;
    name.Clear();
    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.find(*objID);
    if (npcIt != m_NpcObjects.end() && npcIt->second != nullptr)
    {
        name = npcIt->second->GetNickname().data;
        return name;
    }
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (solarIt->m_SpaceObjID == *objID)
        {
            name = solarIt->m_Nickname.data;
            return name;
        }
    }
    // No player state: empty, even for a loot.
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return name;
    if (m_PlayerState->GetShipObject() != nullptr && *objID == m_PlayerState->GetShipObject()->GetSpaceObjID())
    {
        name = "Player";
        return name;
    }
    std::list<MissionLoot>::iterator lootIt = m_MissionLoots.begin();
    for (; lootIt != m_MissionLoots.end(); ++lootIt)
    {
        if (lootIt->m_SpaceObjID == *objID)
        {
            name = lootIt->m_Nickname.data;
            return name;
        }
    }
    return name;
}

// FUN_06f199f0.
bool CMissionObject::MarkMissionObject(unsigned int objID, int mode, FixedString<0x30> name)
{
    bool result = true;
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return result;
    if (pub::Player::MarkObj(m_PlayerState->GetPlayerID(), objID, mode) != 0)
        result = false;
    if (mode == 0)
    {
        std::list<FixedString<0x30>>::iterator it = m_MarkObjNames.begin();
        for (; it != m_MarkObjNames.end(); ++it)
        {
            if (std::strcmp(it->data, name.data) == 0)
                break;
        }
        if (it != m_MarkObjNames.end())
            m_MarkObjNames.erase(it);
        return result;
    }
    if (mode != 1)
        return false;

    std::list<FixedString<0x30>>::iterator it = m_MarkObjNames.begin();
    for (; it != m_MarkObjNames.end(); ++it)
    {
        if (std::strcmp(it->data, name.data) == 0)
            break;
    }
    if (it == m_MarkObjNames.end())
        m_MarkObjNames.push_back(name);
    return result;
}

// FUN_06f14980.
MissionJumper* CMissionObject::FindJumperNpc(FixedString<0x30> const* nickname)
{
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (std::strcmp(nickname->data, it->npc->GetNickname().data) == 0)
            return &*it;
    }
    return nullptr;
}

// FUN_06f14e30.
void CMissionObject::RemoveJumperNpc(unsigned int const* objID)
{
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (it->npc->GetSpaceObjID() == *objID)
        {
            m_Jumpers.erase(it);
            return;
        }
    }
}

// FUN_06f149f0.
void CMissionObject::OnShipJump(unsigned int const* shipID)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    CContentPlayerShip* playerShip = m_PlayerState->GetShipObject();
    if (playerShip == nullptr)
        return;
    if (*shipID == playerShip->GetSpaceObjID())
    {
        // The player's target gate (+0x174) gives the destination. Relocate = FUN_06f34800.
        if (pub::SpaceObj::GetJumpTarget(playerShip->GetTargetID(), m_JumpSystemID, m_JumpGateID) != 0)
            return;
        std::list<MissionJumper>::iterator it = m_Jumpers.begin();
        for (; it != m_Jumpers.end(); ++it)
        {
            if (it->state != JUMPER_IN_SYSTEM)
                continue;
            it->state = JUMPER_WAITING_FOR_TIMER;
            it->npc->Relocate(nullptr, nullptr, nullptr);
        }
        return;
    }
    // A live mission NPC: the first jumper with its nickname (strcmp) leaves its system.
    std::map<unsigned int, CContentNpcShip*>::iterator found = m_NpcObjects.find(*shipID);
    if (found == m_NpcObjects.end() || found->second == nullptr)
        return;
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (std::strcmp(found->second->GetNickname().data, it->npc->GetNickname().data) != 0)
            continue;
        it->state = JUMPER_JUMPED_ALONE;
        it->npc->Relocate(nullptr, nullptr, nullptr);
        return;
    }
}

// FUN_06f14b40. m_JumpDelay is an int loaded onto the x87 stack.
void CMissionObject::UpdateJumpers(float deltaTime)
{
    if (m_JumpPending == 0)
        return;
    if (m_JumpTimer == -1.0f)
        return;
    if ((float)m_JumpDelay > m_JumpTimer)
    {
        m_JumpTimer = m_JumpTimer + deltaTime;
        return;
    }
    // AddJumpingInSpaceObj = FUN_06f738c0. The system record is not null-tested.
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (it->state != JUMPER_WAITING_FOR_TIMER)
            continue;
        CSystemInfo* jumpSystem = FindSystemInfo(&m_JumpSystemID);
        jumpSystem->AddJumpingInSpaceObj(it->npc, m_JumpGateID);
        it->npc->CancelDirectives();
        it->npc->SetGuide(nullptr, false, false);
        // The original passes the record with arrivalObjID unwritten (06f14bb9..06f14bd3). Writing 0
        // changes nothing: Cnd_NPCSystemEnter reads it only for the player's own ship, never a jumper.
        pub::Controller::NpcSystemEnterMessage arrival;
        arrival.shipID = it->npc->GetSpaceObjID();
        arrival.systemID = jumpSystem->GetSystemID();
        arrival.arrivalObjID = 0;
        OnNpcSystemEnter(&arrival);
        it->state = JUMPER_IN_SYSTEM;
    }
    m_JumpPending = 0;
    m_JumpTimer = -1.0f;
}

// FUN_06f14c10. Without a player state retail leaves the selection kind and the orientation
// unset (stack garbage); the port starts them at 0 / identity.
void CMissionObject::PlaceJumpersAtLaunch(pub::Controller::SystemEnterMessage const* systemEnter)
{
    std::list<MissionJumper>::iterator it = m_Jumpers.begin();
    for (; it != m_Jumpers.end(); ++it)
    {
        if (it->state != JUMPER_JUMPED_ALONE)
        {
            if (it->state == JUMPER_WAITING_FOR_TIMER)
                m_JumpPending = 1;
            continue;
        }
        // The anchor by the launching object's type (0x40 jump gate / hole: 700 (DAT_06fb8ac8)
        // above it; 0x800: at it) or the player's ship (selection 3).
        unsigned int type = 0;
        pub::SpaceObj::GetType(systemEnter->arrivalObjID, type);
        Transform placement;
        placement.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        placement.translation = {0.0f, 0.0f, 0.0f};
        Vector position;
        position = {0.0f, 0.0f, 0.0f};
        Matrix orientation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        int kind = 0;
        bool anchor = true;
        if ((type & OBJ_JUMP_GATE) != 0)
        {
            pub::SpaceObj::GetLocation(systemEnter->arrivalObjID, position, orientation);
            position.z = position.z + 700.0f;
            kind = 0;
        }
        else if ((type & OBJ_JUMP_HOLE) != 0)
        {
            pub::SpaceObj::GetLocation(systemEnter->arrivalObjID, position, orientation);
            kind = 0;
        }
        else if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            pub::SpaceObj::GetLocation(m_PlayerState->GetShipID(), position, orientation);
            kind = 3;
        }
        else
        {
            anchor = false;
        }
        if (anchor)
        {
            placement.translation = position;
            placement.rotation = orientation;
        }
        // GetEmptyPos with the object's radius x1.25 (DAT_06fb8ac4) as the start and the NPC's
        // radius as the clearance; GetRadius overwrites the position with the centre. A failure
        // leaves the jumper in state 1.
        float launchRadius = 0.0f;
        pub::SpaceObj::GetRadius(systemEnter->arrivalObjID, launchRadius, position);
        float npcRadius = 0.0f;
        unsigned int npcID = it->npc->GetSpaceObjID();
        Vector npcCentre;
        pub::SpaceObj::GetRadius(npcID, npcRadius, npcCentre);
        float const startRadius = launchRadius * 1.25f;
        pub::SpaceObj::PosSelectionType const selection =
            (pub::SpaceObj::PosSelectionType)kind;
        if (pub::SpaceObj::GetEmptyPos(systemEnter->systemID, placement, startRadius, npcRadius, selection,
                                       position) != 0)
            continue;
        it->npc->Relocate(FindSystemInfo(&systemEnter->systemID), &position, &orientation);
        it->npc->CancelDirectives();
        pub::Controller::NpcSystemEnterMessage arrival;
        arrival.shipID = it->npc->GetSpaceObjID();
        arrival.systemID = systemEnter->systemID;
        arrival.arrivalObjID = systemEnter->arrivalObjID;
        OnNpcSystemEnter(&arrival);
        it->state = JUMPER_IN_SYSTEM;
    }
}

// FUN_06f145d0.
void CMissionObject::RespawnMissionObjects(bool keepHitPoints)
{
    std::list<MissionShipGroup>::iterator groupIt = m_RespawnShips.begin();
    for (; groupIt != m_RespawnShips.end(); ++groupIt)
    {
        if (!keepHitPoints)
        {
            std::vector<CMissionShip>::iterator slotIt = groupIt->ships.begin();
            for (; slotIt != groupIt->ships.end(); ++slotIt)
                slotIt->m_HitPoints = -1;
        }
        SpawnMissionShipGroup(&*groupIt);
    }
    // Through the first matching [MsnRandEnc]: SpawnFormation (FUN_06efba30, dock target 0).
    std::list<MissionRandEncRespawn>::iterator respawnIt = m_RandEncRespawns.begin();
    for (; respawnIt != m_RandEncRespawns.end(); ++respawnIt)
    {
        std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
        for (; encIt != m_RandEncs.end(); ++encIt)
        {
            if (respawnIt->encounterID.m_ID != encIt->nicknameID.m_ID)
                continue;
            encIt->params->SpawnFormation(&respawnIt->placement, respawnIt->count,
                                          &respawnIt->directives.m_Items, &respawnIt->choices,
                                          &respawnIt->names, respawnIt->priority, 0);
            break;
        }
    }
    // The first slot's NPC gets its guide, or else its directives at the NPC's priority.
    for (groupIt = m_RespawnShips.begin(); groupIt != m_RespawnShips.end(); ++groupIt)
    {
        if (groupIt->ships.empty())
            continue;
        CMissionShip& first = groupIt->ships.front();
        CContentNpcShip* npc = FindNpcByName(&first.m_Nickname);
        if (npc == nullptr)
            continue;
        if (first.m_Guide.pointer != nullptr)
            npc->SetGuide(first.m_Guide.pointer, true, true);
        else
            npc->SetDirectives(&first.m_Directives.m_Items, npc->GetPriority());
    }
    m_RespawnShips.clear();
    m_RandEncRespawns.clear();
}

// FUN_06f148f0 (Accept = populator vtbl +0xc, Spawn = params vtbl +0x10).
void CMissionObject::NotifyRandEncs(pub::Controller::Message messageID, void const* messageParms)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (m_PlayerState->GetShipObject() == nullptr)
        return;
    std::list<MissionRandEnc>::iterator it = m_RandEncs.begin();
    for (; it != m_RandEncs.end(); ++it)
    {
        if (it->enabled == 0)
            continue;
        if (!it->populator->Accept(it->params, messageID, messageParms))
            continue;
        it->npcCount = 0;
        it->params->Spawn(true);
        it->enabled = 0;
    }
}

// FUN_06f153a0. A record whose arm list is empty is cleared again (FUN_06f1dcd0) and its
// "%s_frm%d" counter reset.
void CMissionObject::RemoveRandEncMember(unsigned int const* objID)
{
    std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
    for (; encIt != m_RandEncs.end(); ++encIt)
    {
        std::list<MissionRandEncArm>::iterator armIt = encIt->arms.begin();
        for (; armIt != encIt->arms.end(); ++armIt)
        {
            std::list<unsigned int>::iterator memberIt =
                std::find(armIt->memberIDs.begin(), armIt->memberIDs.end(), *objID);
            if (memberIt == armIt->memberIDs.end())
                continue;
            armIt->memberIDs.erase(memberIt);
            if (armIt->memberIDs.empty())
                encIt->arms.erase(armIt);
            break;
        }
        if (encIt->arms.empty())
        {
            encIt->arms.clear();
            encIt->formationIndex = 0;
        }
    }
}

// The stack template in FUN_06f172f0. The handles start null.
MissionRandEnc::MissionRandEnc()
    : enabled(0)
    , formationIndex(0)
    , npcCount(0)
{
    nickname.Clear();
    nicknameID.Clear();
}

// FUN_06f21c50 and FUN_06ed3710 are the implicit copy constructor and destructor
// (MissionObject.h).

// FUN_06f14e80: the encounter whose nickname id is in the NPC's label list (+0x17c) takes it
// (NPC +0x1bc = 24.0f, DAT_06fb8588). Once all of the encounter's ships exist, an encounter
// with an arrival object (Params +0x8c) regroups them into a formation picked by weight, then
// message 0x100c (Cnd_EncLaunched) goes out.
void CMissionObject::AttachRandEncNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
    for (; encIt != m_RandEncs.end(); ++encIt)
    {
        if (npc->HasLabel(encIt->nicknameID.m_ID))
            break;
    }
    if (encIt == m_RandEncs.end())
        return;

    npc->SetLongevity(24.0f);
    std::list<MissionRandEncArm>::iterator armIt = encIt->arms.begin();
    for (; armIt != encIt->arms.end(); ++armIt)
    {
        if (armIt->formationRef == npc->GetFormationID())
            break;
    }
    if (armIt != encIt->arms.end())
    {
        npc->AddLabelID(armIt->id);
        armIt->memberIDs.push_back(npc->GetSpaceObjID());
    }
    else
    {
        char formationName[0x40];
        sprintf(formationName, "%s_frm%d", encIt->nickname.data, encIt->formationIndex);
        IDString nameA;
        IDString nameB;
        nameA.Clear();
        nameB.Clear();
        MissionRandEncArm arm;
        nameA.m_ID = CreateID(formationName);
        nameB.m_ID = CreateID(formationName);
        arm.name = nameA;
        arm.formationRef = npc->GetFormationID();
        arm.id = nameB.m_ID;
        arm.memberIDs.push_back(npc->GetSpaceObjID());
        npc->AddLabelID(nameB.m_ID);
        encIt->arms.push_back(arm);
        encIt->formationIndex = encIt->formationIndex + 1;
    }
    encIt->npcCount = encIt->npcCount + 1;
    if ((unsigned int)encIt->params->m_ShipsSpawned != encIt->npcCount)
        return;

    if ((encIt->params->m_DockTarget & ID_VALUE_MASK) != 0)
    {
        // Every arm's ships; a ship missing from +0xa4 is appended as null.
        std::list<CContentShipBase*> members;
        std::list<MissionRandEncArm>::iterator arm = encIt->arms.begin();
        for (; arm != encIt->arms.end(); ++arm)
        {
            std::multimap<unsigned int, unsigned int>::iterator member =
                m_LabelObjects.lower_bound(arm->id);
            for (; member != m_LabelObjects.upper_bound(arm->id); ++member)
            {
                std::map<unsigned int, CContentNpcShip*>::iterator object =
                    m_NpcObjects.find(member->second);
                CContentNpcShip* ship = object == m_NpcObjects.end() ? nullptr : object->second;
                members.push_back(ship);
            }
        }

        if (members.empty())
        {
            RemoveFromFormation(npc);
        }
        else
        {
            // The weights (value +0x24) summed as floats.
            std::list<RandEncFormation>& formations = encIt->params->m_Formations;
            float total = 0.0f;
            std::list<RandEncFormation>::iterator pack = formations.begin();
            for (; pack != formations.end(); ++pack)
                total = (float)((double)total + pack->weight);
            // A zero total picks nothing. Otherwise the first pack whose running float sum
            // reaches the roll (rand() * 2^-15, DAT_06fb4448, times the total).
            RandEncFormation* picked = nullptr;
            if (total != 0.0f)
            {
                float const roll = (float)((double)rand() *
                                                      (1.0f / 32768.0f) * total);
                float sum = 0.0f;
                for (pack = formations.begin(); pack != formations.end(); ++pack)
                {
                    sum = (float)((double)sum + pack->weight);
                    if (roll <= sum)
                    {
                        picked = &*pack;
                        break;
                    }
                }
            }
            // Deviation: with nothing picked retail passes the list sentinel's value slot (an
            // indeterminate Formation*); the port passes null.
            FormFormation(&members, picked != nullptr ? picked->formation : nullptr, false);
        }
    }

    // Message 0x100c (Cnd_EncLaunched) to this controller; the ship count starts again.
    std::list<unsigned int> launched;
    launched.push_back(encIt->nicknameID.m_ID);
    pub::Controller::_SendMessage(m_ControllerID, pub::Controller::Message::ENCOUNTER_LAUNCHED, &launched);
    encIt->npcCount = 0;
}

// FUN_06f19c70.
bool MissionSolar::HasLabel(unsigned int const* labelID) const
{
    std::list<unsigned int>::const_iterator it = m_LabelIDs.begin();
    for (; it != m_LabelIDs.end(); ++it)
    {
        if (*it == *labelID)
            return true;
    }
    return false;
}

// FUN_06f19ca0.
bool MissionLoot::HasLabel(unsigned int const* labelID) const
{
    std::list<unsigned int>::const_iterator it = m_LabelIDs.begin();
    for (; it != m_LabelIDs.end(); ++it)
    {
        if (*it == *labelID)
            return true;
    }
    return false;
}

// FUN_06f19b80. All three lookups run first; then the NPC's, the solar's and the loot's label
// lists are tested in that order.
bool CMissionObject::HasObjectLabel(unsigned int objID, unsigned int const* labelID)
{
    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.find(objID);
    CContentNpcShip* npc = npcIt == m_NpcObjects.end() ? nullptr : npcIt->second;

    MissionSolar* solar = nullptr;
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (solarIt->m_SpaceObjID == objID)
        {
            solar = &*solarIt;
            break;
        }
    }

    MissionLoot* loot = nullptr;
    std::list<MissionLoot>::iterator lootIt = m_MissionLoots.begin();
    for (; lootIt != m_MissionLoots.end(); ++lootIt)
    {
        if (lootIt->m_SpaceObjID == objID)
        {
            loot = &*lootIt;
            break;
        }
    }

    if (npc != nullptr && npc->HasLabel(*labelID))
        return true;
    if (solar != nullptr && solar->HasLabel(labelID))
        return true;
    if (loot != nullptr && loot->HasLabel(labelID))
        return true;
    return false;
}

// FUN_06f15df0.
bool CMissionObject::IsPlayerDocked(unsigned int inPlayerID)
{
    std::vector<unsigned int>::iterator it = m_DockedPlayerIDs.begin();
    for (; it != m_DockedPlayerIDs.end(); ++it)
    {
        if (*it == inPlayerID)
            break;
    }
    return it != m_DockedPlayerIDs.end();
}
