// The mission object base class declared in MissionObject.h: message handling, the mission
// player, the player slots, spawning and the mission loader.
//
// The objectives are in MissionObjective.cpp, the snapshot and save half of the class in
// MissionSave.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "Missions/MissionObject.h"

// TU38 static IDs 06f0e000..06f0e1e0, then "default" 06f0e200.
#include "Core/ContentStaticIds.h"
#include "Core/ContentDefaultId.h"

#include "Core/ContentInternal.h"    // g_ContentNextUniqueID (DAT_06fce76c)
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"             // CContentGuide (mission ship slot +0x68)
#include "Missions/MissionDialogs.h"     // TU28 g_MissionDialogs / MissionDialog ([Dialog])
#include "Missions/MissionObjList.h"     // LoadObjList (TU40 FUN_06f25260), CObjListDirective
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "SpaceSupport/SpacePaths.h"         // BuildNNPath (TU53 FUN_06f5ea40)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53 FUN_06f66c80)
#include "Encounters/Formations.h"         // FindFormation (TU31 FUN_06efd1a0)
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650)
#include "NPCs/NpcNames.h"           // TU42 NPC names (FUN_06f319b0 / 06f319d0 / 06f31910 / 06f31d40)
#include "RandomMissions/RandomMissionGen.h"   // FindVoiceProperties (FUN_06fa6e50)
#include "Encounters/RandomEncounters.h"   // TU31 CRandEncParams / CRandEncPopulator and their factories
#include "Universe/SystemConnections.h"  // TU41 FUN_06f2a240 / FUN_06f2a190 / FUN_06f29c10
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE
#include "Common/NewCharDB.h"     // pub::m_StateGraph::get_state_graph
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Port/MsvcrtCompat.h"
#include "Server/SpaceObjInfo.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string.h>

// TU38 mission object base (see MissionObject.h).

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
}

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
        CMissionObject::RemovePlayer(CMissionObject::FindPlayer(m_Players.begin()->second->m_PlayerID));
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

namespace
{
    // The position triple of a NavMarker (+8..+0x13 of FmtStr::NavMarker).
    Vector GetMarkerPosition(FmtStr::NavMarker const& marker)
    {
        return marker.position;
    }

    // The type 5 objective fields slot 11 writes: +0x38 reputation, +0x3c the connection's
    // system, marker +0x40 the current system, +0x44 = 1, +0x48 the point.
    void FillPathObjective(CNNObjectiveType5* objective, int repInstance, unsigned int gotoSystemID,
                           unsigned int currentSystemID, Vector const& point)
    {
        objective->m_RepInstance = repInstance;
        objective->m_SystemID = gotoSystemID;
        objective->m_Marker.position = point;
        objective->m_Marker.field04 = 1;
        objective->m_Marker.systemID = currentSystemID;
    }

    // One axis of the slot 11 "leg unchanged" test against 1.0f (DAT_06fb5810) in x87
    // precision; only "<=" counts as close (unordered does not).
    bool IsAxisClose(float point, float marker)
    {
        double const delta = (double)point - (double)marker;
        return delta * delta <= 1.0;
    }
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
    std::list<CMissionObjective*>& nodes = list->m_Objectives;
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
            GetMarkerPosition(static_cast<CNNObjectiveType5*>(*first)->m_Marker);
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

    unsigned int gotoSystemID = system->m_SystemID;
    if (targetObjectID != 0)
    {
        if (GetConnectionGotoSystem(system->m_SystemID, targetObjectID, &gotoSystemID) != 0)
            gotoSystemID = system->m_SystemID;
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
                objective->m_Objective.type = (unsigned int)firstType;
                objective->m_IDs = firstIDs;
            }
            else
            {
                objective->m_Objective.type = (unsigned int)legType;
                objective->m_IDs = legIDs;
            }
            int repA = -1;
            pub::SpaceObj::GetRep(legIt->objectA, repA);
            FillPathObjective(objective, repA, gotoSystemID, system->m_SystemID, legIt->pointA);

            int repB = -1;
            pub::SpaceObj::GetRep(legIt->objectB, repB);
            CMissionObjective* createdB = nullptr;
            if (CreateMissionObjective(NNOBJ_TYPE5, this, &createdB))
                nodes.insert(ins, createdB);
            CNNObjectiveType5* objectiveB = static_cast<CNNObjectiveType5*>(createdB);
            objectiveB->m_Objective.type = (unsigned int)legType;
            objectiveB->m_IDs = legIDs;
            FillPathObjective(objectiveB, repB, gotoSystemID, system->m_SystemID, legIt->pointB);
        }
        else if (legIt->kind == NN_PATH_LEG_FLIGHT)
        {
            int rep = -1;
            if (targetObjectID != 0)
                pub::SpaceObj::GetRep(targetObjectID, rep);
            objective->m_IDs = targetIDs;
            objective->m_Objective.type = (unsigned int)targetType;
            FillPathObjective(objective, rep, gotoSystemID, system->m_SystemID, legIt->pointB);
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
// CMissionPlayer (vtable 06fb85b8)
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06f1b6d0.
CMissionPlayer::CMissionPlayer(unsigned int inPlayerID, CMissionObject* inMission)
    : m_PlayerID(inPlayerID)
    , m_Mission(inMission)
    , m_PlayerState(FindContentPlayerState(inPlayerID))
    , m_TradelanePathChecked(0)
    , m_ForceResendObjectives(0)
{
    // After the vtable store.
    m_Objectives.owner = this;
}

// 06f0e2b0 -> FUN_06f1cd40.
CMissionPlayer::~CMissionPlayer()
{
    m_SentObjectives.Clear();
}

// FUN_06f1d3d0.
void CMissionPlayer::SetForceResendObjectives(bool value)
{
    m_ForceResendObjectives = value ? 1 : 0;
    if (value)
        return;
    m_SentObjectives.Clear();
}

// LAB_06f1d420.
bool CMissionPlayer::GetForceResendObjectives()
{
    return m_ForceResendObjectives != 0;
}

// FUN_06f1d110.
void CMissionPlayer::SendObjectives()
{
    // The player's live mission must be this one or none.
    if (m_Mission == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return;
    unsigned int liveMission = m_PlayerState->m_LiveMissionID;
    if (liveMission != m_Mission->m_ControllerID && liveMission != 0)
        return;

    m_Mission->m_ObjectiveResendTimer = 0.0f;

    // Visible objectives whose BuildDescription succeeds.
    unsigned int count = 0;
    std::list<CMissionObjective*>::iterator it = m_Objectives.m_Objectives.begin();
    for (; it != m_Objectives.m_Objectives.end(); ++it)
    {
        if ((*it)->m_Hidden != 0)
            continue;
        if ((*it)->BuildDescription())
            ++count;
    }

    if (count == 0)
    {
        pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->m_ControllerID, nullptr, 0,
                                          m_Mission->m_MissionTitle, m_Mission->m_MissionType,
                                          m_Mission->m_MissionOffer);
        return;
    }

    // Element ctor FUN_06f1a5d0 (Type 1). Retail quirk: the fill loop below writes one entry
    // per visible objective without the BuildDescription test, so it would write past the
    // array if a BuildDescription failed above (every override returns true).
    pub::Player::MissionObjective* sent = new pub::Player::MissionObjective[count];
    for (unsigned int slot = 0; slot < count; ++slot)
        sent[slot].type = 1;
    unsigned int index = 0;
    it = m_Objectives.m_Objectives.begin();
    for (; it != m_Objectives.m_Objectives.end(); ++it)
    {
        CMissionObjective* objective = *it;
        if (objective->m_Hidden != 0)
        {
            objective->m_Index = -1;
            continue;
        }
        if (m_ForceResendObjectives == 0 && (objective->m_Objective.type & 0x10) != 0)
        {
            // Already sent (IsSame on a kept clone)?
            bool known = false;
            std::list<CMissionObjective*>::iterator keptIt = m_SentObjectives.m_Objectives.begin();
            for (; keptIt != m_SentObjectives.m_Objectives.end(); ++keptIt)
            {
                if ((*keptIt)->IsSame(objective))
                {
                    known = true;
                    break;
                }
            }
            if (known)
            {
                // Clear 0x100 if set; else 0x20, and then 0x40 if set, otherwise 0x10.
                unsigned int type = objective->m_Objective.type;
                if ((type & 0x100) != 0)
                {
                    objective->m_Objective.type = type & ~0x100u;
                }
                else
                {
                    if ((type & 0x20) != 0)
                        objective->m_Objective.type = type & ~0x20u;
                    type = objective->m_Objective.type;
                    if ((type & 0x40) != 0)
                        objective->m_Objective.type = type & ~0x40u;
                    else
                        objective->m_Objective.type = type & ~0x10u;
                }
            }
            else
            {
                // Keep a clone in +0x28.
                if ((objective->m_Objective.type & 0x40) != 0)
                    objective->m_Objective.type = objective->m_Objective.type & ~0x40u;
                CMissionObjective* kept = objective->Clone();
                m_SentObjectives.m_Objectives.push_back(kept);
            }
        }
        if (objective->m_IDs == 1)
            objective->m_Objective.type = (objective->m_Objective.type & 0x80) | 9;
        objective->m_Index = (int)index;
        sent[index].type = objective->m_Objective.type;
        sent[index].description = objective->m_Objective.description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->m_ControllerID, sent, count,
                                      m_Mission->m_MissionTitle, m_Mission->m_MissionType,
                                      m_Mission->m_MissionOffer);
    delete[] sent;
}

// FUN_06f1cea0.
void CMissionPlayer::ClearObjectives()
{
    m_Objectives.Clear();
}

// FUN_06f1cee0. The placeholder gets Type 0x89 with no null test. Temp is destroyed before
// Backup; both delete their elements.
void CMissionPlayer::SendPlaceholderObjective()
{
    MissionOwnedObjectiveList backup(m_Objectives);
    MissionOwnedObjectiveList temp;

    CMissionObjective* placeholder = nullptr;
    CreateMissionObjective(NNOBJ_TYPE7, m_Mission, &placeholder);
    if (placeholder != nullptr)
        temp.m_Objectives.push_back(placeholder);
    placeholder->m_Objective.type = 0x89;

    m_Objectives = temp;
    SendObjectives();
    m_Objectives = backup;
}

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
    player->m_Objectives.Clear();
    player->SendObjectives();
    m_Players.erase(player->m_PlayerID);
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
        RemovePlayerByID(player->m_PlayerID);
        player = GetFirstPlayer();
    }
    m_MissionTitle.Destroy();
    std::memset(&m_MissionTitle, 0, sizeof(m_MissionTitle));
    m_MissionOffer.Destroy();
    std::memset(&m_MissionOffer, 0, sizeof(m_MissionOffer));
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

// DAT_06fce594 (.data, initial 1): the objective resend timer runs (msg 2 clears, 0x36 sets).
static bool g_ObjectiveTimerRunning = true;

// FUN_06f1b4f0. Messages 2 / 0x36 for this mission's player stop / restart the timer. Every
// 180 s (DAT_06fb8df8; unordered skips) the objectives are force-resent; SendObjectives
// zeroes the timer.
void CMissionObject::UpdateObjectiveTimer(pub::Controller::Message messageID,
                                          void const* messageParms)
{
    if (messageID == pub::Controller::Message::BASE_EXIT)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
        if (parms[1] == m_PlayerID && (m_PlayerID & ID_VALUE_MASK) != 0)
            g_ObjectiveTimerRunning = false;
        return;
    }
    if (messageID == pub::Controller::Message::SPACE_ENTER)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
        if (parms[1] == m_PlayerID && (m_PlayerID & ID_VALUE_MASK) != 0)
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
        std::list<CMissionObjective*>::iterator objIt = player->m_Objectives.m_Objectives.begin();
        for (; objIt != player->m_Objectives.m_Objectives.end(); ++objIt)
        {
            if (*nicknameID != (*objIt)->m_Nickname.m_ID)
                continue;
            (*objIt)->m_Hidden = visible ? 0 : 1;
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
        std::list<CMissionObjective*>::iterator objIt = player->m_Objectives.m_Objectives.begin();
        for (; objIt != player->m_Objectives.m_Objectives.end(); ++objIt)
        {
            CMissionObjective* objective = *objIt;
            if (*nicknameID != objective->m_Nickname.m_ID)
                continue;
            objective->m_Objective.type = (unsigned int)state;
            if (objective->m_Index > -1)
                pub::Player::SetMissionObjectiveState(player->m_PlayerID, m_ControllerID,
                                                      objective->m_Index,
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
        player->m_Objectives.Clear();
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
        std::list<CMissionObjective*>::iterator objIt = player->m_Objectives.m_Objectives.begin();
        for (; objIt != player->m_Objectives.m_Objectives.end(); ++objIt)
            (*objIt)->m_Hidden = 1;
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
    std::list<CMissionObjective*>::iterator objIt = player->m_Objectives.m_Objectives.begin();
    for (; objIt != player->m_Objectives.m_Objectives.end(); ++objIt)
    {
        CMissionObjective* objective = *objIt;
        if (objective->m_Hidden != 0)
        {
            objective->m_Index = -1;
            continue;
        }
        if (nextIndex != 0)
            objective->m_Objective.type = 10;
        objective->m_Index = nextIndex;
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
        // Parms = {player id, FILE*}; single player only, skipped while a trigger save is
        // pending.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        if (parms[0] != m_PlayerID)
            break;
        if (!pub::SinglePlayer())
            break;
        if (m_TriggerSavePending != 0)
            break;
        if (m_PlayerState->m_ShipObject != nullptr)
            SnapshotMissionObjects();
        {
            FILE* file = static_cast<FILE* const*>(messageParms)[1];
            SaveMission(file);
            SaveRandEncs(file);
        }
        break;

    case Message::PLAYER_LOAD:
    {
        // Parms = {player id, INI_Reader*}; the reader's state is kept around the load.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        if (parms[0] != m_PlayerID)
            break;
        INIReader* reader = static_cast<INIReader* const*>(messageParms)[1];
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
        if (parms[0] != m_PlayerID)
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
        std::vector<unsigned int>::iterator dead =
            std::find(m_DeadPlayerIDs.begin(), m_DeadPlayerIDs.end(), parms[0]);
        if (dead != m_DeadPlayerIDs.end())
            m_DeadPlayerIDs.erase(dead);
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
                    SetPlayer(first->m_PlayerID);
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
        if (parms[0] != m_PlayerID)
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
        OnShipJump(parms);
        break;

    case Message::JUMP_IN_COMPLETE:
        // A pending jump starts its timer.
        if (m_JumpPending != 0)
            m_JumpTimer = 0.0f;
        break;

    case Message::Msg0x27:
    {
        // The player whose ship is *parms (FUN_06f49bc0) is appended to +0xdc.
        CContentPlayerState* dead = FindContentPlayerStateByShip(parms);
        if (dead == nullptr)
            break;
        unsigned int deadID = dead->m_PlayerID;
        m_DeadPlayerIDs.push_back(deadID);
        break;
    }

    case Message::SPACE_ENTER:
    {
        // Single player: the respawn keeps the hit points unless the player launched from a
        // base (type 0x20 or 0x100).
        std::vector<unsigned int>::iterator dead =
            std::find(m_DeadPlayerIDs.begin(), m_DeadPlayerIDs.end(), parms[1]);
        if (dead != m_DeadPlayerIDs.end())
            m_DeadPlayerIDs.erase(dead);
        if (parms[1] != m_PlayerID)
            break;
        if (!pub::SinglePlayer())
            break;
        bool keepHitPoints = true;
        if ((parms[2] & ID_VALUE_MASK) != 0)
        {
            unsigned int type;
            pub::SpaceObj::GetType(parms[2], type);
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
        if (parms[1] != m_PlayerID)
            break;
        SnapshotMissionObjects();
        break;

    case Message::OBJECT_DESTROYED:
    {
        // A SpaceObj left space; parms[0] its id, parms[2] the other object of the event,
        // parms[3] a player id.
        // A live mission NPC's ship slot gets its jumper flag back.
        std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.find(parms[0]);
        if (npcIt != m_NpcObjects.end() && npcIt->second != nullptr)
        {
            CMissionShip* ship = FindMissionShip(&npcIt->second->m_Nickname);
            if (ship != nullptr)
                ship->m_Jumper = ship->m_OriginalJumpFlag;
        }
        // The first jumper entry of that SpaceObj is unlinked (its NPC is not null-tested).
        {
            std::list<MissionJumper>::iterator it = m_Jumpers.begin();
            for (; it != m_Jumpers.end(); ++it)
            {
                if (it->npc->m_SpaceObjID == parms[0])
                {
                    m_Jumpers.erase(it);
                    break;
                }
            }
        }
        RemoveRandEncMember(parms);
        // RemoveMissionObject = FUN_06f74620, single player only.
        {
            CContentPlayerState* state = FindContentPlayerState(m_PlayerID);
            if (pub::SinglePlayer() && state != nullptr)
            {
                CSystemInfo* system = m_PlayerState->GetSystemRecord();
                if (system != nullptr)
                    system->RemoveMissionObject(parms[0]);
            }
        }
        // An NPC leaves +0xa4 (deleted when there is no other object); otherwise a [MsnSolar] /
        // [MsnLoot] record with that id is marked 2 (the loot walk only when no solar matched).
        bool const noOther = (parms[2] & ID_VALUE_MASK) == 0;
        npcIt = m_NpcObjects.find(parms[0]);
        if (npcIt != m_NpcObjects.end())
        {
            if (noOther && npcIt->second != nullptr)
                delete npcIt->second;
            m_NpcObjects.erase(npcIt);
        }
        else
        {
            bool solar = false;
            std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
            for (; solarIt != m_MissionSolars.end(); ++solarIt)
            {
                if (solarIt->m_SpaceObjID != parms[0])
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
                    if (lootIt->m_SpaceObjID == parms[0])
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
                if (it->second == parms[0])
                    it = m_LabelObjects.erase(it);
                else
                    ++it;
            }
        }
        // Nothing more for a player in +0xdc.
        if (std::find(m_DeadPlayerIDs.begin(), m_DeadPlayerIDs.end(), parms[3]) != m_DeadPlayerIDs.end())
            break;
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        // IsGroupMember = FUN_06f48190, GetGroupSize = FUN_06f480c0.
        unsigned int shipID = 0;
        if (m_PlayerState->m_ShipObject != nullptr)
            shipID = m_PlayerState->m_ShipObject->m_SpaceObjID;
        if (m_PlayerID == parms[3] && shipID == parms[0] && FailOnPlayerDeath())
        {
            OnMissionFail();
            break;
        }
        if (m_PlayerState->IsGroupMember(parms[3]) && FailOnGroupMemberDeath(parms[3]))
        {
            OnMissionFail();
            break;
        }
        if (m_PlayerID == parms[3] && shipID == parms[0] && m_PlayerState->GetGroupSize() == 1 && FailOnSoloPlayerDeath())
            OnMissionFail();
        break;
    }

    case Message::SYSTEM_ENTER:
        PlaceJumpersAtLaunch(parms);
        break;

    case Message::Msg0x1006:
        if (parms[1] == 0)
            OnMissionFail();
        break;

    case Message::FORMATION_LEADER_CHANGED:
    {
        // Parms[1] is an NPC of this mission (+0x170). A player record with a visible rep_inst
        // objective whose label resolves (only with a player ship) to parms[0]'s SpaceObj id
        // renumbers every player, then the walk goes on with the next record.
        CContentSpaceObj const* object = *static_cast<CContentSpaceObj* const*>(messageParms);
        CContentNpcShip const* npc = static_cast<CContentNpcShip* const*>(messageParms)[1];
        if (npc->m_ControllerID != m_ControllerID)
            break;
        std::map<unsigned int, CMissionPlayer*>::iterator recordIt = m_Players.begin();
        for (; recordIt != m_Players.end(); ++recordIt)
        {
            CMissionPlayer* record = recordIt->second;
            if (record == nullptr)
                continue;
            std::list<CMissionObjective*>::iterator objIt = record->m_Objectives.m_Objectives.begin();
            for (; objIt != record->m_Objectives.m_Objectives.end(); ++objIt)
            {
                CMissionObjective* objective = *objIt;
                if (objective->m_Hidden != 0)
                    continue;
                if (objective->GetType() != NNOBJ_REP_INST)
                    continue;
                FixedString<0x30> const* label = &static_cast<CNNObjectiveRepInst*>(objective)->m_Label;
                unsigned int targetID = 0;
                if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->m_ShipObject != nullptr)
                {
                    targetID = GetLabelShipID(label);
                    if ((targetID & ID_VALUE_MASK) == 0)
                    {
                        targetID = GetLootID(label);
                        if ((targetID & ID_VALUE_MASK) == 0)
                            targetID = GetSolarID(label);
                    }
                }
                if ((targetID & ID_VALUE_MASK) == 0)
                    continue;
                if (targetID != object->m_SpaceObjID)
                    continue;
                std::map<unsigned int, CMissionPlayer*>::iterator playerIt = m_Players.begin();
                for (; playerIt != m_Players.end(); ++playerIt)
                    RenumberObjectives(playerIt->first);
                break;
            }
        }
        break;
    }

    case Message::NPC_SHIP_CREATED:
    {
        CContentNpcShip* const* npcParms = static_cast<CContentNpcShip* const*>(messageParms);
        CContentNpcShip* npc = *npcParms;
        // NPC +0x170 is its controller.
        if (npc->m_ControllerID != m_ControllerID)
            break;
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            break;
        // A [MarkObj] name (strcmp) marks the new NPC.
        bool markObjHit = false;
        std::list<FixedString<0x30>>::iterator it = m_MarkObjNames.begin();
        for (; it != m_MarkObjNames.end(); ++it)
        {
            if (std::strcmp(npc->m_Nickname.data, it->data) == 0)
            {
                markObjHit = true;
                break;
            }
        }
        if (markObjHit)
            pub::Player::MarkObj(m_PlayerID, npc->m_SpaceObjID, 1);
        CMissionShip* ship = FindMissionShip(&npc->m_Nickname);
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
        std::list<unsigned int>::iterator formIt = npc->m_LabelIDs.begin();
        for (; formIt != npc->m_LabelIDs.end(); ++formIt)
            m_LabelObjects.insert(std::make_pair(*formIt, npc->m_SpaceObjID));
        break;
    }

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
    if (m_PlayerState->m_ShipObject == nullptr)
        return 0;
    // "Player" is .rdata:06fb4708.
    if (_stricmp(label->data, "Player") == 0)
    {
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            return 0;
        if (m_PlayerState->m_ShipObject == nullptr)
            return 0;
        return m_PlayerState->m_ShipObject->m_SpaceObjID;
    }
    CContentNpcShip* npc = FindNpcByName(label);
    if (npc == nullptr)
        return 0;
    return npc->m_SpaceObjID;
}

// FUN_06f15710: with a live player ship, the first +0xa4 entry (in key order) whose nickname
// matches (stricmp); a null value or no match falls back to FUN_06f15840.
CContentNpcShip* CMissionObject::FindNpcByName(FixedString<0x30> const* label)
{
    if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->m_ShipObject != nullptr)
    {
        std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.begin();
        for (; it != m_NpcObjects.end(); ++it)
        {
            // Retail reads the nickname before any null test (06f1574d / 06f158a3); the port
            // skips a null entry first.
            if (it->second == nullptr)
                continue;
            if (_stricmp(it->second->m_Nickname.data, label->data) != 0)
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
                if (_stricmp(it->second->m_Nickname.data, slotIt->m_Nickname.data) == 0)
                    break;
            }
            if (it == m_NpcObjects.end())
                continue;
            CContentNpcShip* npc = it->second;
            if (npc == nullptr)
                continue;
            if (npc->m_FormationSlot == 0 || npc->m_FormationID == NO_FORMATION_ID)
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
                    if (it->second->m_SpaceObjID == *idIt)
                        break;
                }
                if (it == m_NpcObjects.end())
                    continue;
                CContentNpcShip* npc = it->second;
                if (npc == nullptr)
                    continue;
                if (npc->m_FormationSlot == 0 || npc->m_FormationID == NO_FORMATION_ID)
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
    if (m_PlayerState->m_ShipObject == nullptr)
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
    if (m_PlayerState->m_ShipObject == nullptr)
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
    name.length = 0;
    name.data[0] = '\0';
    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.find(*objID);
    if (npcIt != m_NpcObjects.end() && npcIt->second != nullptr)
    {
        name = npcIt->second->m_Nickname.data;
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
    if (m_PlayerState->m_ShipObject != nullptr && *objID == m_PlayerState->m_ShipObject->m_SpaceObjID)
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
    if (pub::Player::MarkObj(m_PlayerState->m_PlayerID, objID, mode) != 0)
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
        if (std::strcmp(nickname->data, it->npc->m_Nickname.data) == 0)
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
        if (it->npc->m_SpaceObjID == *objID)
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
    CContentPlayerShip* playerShip = m_PlayerState->m_ShipObject;
    if (playerShip == nullptr)
        return;
    if (*shipID == playerShip->m_SpaceObjID)
    {
        // The player's target gate (+0x174) gives the destination. Relocate = FUN_06f34800.
        if (pub::SpaceObj::GetJumpTarget(playerShip->m_TargetID, m_JumpSystemID, m_JumpGateID) != 0)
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
        if (std::strcmp(found->second->m_Nickname.data, it->npc->m_Nickname.data) != 0)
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
        unsigned int arrival[2];
        arrival[0] = it->npc->m_SpaceObjID;
        arrival[1] = jumpSystem->m_SystemID;
        OnNpcSystemEnter(arrival);
        it->state = JUMPER_IN_SYSTEM;
    }
    m_JumpPending = 0;
    m_JumpTimer = -1.0f;
}

// FUN_06f14c10. Without a player state retail leaves the selection kind and the orientation
// unset (stack garbage); the port starts them at 0 / identity.
void CMissionObject::PlaceJumpersAtLaunch(unsigned int const* parms)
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
        pub::SpaceObj::GetType(parms[3], type);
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
            pub::SpaceObj::GetLocation(parms[3], position, orientation);
            position.z = position.z + 700.0f;
            kind = 0;
        }
        else if ((type & OBJ_JUMP_HOLE) != 0)
        {
            pub::SpaceObj::GetLocation(parms[3], position, orientation);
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
        pub::SpaceObj::GetRadius(parms[3], launchRadius, position);
        float npcRadius = 0.0f;
        unsigned int npcID = it->npc->m_SpaceObjID;
        Vector npcCentre;
        pub::SpaceObj::GetRadius(npcID, npcRadius, npcCentre);
        float const startRadius = launchRadius * 1.25f;
        pub::SpaceObj::PosSelectionType const selection =
            (pub::SpaceObj::PosSelectionType)kind;
        if (pub::SpaceObj::GetEmptyPos(parms[0], placement, startRadius, npcRadius, selection,
                                       position) != 0)
            continue;
        it->npc->Relocate(FindSystemInfo(&parms[0]), &position, &orientation);
        it->npc->CancelDirectives();
        unsigned int arrival[3];
        arrival[0] = it->npc->m_SpaceObjID;
        arrival[1] = parms[0];
        arrival[2] = parms[3];
        OnNpcSystemEnter(arrival);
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
    if (m_PlayerState->m_ShipObject == nullptr)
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
    nickname.length = 0;
    nickname.data[0] = '\0';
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
        bool member = false;
        std::list<unsigned int>::iterator idIt = npc->m_LabelIDs.begin();
        for (; idIt != npc->m_LabelIDs.end(); ++idIt)
        {
            if (*idIt == encIt->nicknameID.m_ID)
            {
                member = true;
                break;
            }
        }
        if (member)
            break;
    }
    if (encIt == m_RandEncs.end())
        return;

    npc->m_Longevity = 24.0f;
    std::list<MissionRandEncArm>::iterator armIt = encIt->arms.begin();
    for (; armIt != encIt->arms.end(); ++armIt)
    {
        if (armIt->formationRef == npc->m_FormationID)
            break;
    }
    if (armIt != encIt->arms.end())
    {
        npc->m_LabelIDs.push_back(armIt->id);
        armIt->memberIDs.push_back(npc->m_SpaceObjID);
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
        arm.formationRef = npc->m_FormationID;
        arm.id = nameB.m_ID;
        arm.memberIDs.push_back(npc->m_SpaceObjID);
        npc->m_LabelIDs.push_back(nameB.m_ID);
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

    if (npc != nullptr)
    {
        std::list<unsigned int>::iterator idIt = npc->m_LabelIDs.begin();
        for (; idIt != npc->m_LabelIDs.end(); ++idIt)
        {
            if (*idIt == *labelID)
                return true;
        }
    }
    if (solar != nullptr && solar->HasLabel(labelID))
        return true;
    if (loot != nullptr && loot->HasLabel(labelID))
        return true;
    return false;
}

// FUN_06f15df0.
bool CMissionObject::IsPlayerDead(unsigned int inPlayerID)
{
    std::vector<unsigned int>::iterator it = m_DeadPlayerIDs.begin();
    for (; it != m_DeadPlayerIDs.end(); ++it)
    {
        if (*it == inPlayerID)
            break;
    }
    return it != m_DeadPlayerIDs.end();
}

namespace
{
    // The 9 dwords of a rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }
}

// FUN_06f15e20.
void CMissionObject::SpawnMissionShipGroup(MissionShipGroup* group)
{
    Transform placement;
    placement.rotation = group->orientation;
    placement.translation = group->position;
    // Set when the record's formation is unknown; nothing is created then.
    bool noFormation = false;
    std::list<CContentNpcShipParams> blocks;

    std::vector<CMissionShip>::iterator ship = group->ships.begin();
    for (; ship != group->ships.end(); ++ship)
    {
        // A default block (FUN_06f33500).
        blocks.push_back(CContentNpcShipParams());
        CContentNpcShipParams* params = &blocks.back();

        NpcNameParams name;

        std::map<unsigned int, MsnNpc>::iterator npcIt = m_MissionNpcs.find(ship->m_NpcID.m_ID);
        if (npcIt == m_MissionNpcs.end())
        {
            // No such [NPC]: the new block is dropped again (the size test is retail's).
            if (!blocks.empty())
                blocks.pop_back();
            continue;
        }
        MsnNpc* npc = &npcIt->second;

        // The reputation handle of the block.
        if (ship->m_RandomName != 0)
        {
            // The gender from the [NPC] voice's roles (1, then 2), else from the faction
            // (FUN_06f319b0).
            if (npc->voice == 0)
            {
                PickNpcNameGender(npc->affiliation, &name);
            }
            else
            {
                VoiceProperties* voice = FindVoiceProperties(&npc->voice);  // FUN_06fa6e50
                if (voice == nullptr)
                    PickNpcNameGender(npc->affiliation, &name);
                else if (voice->SupportsRoles(1))                             // FUN_06fa6e30
                    name.gender = 1;
                else if (voice->SupportsRoles(2))
                    name.gender = 2;
                else
                    PickNpcNameGender(npc->affiliation, &name);
            }
            // BuildNpcName = FUN_06f319d0, CreateNpcNameReputation = FUN_06f31910.
            NpcNameRequest request;
            BuildNpcName(npc->affiliation, &request, &name, false);
            if (params->m_ReputationHandle != nullptr)
            {
                params->m_ReputationHandle->Release();
                params->m_ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &params->m_ReputationHandle);
        }
        else
        {
            // From the [NPC] block (FUN_06f31d40).
            if (params->m_ReputationHandle != nullptr)
            {
                params->m_ReputationHandle->Release();
                params->m_ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(npc, &params->m_ReputationHandle);
        }

        params->m_Nickname = ship->m_Nickname.data;

        // The npc_ship_arch from the mission's own table (+0x198, FUN_06f32480 +
        // FUN_06f348f0), else from npcships.ini (FUN_06f34a40).
        NpcShipArch* arch = FindNpcShipArch(&npc->npcShipArch.m_ID, &m_NpcShipArchs);
        if (arch != nullptr)
        {
            ApplyNpcShipArch(params, arch, nullptr, nullptr);
        }
        else if (!ApplyNpcShipArchByID(params, &npc->npcShipArch.m_ID, nullptr, nullptr))
        {
            // Unknown arch: the block is erased and the ship skipped.
            blocks.pop_back();
            continue;
        }

        params->m_Voice = npc->voice;
        params->m_CommCostume.m_PartIDs[0] = npc->appearance.m_PartIDs[0];
        params->m_CommCostume.m_PartIDs[1] = npc->appearance.m_PartIDs[1];
        params->m_CommCostume.m_PartIDs[2] = npc->appearance.m_PartIDs[2];
        params->m_CommCostume.m_PartIDs[3] = npc->appearance.m_PartIDs[3];
        params->m_CommCostume.m_AccessoryCount = npc->appearance.m_AccessoryCount;
        for (int index = 0; index < (int)params->m_CommCostume.m_AccessoryCount; ++index)
            params->m_CommCostume.m_AccessoryIDs[index] = npc->appearance.m_AccessoryIDs[index];

        // No head or no voice: the faction's picks (costume FUN_06f4f430, voice FUN_06f4f620)
        // with the name's gender.
        if ((npc->appearance.m_PartIDs[0] & ID_VALUE_MASK) == 0 || (npc->voice & ID_VALUE_MASK) == 0)
        {
            CFactionProps* faction = GetFactionProps(&npc->affiliation);
            if (faction != nullptr)
            {
                if ((npc->appearance.m_PartIDs[0] & ID_VALUE_MASK) == 0)
                    faction->PickSpaceCostume(name.gender, &params->m_CommCostume);
                if ((npc->voice & ID_VALUE_MASK) == 0)
                    faction->PickVoice((unsigned int)name.gender, &params->m_Voice);
            }
        }

        Transform local;
        TransformSetIdentity(local);
        if (group->relPos == 0)
        {
            local.rotation = group->orientation;
            local.translation = group->position;
        }
        else
        {
            // The anchor: the player's ship or the NPC named by rel_pos; identity and zero when
            // there is none.
            Transform anchor;
            TransformSetIdentity(anchor);
            CContentSpaceObj* anchorObject = nullptr;
            if (_stricmp(group->relPosObj.data, "Player") == 0)
            {
                if (FindContentPlayerState(m_PlayerID) != nullptr)
                    anchorObject = m_PlayerState->m_ShipObject;
            }
            else
            {
                anchorObject = FindNpcByName(&group->relPosObj);
            }
            if (anchorObject != nullptr)
            {
                // FUN_06eb70f0 / FUN_06eb7130.
                Vector anchorPosition;
                anchorObject->GetPosition(&anchorPosition);
                anchor.translation = anchorPosition;
                Matrix anchorOrientation;
                anchorObject->GetOrientation(&anchorOrientation);
                CopyRotation(&anchor.rotation, &anchorOrientation);
            }

            if (group->orientationFlag == 0)
            {
                // FUN_06f243d0: placed at the heading / range, facing away from the anchor.
                PlaceFacingAnchor(&anchor, &group->relPosHeading, &group->relPosRange, &local);
            }
            else
            {
                // The position only (TransformXform is slot +0x28); the rotation stays
                // identity.
                Vector offset;
                offset.x = (float)(std::cos((double)group->relPosHeading) *
                                              group->relPosRange);
                offset.y = 0.0f;
                offset.z = (float)(-(std::sin((double)group->relPosHeading) *
                                                group->relPosRange));
                Vector position;
                ContentMathEngine()->TransformXform(position, anchor, offset);
                local.translation = position;
            }
        }

        // A ship with a positive radius (DAT_06fb444c) is moved to an empty spot when its
        // position is taken.
        if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
            if (playerSystem != nullptr && ship->m_Radius > 0.0f)
            {
                unsigned int systemID = playerSystem->m_SystemID;
                Vector position;
                position = local.translation;
                bool empty = true;
                pub::SpaceObj::IsPosEmpty(systemID, position, ship->m_Radius, empty);
                if (!empty)
                {
                    Transform base;
                    base.rotation = local.rotation;
                    base.translation = position;
                    pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
                    pub::SpaceObj::GetEmptyPos(systemID, base, ship->m_Radius, ship->m_Radius, selection,
                                               position);
                    local.translation = position;
                }
            }
        }

        // The first ship's placement becomes the formation's.
        if (ship == group->ships.begin())
            placement = local;

        params->m_Position = local.translation;
        params->m_Orientation = local.rotation;
        params->m_CreationType = NPC_CREATION_MISSION;
        params->m_ControllerID = m_ControllerID;
        params->m_LabelIDs = ship->m_LabelIDs;
        params->m_DockIndex = group->arrivalDockIndex;
        // Retail assigns the vector inline (same 8-byte pairs).
        params->m_Cargo.clear();
        std::vector<MissionShipCargo>::iterator cargo = ship->m_Cargo.begin();
        for (; cargo != ship->m_Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.goodID = cargo->goodID;
            desc.count = (unsigned int)cargo->count;
            params->m_Cargo.push_back(desc);
        }
        params->m_Priority = ship->m_Priority;
        params->m_HitPoints = ship->m_HitPoints;

        // The first mission ship slot of that nickname takes this slot's jumper flag.
        CMissionShip* named = FindMissionShip(&params->m_Nickname);
        if (named != nullptr)
            named->m_Jumper = ship->m_Jumper;

        // "init_objectives": the [ObjList]'s directives (+0x100; FUN_06f20230 inlined).
        std::map<unsigned int, MissionDirectiveList>::iterator objList =
            m_ObjLists.find(ship->m_InitObjectives.m_ID);
        if (objList != m_ObjLists.end())
            params->m_Directives = objList->second;

        // "init_metabehavior": the directives are dropped and the [MetaBehavior]'s first
        // object becomes the block's guide description. Retail reads the first node's value
        // without an empty test.
        std::map<unsigned int, MissionMetaBehaviorList>::iterator meta =
            m_MetaBehaviors.find(ship->m_InitMetaBehavior.m_ID);
        if (!(meta != m_MetaBehaviors.end()))
            continue;

        params->m_Directives.Clear();                                         // FUN_06ed2a00
        CGuideDescBase* desc = meta->second.items.front();
        if (params->m_GuideDesc == desc)
            continue;

        if (params->m_GuideDesc != nullptr)
        {
            params->m_GuideDesc->Release();
            params->m_GuideDesc = nullptr;
        }
        params->m_GuideDesc = desc;
        if (desc != nullptr)
            desc->AddRef();
    }

    // A named formation lays the blocks out around the placement (FUN_06f66c80; retail looks
    // the formation up twice); an unknown one stops the creation.
    if (!group->formation.IsEmpty())
    {
        if (FindFormation(&group->formation.m_ID) != nullptr)
            PlaceFormationBlocks(&blocks, FindFormation(&group->formation.m_ID), &placement);
        else
            noFormation = true;
    }

    // The dock target: the record's +0xdc, or the "arrival_obj" solar.
    unsigned int dockTarget = group->arrivalObjID;
    if (group->arrivalObj.length != 0)
        dockTarget = GetSolarID(&group->arrivalObj);

    // CreateNpcShips (TU58 FUN_06f73810) in the record's system, else in the player's.
    if (group->system != nullptr)
    {
        if (!noFormation)
            group->system->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
    else if (FindContentPlayerState(m_PlayerID) != nullptr)
    {
        CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
        if (playerSystem != nullptr && !noFormation)
            playerSystem->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
}

// FUN_06f169a0.
bool CMissionObject::SpawnMissionSolarRecord(MissionSolar* solar)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return false;
    CSystemInfo* system = m_PlayerState->GetSystemRecord();
    if (system == nullptr)
        return false;

    // The SolarInfo template.
    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    info.orientation.e[0][0] = 1.0f;
    info.orientation.e[1][1] = 1.0f;
    info.orientation.e[2][2] = 1.0f;
    info.vibeGroupID = -1;
    info.visitValue = 1;
    info.hitPts = -1;

    // The record's id is its nickname id.
    CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
    std::strcpy(info.nickname, solar->m_Nickname.data);
    solar->m_SpaceObjID = pub::GetNicknameID(info.nickname);
    info.controllerID = m_ControllerID;
    info.solarArchID = solar->m_ArchetypeID;
    info.systemID = playerSystem != nullptr ? playerSystem->m_SystemID : 0;

    // A solar with a positive radius whose record position is taken moves to an empty spot.
    // Retail quirk: the gender slot below shares its stack dword with System, and the
    // GetEmptyPos branch stores its PosSelectionType 3 there. PickGender (FUN_06f4f7c0)
    // overwrites it only when the faction has voices, so otherwise PickSpaceCostume compares
    // this leftover (a heap pointer or 3) with the costume genders (0/1/2) and never matches.
    int genderSlot = (int)reinterpret_cast<uintptr_t>(system);
    Vector position = solar->m_Position;
    if (playerSystem != nullptr && solar->m_Radius > 0.0f)
    {
        unsigned int const systemID = system->m_SystemID;
        bool empty = true;
        pub::SpaceObj::IsPosEmpty(systemID, solar->m_Position, solar->m_Radius, empty);
        if (!empty)
        {
            Transform base;
            base.rotation = solar->m_Orientation;
            base.translation = solar->m_Position;
            pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
            genderSlot = (int)selection;
            pub::SpaceObj::GetEmptyPos(systemID, base, solar->m_Radius, solar->m_Radius, selection,
                                       position);
        }
    }

    info.position = position;
    info.loadoutID = solar->m_LoadoutID;
    info.vibeGroupID = (int)solar->m_VibeGroupID;
    info.orientation = solar->m_Orientation;
    info.dockingBaseID = solar->m_BaseID;
    info.visitValue = solar->m_Visit;
    info.costumeHead = solar->m_SpaceCostume.m_PartIDs[0];
    info.costumeBody = solar->m_SpaceCostume.m_PartIDs[1];
    info.costumeLeftHand = solar->m_SpaceCostume.m_PartIDs[2];
    info.costumeRightHand = solar->m_SpaceCostume.m_PartIDs[3];
    info.costumeAccessoryCount = (int)solar->m_SpaceCostume.m_AccessoryCount;
    for (int index = 0; index < info.costumeAccessoryCount; ++index)
        info.costumeAccessory[index] = solar->m_SpaceCostume.m_AccessoryIDs[index];
    info.voiceID = solar->m_VoiceID;

    {
        FmtStr empty;
        pub::Reputation::Alloc(info.vibeGroupID, solar->m_Name, empty);
    }
    pub::Reputation::SetAffiliation(info.vibeGroupID, solar->m_Faction);

    // No head or no voice: the faction's picks, starting from GenderSlot (see above).
    if ((solar->m_SpaceCostume.m_PartIDs[0] & ID_VALUE_MASK) == 0 || (solar->m_VoiceID & ID_VALUE_MASK) == 0)
    {
        CFactionProps* faction = GetFactionProps(&solar->m_Faction);
        if (faction != nullptr)
        {
            int gender = genderSlot;
            faction->PickGender(&gender);
            if ((solar->m_SpaceCostume.m_PartIDs[0] & ID_VALUE_MASK) == 0)
            {
                // Retail passes &Info+0x40, which is laid out as a Costume; the pick writes it
                // only on success, so the copy round trip leaves Info as it was otherwise.
                Costume infoCostume;
                infoCostume.m_PartIDs[0] = info.costumeHead;
                infoCostume.m_PartIDs[1] = info.costumeBody;
                infoCostume.m_PartIDs[2] = info.costumeLeftHand;
                infoCostume.m_PartIDs[3] = info.costumeRightHand;
                for (int index = 0; index < 8; ++index)
                    infoCostume.m_AccessoryIDs[index] = info.costumeAccessory[index];
                infoCostume.m_AccessoryCount = (unsigned int)info.costumeAccessoryCount;
                faction->PickSpaceCostume(gender, &infoCostume);
                info.costumeHead = infoCostume.m_PartIDs[0];
                info.costumeBody = infoCostume.m_PartIDs[1];
                info.costumeLeftHand = infoCostume.m_PartIDs[2];
                info.costumeRightHand = infoCostume.m_PartIDs[3];
                info.costumeAccessoryCount = (int)infoCostume.m_AccessoryCount;
                for (int index = 0; index < 8; ++index)
                    info.costumeAccessory[index] = infoCostume.m_AccessoryIDs[index];
            }
            if ((solar->m_VoiceID & ID_VALUE_MASK) == 0)
                faction->PickVoice((unsigned int)gender, &info.voiceID);
        }
    }

    if (pub::SpaceObj::CreateSolar(solar->m_SpaceObjID, info) != 0)
        return false;

    pub::AI::CSetPersonalityParams op;
    op.m_StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    op.m_DirectiveCallbackObject = nullptr;
    op.m_ContentCallbackObject = nullptr;
    if (solar->m_Pilot != 0)
    {
        op.m_SetPersonality = 1;
        op.m_Value = solar->m_Personality;
    }
    pub::AI::SubmitState(solar->m_SpaceObjID, &op);
    solar->m_Spawned = 1;

    std::list<unsigned int>::iterator label = solar->m_LabelIDs.begin();
    for (; label != solar->m_LabelIDs.end(); ++label)
        m_LabelObjects.insert(std::make_pair(*label, solar->m_SpaceObjID));

    // [Invulnerables] rows of this nickname (strcmp).
    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(solar->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(solar->m_SpaceObjID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
    }

    // [Decloaked] rows of this nickname.
    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(solar->m_Nickname.data, decIt->data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.equipID = 0;
        pub::SpaceObj::ActivateEquipment(solar->m_SpaceObjID, &equipInfo);
    }

    // A [MarkObj] name equal to the nickname.
    std::list<FixedString<0x30>>::iterator markIt = m_MarkObjNames.begin();
    for (; markIt != m_MarkObjNames.end(); ++markIt)
    {
        if (std::strcmp(markIt->data, solar->m_Nickname.data) == 0)
            break;
    }
    if (markIt != m_MarkObjNames.end())
        pub::Player::MarkObj(m_PlayerID, solar->m_SpaceObjID, 1);

    // AddMissionObject = FUN_06f743e0.
    playerSystem->AddMissionObject(solar->m_SpaceObjID);
    return true;
}

// FUN_06f16fa0.
void CMissionObject::SpawnMissionLoot(MissionLoot* loot)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (m_PlayerState->GetSystemRecord() == nullptr)
        return;

    loot->m_Info.systemID = m_PlayerState->GetSystemRecord()->m_SystemID;
    loot->m_Info.canAITractor = 0;
    loot->m_Info.mission = loot->m_CannotJettison;

    int result;
    if (loot->m_RelPos != 0)
    {
        // The anchor (GetLabelObjectID inlined); none: nothing is created.
        unsigned int anchor = 0;
        if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->m_ShipObject != nullptr)
        {
            anchor = GetLabelShipID(&loot->m_RelPosObj);
            if ((anchor & ID_VALUE_MASK) == 0)
            {
                anchor = GetLootID(&loot->m_RelPosObj);
                if ((anchor & ID_VALUE_MASK) == 0)
                    anchor = GetSolarID(&loot->m_RelPosObj);
            }
        }
        if ((anchor & ID_VALUE_MASK) == 0)
            return;
        Vector anchorPosition;
        Matrix anchorOrientation;
        if (pub::SpaceObj::GetLocation(anchor, anchorPosition, anchorOrientation) != 0)
            return;
        loot->m_Info.position.x = anchorPosition.x + loot->m_RelPosOffset.x;
        loot->m_Info.position.y = anchorPosition.y + loot->m_RelPosOffset.y;
        loot->m_Info.position.z = anchorPosition.z + loot->m_RelPosOffset.z;
        result = pub::SpaceObj::CreateLoot(loot->m_SpaceObjID, loot->m_Info);
    }
    else
    {
        result = pub::SpaceObj::CreateLoot(loot->m_SpaceObjID, loot->m_Info);
    }
    if (result != 0)
        return;

    loot->m_Spawned = 1;
    std::list<unsigned int>::iterator label = loot->m_LabelIDs.begin();
    for (; label != loot->m_LabelIDs.end(); ++label)
        m_LabelObjects.insert(std::make_pair(*label, loot->m_SpaceObjID));

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(loot->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(loot->m_SpaceObjID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
    }
}

// FUN_06f171e0.
bool CMissionObject::SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement)
{
    bool result = false;
    std::list<MissionSolar>::iterator solar = m_MissionSolars.begin();
    for (; solar != m_MissionSolars.end(); ++solar)
    {
        // Every record of that nickname, not only the first.
        if (_stricmp(solar->m_Nickname.data, name->data) != 0)
            continue;
        // A given placement replaces the record's transform for the spawn only.
        Vector const savedPosition = solar->m_Position;
        Matrix const savedOrientation = solar->m_Orientation;
        if (placement != nullptr)
        {
            solar->m_Position = placement->translation;
            solar->m_Orientation = placement->rotation;
        }
        result = SpawnMissionSolarRecord(&*solar);
        solar->m_Position = savedPosition;
        solar->m_Orientation = savedOrientation;
    }
    return result;
}

// FUN_06f171a0 (TU58 FUN_06f746f0). The cached player state is not null-tested.
void CMissionObject::DestroyMissionObjects()
{
    std::list<MissionSolar>::iterator it = m_MissionSolars.begin();
    for (; it != m_MissionSolars.end(); ++it)
        it->m_Spawned = 0;
    CSystemInfo* system = m_PlayerState->GetSystemRecord();
    if (system != nullptr)
        system->DestroyMissionObjects();
}

// The prefix of FUN_06f14780.
void CMissionObject::RegisterNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    unsigned int npcID = npc->m_SpaceObjID;
    m_NpcObjects.emplace(npcID, npc);

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(npc->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(npcID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
    }

    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(npc->m_Nickname.data, decIt->data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.equipID = 0;
        pub::SpaceObj::ActivateEquipment(npcID, &equipInfo);
    }
}

// ---------------------------------------------------------------------------------------
// LoadMission (slot 25, FUN_06f172f0) and its records
// ---------------------------------------------------------------------------------------

// ContentMathEngine() (DAT_06fd070c) is defined above SpawnMissionShipGroup.

namespace
{
    // FmtStr::destroy, then its six dwords zeroed.
    void ResetMissionFmtStr(FmtStr& text)
    {
        text.Destroy();
        text.m_Head = nullptr;
        text.m_MadLibID = 0;
        for (int index = 0; index < FmtStr::KIND_COUNT; ++index)
            text.m_ValueIndex[index] = 0;
    }

    // The orientation keys of FUN_06f172f0 and FUN_06f18eb0: values read in the order 2, 1,
    // 0, 3 (W v0, X v1, Y v2, Z v3), scaled by 1 / FUN_06f18be0 (x87 sum W^2 + X^2 + Y^2 + Z^2)
    // with each product stored as float.
    void ReadMissionOrientation(INIReader* reader, Matrix* outMatrix)
    {
        float const y = reader->GetValueFloat(2);
        float const x = reader->GetValueFloat(1);
        float const w = reader->GetValueFloat(0);
        float const z = reader->GetValueFloat(3);
        double const length = std::sqrt((double)w * w + (double)x * x +
                                        (double)y * y + (double)z * z);
        double const inverse = 1.0 / length;
        Quaternion quat;
        quat.w = (float)(w * inverse);
        quat.x = (float)(x * inverse);
        quat.y = (float)(y * inverse);
        quat.z = (float)(z * inverse);
        ContentMathEngine()->QuaternionToMatrix(*outMatrix, quat);
    }

    // [MsnLoot] values, written into the list's new last record.
    void LoadMissionLootValues(INIReader* reader, MissionLoot* loot)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                loot->m_Nickname = reader->GetValueString(0);
                loot->m_LabelIDs.push_back(CreateID(loot->m_Nickname.data));
            }
            else if (reader->IsValue("archetype"))
            {
                FixedString<0x40> name;
                name = reader->GetValueString(0);
                pub::GetEquipmentID(loot->m_Info.equipArchID, name.data);
            }
            else if (reader->IsValue("string_id"))
            {
                loot->m_Info.nameID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("position"))
            {
                loot->m_Info.position.x = reader->GetValueFloat(0);
                loot->m_Info.position.y = reader->GetValueFloat(1);
                loot->m_Info.position.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("rel_pos_obj"))
            {
                loot->m_RelPosObj = reader->GetValueString(0);
                loot->m_RelPos = 1;
            }
            else if (reader->IsValue("rel_pos_offset"))
            {
                loot->m_RelPosOffset.x = reader->GetValueFloat(0);
                loot->m_RelPosOffset.y = reader->GetValueFloat(1);
                loot->m_RelPosOffset.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("orientation"))
            {
                Matrix rotation;
                ReadMissionOrientation(reader, &rotation);
                loot->m_Info.orientation = rotation;
            }
            else if (reader->IsValue("velocity"))
            {
                loot->m_Info.velocity.x = reader->GetValueFloat(0);
                loot->m_Info.velocity.y = reader->GetValueFloat(1);
                loot->m_Info.velocity.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("angular_velocity"))
            {
                loot->m_Info.angularVelocity.x = reader->GetValueFloat(0);
                loot->m_Info.angularVelocity.y = reader->GetValueFloat(1);
                loot->m_Info.angularVelocity.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("equip_amount"))
            {
                loot->m_Info.units = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("health"))
            {
                loot->m_Info.hitPtsScale = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("label"))
            {
                loot->m_LabelIDs.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("can_jettison"))
            {
                loot->m_CannotJettison = reader->GetValueBool(0) ? 0 : 1;
            }
        }
    }

    // The [MsnSolar] orientation key inlines its own normalisation, which differs in x87
    // order: the sum runs W^2 + Z^2 + Y^2 + X^2 and 1 / length is stored as float before the
    // products.
    void ReadMissionSolarOrientation(INIReader* reader, Matrix* outMatrix)
    {
        float const y = reader->GetValueFloat(2);
        float const x = reader->GetValueFloat(1);
        float const w = reader->GetValueFloat(0);
        float const z = reader->GetValueFloat(3);
        double const sum = (double)w * w + (double)z * z +
                           (double)y * y + (double)x * x;
        float const inverse = (float)(1.0 / std::sqrt(sum));
        Quaternion quat;
        quat.w = (float)((double)w * inverse);
        quat.x = (float)((double)inverse * x);
        quat.y = (float)((double)inverse * y);
        quat.z = (float)((double)inverse * z);
        ContentMathEngine()->QuaternionToMatrix(*outMatrix, quat);
    }

    // [MsnSolar] values. The nickname, faction, archetype, loadout, base and label keys read the
    // value with the no-index get_value_string (IAT 06fb3054).
    void LoadMissionSolarValues(INIReader* reader, MissionSolar* solar)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                solar->m_Nickname = reader->GetValueString();
                solar->m_LabelIDs.push_back(CreateID(solar->m_Nickname.data));
            }
            else if (reader->IsValue("position"))
            {
                // Read in the order 1, 0, 2.
                float const y = reader->GetValueFloat(1);
                float const x = reader->GetValueFloat(0);
                float const z = reader->GetValueFloat(2);
                solar->m_Position = {x, y, z};
            }
            else if (reader->IsValue("orientation"))
            {
                ReadMissionSolarOrientation(reader, &solar->m_Orientation);
            }
            else if (reader->IsValue("faction"))
            {
                pub::Reputation::GetReputationGroup(solar->m_Faction, reader->GetValueString());
            }
            else if (reader->IsValue("string_id"))
            {
                solar->m_Name.BeginMadLib((unsigned int)reader->GetValueInt(0));
                solar->m_Name.EndMadLib();
            }
            else if (reader->IsValue("pilot"))
            {
                // Only when FUN_06f3e020 returns exactly 1.
                unsigned int pilotID = CreateID(reader->GetValueString(0));
                if (GetPilotPersonality(&pilotID, &solar->m_Personality))
                    solar->m_Pilot = 1;
            }
            else if (reader->IsValue("archetype"))
            {
                solar->m_ArchetypeID = pub::GetNicknameID(reader->GetValueString());
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(solar->m_LoadoutID, reader->GetValueString());
            }
            else if (reader->IsValue("system"))
            {
                pub::GetSystemID(solar->m_SystemID, reader->GetValueString(0));
            }
            else if (reader->IsValue("base"))
            {
                pub::GetBaseID(solar->m_BaseID, reader->GetValueString());
            }
            else if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(solar->m_VoiceID, reader->GetValueString(0));
            }
            else if (reader->IsValue("radius"))
            {
                solar->m_Radius = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("label"))
            {
                solar->m_LabelIDs.push_back(CreateID(reader->GetValueString()));
            }
            else if (reader->IsValue("costume"))
            {
                ParseSpaceCostume(&solar->m_SpaceCostume, reader);
            }
            else if (reader->IsValue("visit"))
            {
                if (_stricmp(reader->GetValueString(0), "unknowable") == 0)
                    solar->m_Visit = 0x80;
            }
        }
    }

    // [Mission] values.
    void LoadMissionHeaderValues(INIReader* reader, CMissionObject* mission)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("mission_title"))
            {
                mission->m_MissionTitle.BeginMadLib((unsigned int)reader->GetValueInt(0));
                mission->m_MissionTitle.EndMadLib();
            }
            else if (reader->IsValue("mission_offer"))
            {
                mission->m_MissionOffer.BeginMadLib((unsigned int)reader->GetValueInt(0));
                mission->m_MissionOffer.EndMadLib();
            }
            else if (reader->IsValue("reward"))
            {
                mission->m_Reward = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("npc_ship_file"))
            {
                // OpenContentDataINI (FUN_06f24280) is not tested; LoadNpcShipArchs =
                // FUN_06f32510.
                INIReader npcShipReader;
                OpenContentDataINI(reader->GetValueString(0), &npcShipReader);
                LoadNpcShipArchs(&npcShipReader, &mission->m_NpcShipArchs);
                npcShipReader.Close();
            }
        }
    }

    // FUN_06f18eb0: the values of one [MsnShip]/[MsnFormation] section into Group, the new last
    // record of Groups (+0xb8). The template ship slot is appended first and Current is that
    // slot; "formation" and "ship" drop it (Current = null). The keys that write through Current
    // have no null test (retail neither).
    void LoadMissionShipValues(INIReader* reader, MissionShipGroup* group,
                               std::list<MissionShipGroup>* groups)
    {
        group->ships.push_back(CMissionShip());
        CMissionShip* current = &group->ships.back();
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                group->nickname = reader->GetValueString();
                current->m_Nickname = group->nickname.data;
                unsigned int const nicknameID = CreateID(reader->GetValueString());
                current->m_LabelIDs.push_back(nicknameID);
            }
            else if (reader->IsValue("npc"))
            {
                current->m_NpcID.m_ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("random_name"))
            {
                current->m_RandomName = reader->GetValueBool(0) ? 1 : 0;
            }
            else if (reader->IsValue("label"))
            {
                current->m_LabelIDs.push_back(CreateID(reader->GetValueString()));
            }
            else if (reader->IsValue("init_objectives"))
            {
                // Only while +0x64 is empty.
                if (current->m_InitMetaBehavior.IsEmpty())
                    current->m_InitObjectives.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("init_metabehavior"))
            {
                // Only while +0x54 is empty.
                if (current->m_InitObjectives.IsEmpty())
                    current->m_InitMetaBehavior.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("jumper"))
            {
                unsigned char const jumper = reader->GetValueBool(0) ? 1 : 0;
                current->m_Jumper = jumper;
                current->m_OriginalJumpFlag = jumper;
            }
            else if (reader->IsValue("cargo"))
            {
                // A failed GetGoodID skips the key; the count is read as a float.
                unsigned int goodID;
                if (pub::GetGoodID(goodID, reader->GetValueString(0)) == 0)
                {
                    MissionShipCargo entry;
                    entry.goodID = goodID;
                    entry.count = (int)reader->GetValueFloat(1);
                    current->m_Cargo.insert(current->m_Cargo.end(), 1, entry);
                }
            }
            else if (reader->IsValue("hit_points"))
            {
                int const hitPoints = reader->GetValueInt(0);
                current->m_HitPoints = hitPoints;
                current->m_OriginalHitPoints = hitPoints;
            }
            else if (reader->IsValue("radius"))
            {
                current->m_Radius = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("system"))
            {
                // Only a found record is stored.
                unsigned int systemID;
                if (pub::GetSystemID(systemID, reader->GetValueString(0)) == 0)
                {
                    CSystemInfo* system = FindSystemInfo(&systemID);
                    if (system != nullptr)
                        group->system = system;
                }
            }
            else if (reader->IsValue("position"))
            {
                // Read in the order 1, 0, 2.
                float const y = reader->GetValueFloat(1);
                float const x = reader->GetValueFloat(0);
                float const z = reader->GetValueFloat(2);
                group->position = {x, y, z};
            }
            else if (reader->IsValue("rel_pos"))
            {
                // The heading is in degrees (DAT_06fb6060 = pi/180).
                group->relPos = 1;
                group->relPosHeading = reader->GetValueFloat(0) * 0.0174532925f;
                group->relPosObj = reader->GetValueString(1);
                if (!reader->IsValueEmpty(2))
                    group->relPosRange = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("orientation"))
            {
                // The [MsnSolar] normalisation, not the [MsnLoot] one.
                group->orientationFlag = 1;
                Matrix rotation;
                ReadMissionSolarOrientation(reader, &rotation);
                group->orientation = rotation;
            }
            else if (reader->IsValue("arrival_obj"))
            {
                // Every slot's radius is zeroed.
                std::vector<CMissionShip>::iterator shipIt = group->ships.begin();
                for (; shipIt != group->ships.end(); ++shipIt)
                    shipIt->m_Radius = 0.0f;
                group->arrivalObj = reader->GetValueString(0);
                if (!reader->IsValueEmpty(1))
                    group->arrivalDockIndex = reader->GetValueInt(1);
            }
            else if (reader->IsValue("formation"))
            {
                if (current != nullptr)
                {
                    group->ships.pop_back();
                    current = nullptr;
                }
                group->formation.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("ship"))
            {
                if (current != nullptr)
                {
                    group->ships.pop_back();
                    current = nullptr;
                }
                FixedString<0x30> shipName;
                shipName = reader->GetValueString(0);
                // The first record of Groups with that name (strcmp) gives a copy of its first
                // slot, then leaves the list.
                std::list<MissionShipGroup>::iterator it = groups->begin();
                for (; it != groups->end(); ++it)
                {
                    if (std::strcmp(shipName.data, it->nickname.data) == 0)
                        break;
                }
                if (it == groups->end())
                    continue;
                {
                    CMissionShip const copy(it->ships.front());
                    group->ships.insert(group->ships.end(), 1, copy);
                }
                groups->erase(it);
            }
        }
    }
}

// The stack template in FUN_06f172f0.
MissionLoot::MissionLoot()
    : m_SpaceObjID(0)
    , m_Spawned(0)
    , m_RelPos(0)
    , Field_0xe8(0)
    , m_SubObjID(SUBOBJ_ID_NONE)
    , m_CannotJettison(0)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    // FUN_06f18c10. Retail does not write LootInfo +0x62/+0x63.
    std::memset(&m_Info, 0, sizeof(m_Info));
    m_Info.orientation.e[0][0] = 1.0f;
    m_Info.orientation.e[1][1] = 1.0f;
    m_Info.orientation.e[2][2] = 1.0f;
    m_Info.canAITractor = 1;
    m_Info.mission = 0;
    m_RelPosObj.length = 0;
    m_RelPosObj.data[0] = '\0';
    m_RelPosOffset = {0.0f, 0.0f, 0.0f};
}

// The stack template in FUN_06f172f0.
MissionSolar::MissionSolar()
    : m_SpaceObjID(0)
    , m_Spawned(0)
    , m_Pilot(0)
    , m_Radius(150.0f)
    , m_ArchetypeID(0)
    , m_SystemID(0)
    , m_LoadoutID(0)
    , m_VibeGroupID(-1)
    , m_Faction(0xffffffff)
    , m_BaseID(0)
    , m_VoiceID(0)
    , m_CostumeID(0)
    , m_Visit(0)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    std::memset(&m_Orientation, 0, sizeof(m_Orientation));
    m_Orientation.e[0][0] = 1.0f;
    m_Orientation.e[1][1] = 1.0f;
    m_Orientation.e[2][2] = 1.0f;
    m_Position = {0.0f, 0.0f, 0.0f};
    // FUN_06eac5b0 leaves the accessories as they are.
    m_SpaceCostume.m_PartIDs[0] = 0;
    m_SpaceCostume.m_PartIDs[1] = 0;
    m_SpaceCostume.m_PartIDs[2] = 0;
    m_SpaceCostume.m_PartIDs[3] = 0;
    m_SpaceCostume.m_AccessoryCount = 0;
}

// MissionDirectiveList's bodies (FUN_06f20230 copy, FUN_06ed2a00 Clear) are in
// ObjListDirective.h.

// FUN_06f20230 (the same body as the directive list copy).
MissionMetaBehaviorList::MissionMetaBehaviorList(MissionMetaBehaviorList const& other)
    : items(other.items)
{
    std::list<CMetaBehavior*>::iterator it = items.begin();
    for (; it != items.end(); ++it)
        (*it)->AddRef();
}

// Inlined in FUN_06f172f0 and the +0x114 node value dtor (FUN_06f1e120).
MissionMetaBehaviorList::~MissionMetaBehaviorList()
{
    std::list<CMetaBehavior*>::iterator it = items.begin();
    for (; it != items.end(); ++it)
        (*it)->Release();
    items.clear();
}

// The template in FUN_06f18eb0.
CMissionShip::CMissionShip()
    : m_Jumper(0)
    , m_OriginalJumpFlag(0)
    , m_Priority(0)
    , m_RandomName(0)
    , m_HitPoints(-1)
    , m_OriginalHitPoints(-1)
    , m_Radius(7.0f)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    m_NpcID.Clear();
    m_InitObjectives.Clear();
    m_InitMetaBehavior.Clear();
}

// FUN_06ed2a60. The unwind states follow the member order.
CMissionShip::CMissionShip(CMissionShip const& other)
    : m_Nickname(other.m_Nickname)
    , m_NpcID(other.m_NpcID)
    , m_LabelIDs(other.m_LabelIDs)
    , m_Jumper(other.m_Jumper)
    , m_OriginalJumpFlag(other.m_OriginalJumpFlag)
    , m_Priority(other.m_Priority)
    , m_RandomName(other.m_RandomName)
    , m_InitObjectives(other.m_InitObjectives)
    , m_Directives(other.m_Directives)
    , m_InitMetaBehavior(other.m_InitMetaBehavior)
    , m_Guide(other.m_Guide)
    , m_Cargo(other.m_Cargo)
    , m_HitPoints(other.m_HitPoints)
    , m_OriginalHitPoints(other.m_OriginalHitPoints)
    , m_Radius(other.m_Radius)
{
}

// FUN_06ed34e0.
CMissionShip& CMissionShip::operator=(CMissionShip const& other)
{
    m_Nickname = other.m_Nickname.data;
    m_NpcID = other.m_NpcID;
    if (&m_LabelIDs != &other.m_LabelIDs)
        m_LabelIDs = other.m_LabelIDs;
    m_Jumper = other.m_Jumper;
    m_OriginalJumpFlag = other.m_OriginalJumpFlag;
    m_Priority = other.m_Priority;
    m_RandomName = other.m_RandomName;
    m_InitObjectives = other.m_InitObjectives;
    m_Directives = other.m_Directives;
    m_InitMetaBehavior = other.m_InitMetaBehavior;
    // No same-pointer test. The handle's raw stores do not touch the count.
    if (m_Guide.pointer != nullptr)
    {
        m_Guide.pointer->Release();
        m_Guide = nullptr;
    }
    m_Guide = other.m_Guide.pointer;
    if (m_Guide.pointer != nullptr)
        m_Guide.pointer->AddRef();
    m_Cargo = other.m_Cargo;
    m_HitPoints = other.m_HitPoints;
    m_OriginalHitPoints = other.m_OriginalHitPoints;
    m_Radius = other.m_Radius;
    return *this;
}

// FUN_06ed2c20: the body releases and clears the guide; the member handle is null by the time
// it is destroyed.
CMissionShip::~CMissionShip()
{
    if (m_Guide.pointer != nullptr)
    {
        m_Guide.pointer->Release();
        m_Guide = nullptr;
    }
}

// FUN_06f0e2d0. Retail writes the matrix and the position twice, with the same values.
MissionShipGroup::MissionShipGroup()
    : system(nullptr)
    , relPosHeading(0.0f)
    , relPosRange(2500.0f)
    , relPos(0)
    , orientationFlag(0)
    , arrivalObjID(0)
    , arrivalDockIndex(-1)
{
    nickname.length = 0;
    nickname.data[0] = '\0';
    std::memset(&orientation, 0, sizeof(orientation));
    orientation.e[0][0] = 1.0f;
    orientation.e[1][1] = 1.0f;
    orientation.e[2][2] = 1.0f;
    position = {0.0f, 0.0f, 0.0f};
    relPosObj.length = 0;
    relPosObj.data[0] = '\0';
    arrivalObj.length = 0;
    arrivalObj.data[0] = '\0';
    formation.Clear();
    formation.m_ID = CreateID("transport_liberty");
}

// FUN_06f172f0. Any other header is skipped.
void CMissionObject::LoadMission(INIReader* reader)
{
    reader->Reset();
    ResetMissionFmtStr(m_MissionTitle);
    ResetMissionFmtStr(m_MissionOffer);

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("MsnLoot"))
        {
            // The keys write the new last record.
            m_MissionLoots.push_back(MissionLoot());
            LoadMissionLootValues(reader, &m_MissionLoots.back());
        }
        else if (reader->IsHeader("MsnSolar"))
        {
            m_MissionSolars.push_back(MissionSolar());
            LoadMissionSolarValues(reader, &m_MissionSolars.back());
        }
        else if (reader->IsHeader("MsnShip") || reader->IsHeader("MsnFormation"))
        {
            m_MissionShips.push_back(MissionShipGroup());
            LoadMissionShipValues(reader, &m_MissionShips.back(), &m_MissionShips);
        }
        else if (reader->IsHeader("MsnRandEnc"))
        {
            // A stack record, copied to the end of +0x98 when the section is done.
            MissionRandEnc record;
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                {
                    record.nickname = reader->GetValueString(0);
                    record.nicknameID.m_ID = CreateID(reader->GetValueString(0));
                }
                else if (reader->IsValue("encounter_type"))
                {
                    // "TL_Attack" / "SP_Attack" replace both objects and the populator reads the
                    // rest of the section into the parameters (slot 4 +0x10). Any other type
                    // keeps the objects.
                    char const* type = reader->GetValueString(0);
                    char const* paramsName = nullptr;
                    char const* populatorName = nullptr;
                    if (_stricmp(type, "TL_Attack") == 0)
                    {
                        paramsName = "TLParams";
                        populatorName = "TLPzr";
                    }
                    else if (_stricmp(type, "SP_Attack") == 0)
                    {
                        paramsName = "SPParams";
                        populatorName = "SPPzr";
                    }
                    if (paramsName != nullptr)
                    {
                        if (record.params != nullptr)
                        {
                            record.params->Release();
                            record.params = nullptr;
                        }
                        CreateRandEncParams(paramsName, &record.params.pointer);   // FUN_06efb830
                        if (record.populator != nullptr)
                        {
                            record.populator->Release();
                            record.populator = nullptr;
                        }
                        CreateRandEncPopulator(populatorName, &record.populator.pointer);  // FUN_06efb980
                        record.populator->Parse(reader, record.params);
                    }
                    // Retail does this for every type and does not test the object.
                    record.params->m_Labels.push_back(record.nicknameID.m_ID);
                    record.params->m_Labels.push_back(ID_MISSION_RANDOM_ENCOUNTER);
                    record.params->m_ControllerID = m_ControllerID;
                    record.params->m_Player = m_PlayerState;
                }
            }
            m_RandEncs.push_back(record);
        }
        else if (reader->IsHeader("ObjList"))
        {
            // A duplicate id keeps the first list.
            MissionDirectiveList directives;
            IDString nickname;
            nickname.Clear();
            LoadObjList(reader, &directives.m_Items, &nickname.m_ID);
            m_ObjLists.insert(std::map<unsigned int, MissionDirectiveList>::value_type(nickname.m_ID,
                                                                                    directives));
        }
        else if (reader->IsHeader("MetaBehavior"))
        {
            // LoadMetaBehavior = FUN_06f065e0. A duplicate id keeps the first list.
            MissionMetaBehaviorList objects;
            IDString nickname;
            nickname.Clear();
            LoadMetaBehavior(reader, &objects.items, &nickname.m_ID);
            m_MetaBehaviors.insert(
                std::map<unsigned int, MissionMetaBehaviorList>::value_type(nickname.m_ID, objects));
        }
        else if (reader->IsHeader("Dialog"))
        {
            // The first value is read without a test and must be "nickname", else the section
            // is skipped. A duplicate id keeps the first dialog.
            reader->ReadValue();
            if (reader->IsValue("nickname"))
            {
                unsigned int dialogID = CreateID(reader->GetValueString(0));
                MissionDialog dialog;
                dialog.m_ControllerID = m_ControllerID;
                dialog.m_System = nullptr;
                dialog.Load(reader);
                g_MissionDialogs.insert(
                    std::map<unsigned int, MissionDialog>::value_type(dialogID, dialog));
            }
        }
        else if (reader->IsHeader("Mission"))
        {
            LoadMissionHeaderValues(reader, this);
        }
        else if (reader->IsHeader("NNObjective"))
        {
            // The first player record is not null-tested.
            LoadNNObjective(reader, this, &GetFirstPlayer()->m_Objectives);
        }
    }
}

// ---------------------------------------------------------------------------------------
// MissionNNPath (mission +0x21c)
// ---------------------------------------------------------------------------------------

namespace
{
    // The timer block FUN_06f1be20 inlines five times (ids from DAT_06fce76c).
    void StartNNPathTimer(MissionNNPath* path)
    {
        unsigned int const id = g_ContentNextUniqueID;
        g_ContentNextUniqueID = id + 1;
        path->m_TimerID = id;
        pub::Controller::TimerExpired timer;
        timer.param1 = id;
        timer.param2 = 0;
        pub::SetTimer(path->m_Mission->m_ControllerID, timer, 1.0f);
    }
}

// FUN_06f1be20 (GetLabelObjectID inlined twice). The cases that fall through rebuild, resend
// and restart the timer.
int MissionNNPath::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    if (m_Active == 0)
        return m_State;

    unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
    CMissionObject* owner = m_Mission;
    bool launched = false;
    switch (messageID)
    {
    case Message::BASE_EXIT:
        if (m_State == NN_PATH_TIMER_RUNNING && owner->m_PlayerID == parms[1] && (owner->m_PlayerID & ID_VALUE_MASK) != 0)
            m_State = NN_PATH_SUSPENDED;
        return m_State;

    case Message::TRADELANE_ENTER:
        if (m_State != NN_PATH_TIMER_RUNNING || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        if (parms[0] != owner->m_PlayerState->GetShipID() || (parms[0] & ID_VALUE_MASK) == 0)
            return m_State;
        m_State = NN_PATH_SUSPENDED;
        SendObjectives(true, false);
        return m_State;

    case Message::TRADELANE_EXIT:
        if (m_State != NN_PATH_SUSPENDED || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        if (parms[0] != owner->m_PlayerState->GetShipID() || (parms[0] & ID_VALUE_MASK) == 0)
            return m_State;
        StartNNPathTimer(this);
        m_State = NN_PATH_TIMER_RUNNING;
        return m_State;

    case Message::HEARTBEAT:
        if (m_State != NN_PATH_STARTED)
            return m_State;
        StartNNPathTimer(this);
        m_State = NN_PATH_HEARTBEAT_SEEN;
        return m_State;

    case Message::SPACE_ENTER:
        if (owner->m_PlayerID != parms[1] || (owner->m_PlayerID & ID_VALUE_MASK) == 0)
            return m_State;
        if (m_State == NN_PATH_SUSPENDED)
        {
            StartNNPathTimer(this);
            m_State = NN_PATH_TIMER_RUNNING;
        }
        if (owner->m_PlayerState->GetSystemID() == m_SystemID)
            m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
        launched = true;
        break;

    case Message::SPACE_EXIT:
        if (owner->m_PlayerID == parms[1] && (owner->m_PlayerID & ID_VALUE_MASK) != 0)
            m_TargetObjectID = 0;
        return m_State;

    case Message::SYSTEM_EXIT:
        m_Objectives.Clear();
        m_Legs.clear();
        SendObjectives(false, false);
        return m_State;

    case Message::SYSTEM_ENTER:
        if (parms[2] != owner->m_PlayerID || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        if (parms[0] != m_SystemID)
        {
            m_TargetObjectID = 0;
            return m_State;
        }
        if (m_Label.length != 0)
            m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
        launched = true;
        break;

    case Message::TIMER_EXPIRED:
        // This path's timer, not while docked.
        if (parms[0] != m_TimerID || m_State == NN_PATH_SUSPENDED)
            return m_State;
        break;

    case Message::PLAYER_MISSION_CHANGED:
        if (parms[1] != owner->m_PlayerID)
            return m_State;
        if (parms[0] != owner->m_ControllerID && (parms[0] & ID_VALUE_MASK) != 0)
            return m_State;
        break;

    default:
        return m_State;
    }

    Rebuild();
    SendObjectives(false, launched);
    StartNNPathTimer(this);
    return m_State;
}

// FUN_06f1c3f0.
void MissionNNPath::Save(FILE* file)
{
    fprintf(file, "nnpath = %u, %u, %f, %f, %f, %s, %u\n", m_TravelIDs, m_TargetIDs,
            (double)m_Position.x, (double)m_Position.y,
            (double)m_Position.z, m_Label.data, m_SystemID);
}

// FUN_06f1c430. The position is read in the order 4, 3, 2.
void MissionNNPath::Load(INIReader* reader, CMissionObject* inMission)
{
    m_TravelIDs = reader->GetValueInt(0);
    m_TargetIDs = reader->GetValueInt(1);
    float const z = reader->GetValueFloat(4);
    float const y = reader->GetValueFloat(3);
    float const x = reader->GetValueFloat(2);
    m_Position = {x, y, z};
    if (!reader->IsValueEmpty(5))
        m_Label = reader->GetValueString(5);
    m_SystemID = (unsigned int)reader->GetValueInt(6);
    m_State = NN_PATH_STARTED;
    m_Active = 1;
    m_Mission = inMission;
}

// FUN_06f1c530. In the path's system with a ship, the target is the label's object (resolved
// once; GetLocation runs even for 0); elsewhere it is the next gate (FUN_06f29c10) and the
// destination its far side (FUN_06f2a190). BuildNNPath (TU53 FUN_06f5ea40) gets the radius
// plus 200. One leg or none left in the path's system switches to TargetIds and, the first
// time, State 5. Mission slot 11 builds the objectives (types 8, 9, 8).
void MissionNNPath::Rebuild()
{
    CMissionObject* owner = m_Mission;
    if (FindContentPlayerState(owner->m_PlayerID) == nullptr)
        return;
    CSystemInfo* system = owner->m_PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;

    unsigned int target = 0;
    // Retail's stack slot is left as it was when FUN_06f2a190 finds no connection.
    Vector destination = {0.0f, 0.0f, 0.0f};
    bool const hasShip = owner->m_PlayerState->m_ShipObject != nullptr;
    if (system->m_SystemID == m_SystemID)
    {
        if (hasShip && m_Label.length != 0)
        {
            if ((m_TargetObjectID & ID_VALUE_MASK) == 0)
            {
                m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
                if ((m_TargetObjectID & ID_VALUE_MASK) != 0)
                {
                    Vector center;
                    pub::SpaceObj::GetRadius(m_TargetObjectID, m_TargetRadius, center);
                }
            }
            target = m_TargetObjectID;
            Matrix orientation;
            pub::SpaceObj::GetLocation(target, m_Position, orientation);
        }
        destination = m_Position;
    }
    else
    {
        target = GetNextHopConnectionObject(system->m_SystemID, m_SystemID, CONN_TYPE_JUMP_GATE);
        if ((target & ID_VALUE_MASK) == 0)
            target = GetNextHopConnectionObject(system->m_SystemID, m_SystemID, CONN_TYPE_ALL);
        GetConnectionPosition(system->m_SystemID, target, &destination);
    }

    m_Objectives.Clear();
    m_Legs.clear();
    float const radius = m_TargetRadius + 200.0f;
    // GetPosition = FUN_06f47af0; the BuildNNPath result is not read.
    Vector playerPosition;
    BuildNNPath(system, owner->m_PlayerState->GetPosition(&playerPosition), &destination, &m_Legs,
                0x19, &radius, 0);

    int ids = m_TravelIDs;
    if (m_Legs.size() <= 1 && system->m_SystemID == m_SystemID)
    {
        ids = m_TargetIDs;
        if (m_Arrived == 0)
        {
            m_Arrived = 1;
            m_State = NN_PATH_ARRIVED;
        }
    }
    owner->BuildPathObjectives(system, &m_Legs, &m_Objectives, m_TravelIDs, ids, ids, target, 8, 9, 8,
                               nullptr);
}

// FUN_06f1c7c0. The array is sent with Count, not the number filled (unfilled entries stay
// Type 1 with an empty text).
void MissionNNPath::SendObjectives(bool skipFirst, bool launched)
{
    int const count = (int)m_Objectives.m_Objectives.size() - (skipFirst ? 1 : 0);
    if (count <= 0)
        return;

    std::vector<pub::Player::MissionObjective> sent((size_t)count);
    for (int slot = 0; slot < count; ++slot)
        sent[(size_t)slot].type = 1;

    int index = 0;
    std::list<CMissionObjective*>::iterator it = m_Objectives.m_Objectives.begin();
    for (; it != m_Objectives.m_Objectives.end(); ++it)
    {
        if (skipFirst && it == m_Objectives.m_Objectives.begin())
            continue;
        CMissionObjective* objective = *it;
        if (!objective->BuildDescription())
            continue;
        if (m_State == NN_PATH_HEARTBEAT_SEEN || m_State == NN_PATH_ARRIVED)
        {
            objective->m_Objective.type = index != 0 ? 9u : 0x3au;
            m_State = NN_PATH_TIMER_RUNNING;
        }
        else if (launched)
        {
            objective->m_Objective.type = index != 0 ? 9u : 0x1au;
            m_State = NN_PATH_TIMER_RUNNING;
        }
        else
        {
            objective->m_Objective.type = index != 0 ? 9u : 0xau;
        }
        sent[(size_t)index].type = objective->m_Objective.type;
        sent[(size_t)index].description = objective->m_Objective.description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_Mission->m_PlayerID, m_Mission->m_ControllerID, sent.data(),
                                      (unsigned int)count, m_Mission->m_MissionTitle,
                                      m_Mission->m_MissionType, m_Mission->m_MissionOffer);
}

// FUN_06f1c990. Retail clears the label twice and does not touch the list's +0x10 Owner.
void MissionNNPath::Reset()
{
    m_Active = 0;
    m_Objectives.Clear();
    m_Legs.clear();
    m_TargetObjectID = 0;
    m_Label = static_cast<char const*>(nullptr);
    m_TargetRadius = 0.0f;
    m_Label = static_cast<char const*>(nullptr);
    m_TravelIDs = 1;
    m_TargetIDs = 1;
    m_Position = {0.0f, 0.0f, 0.0f};
    m_SystemID = 0;
    m_State = NN_PATH_IDLE;
    m_Arrived = 0;
    m_TimerID = 0;
    m_Mission = nullptr;
}
