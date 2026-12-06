// MissionNNPath, the NN path objective of a mission: the legs to the target, the type 5
// objectives built from them, the sends to the player and the path timer.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "MissionNNPath.h"
#include "MissionObject.h"   // CMissionObject (the path's owner)

#include "Core/ContentInternal.h"    // g_ContentNextUniqueID (DAT_06fce76c), ID_VALUE_MASK
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/SpacePaths.h"         // BuildNNPath (TU53 FUN_06f5ea40)
#include "Universe/SystemConnections.h"  // TU41 GetNextHopConnectionObject (FUN_06f29c10), GetConnectionPosition (FUN_06f2a190)
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"         // pub::SetTimer, TimerExpired

#include <cstdio>

// ---------------------------------------------------------------------------------------
// MissionNNPath (mission +0x21c)
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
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
} // namespace

// FUN_06f1be20 (GetLabelObjectID inlined twice). The cases that fall through rebuild, resend
// and restart the timer.
int MissionNNPath::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    if (m_Active == 0)
        return m_State;

    CMissionObject* owner = m_Mission;
    bool launched = false;
    switch (messageID)
    {
    case Message::BASE_EXIT:
        if (m_State == NN_PATH_TIMER_RUNNING &&
            owner->m_PlayerID == static_cast<pub::Controller::BaseMessage const*>(messageParms)->playerID &&
            (owner->m_PlayerID & ID_VALUE_MASK) != 0)
            m_State = NN_PATH_SUSPENDED;
        return m_State;

    case Message::TRADELANE_ENTER:
    {
        if (m_State != NN_PATH_TIMER_RUNNING || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (lane->shipID != owner->m_PlayerState->GetShipID() ||
            (lane->shipID & ID_VALUE_MASK) == 0)
            return m_State;
        m_State = NN_PATH_SUSPENDED;
        SendObjectives(true, false);
        return m_State;
    }

    case Message::TRADELANE_EXIT:
    {
        if (m_State != NN_PATH_SUSPENDED || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (lane->shipID != owner->m_PlayerState->GetShipID() ||
            (lane->shipID & ID_VALUE_MASK) == 0)
            return m_State;
        StartNNPathTimer(this);
        m_State = NN_PATH_TIMER_RUNNING;
        return m_State;
    }

    case Message::HEARTBEAT:
        if (m_State != NN_PATH_STARTED)
            return m_State;
        StartNNPathTimer(this);
        m_State = NN_PATH_HEARTBEAT_SEEN;
        return m_State;

    case Message::SPACE_ENTER:
        if (owner->m_PlayerID != static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms)->playerID ||
            (owner->m_PlayerID & ID_VALUE_MASK) == 0)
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
        if (owner->m_PlayerID == static_cast<pub::Controller::SpaceExitMessage const*>(messageParms)->playerID &&
            (owner->m_PlayerID & ID_VALUE_MASK) != 0)
            m_TargetObjectID = 0;
        return m_State;

    case Message::SYSTEM_EXIT:
        m_Objectives.Clear();
        m_Legs.clear();
        SendObjectives(false, false);
        return m_State;

    case Message::SYSTEM_ENTER:
    {
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        if (systemEnter->playerID != owner->m_PlayerID || FindContentPlayerState(owner->m_PlayerID) == nullptr)
            return m_State;
        if (systemEnter->systemID != m_SystemID)
        {
            m_TargetObjectID = 0;
            return m_State;
        }
        if (m_Label.length != 0)
            m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
        launched = true;
        break;
    }

    case Message::TIMER_EXPIRED:
        // This path's timer, not while docked.
        if (static_cast<pub::Controller::TimerExpired const*>(messageParms)->param1 != m_TimerID ||
            m_State == NN_PATH_SUSPENDED)
            return m_State;
        break;

    case Message::PLAYER_MISSION_CHANGED:
    {
        pub::Controller::PlayerMissionChangedMessage const* const changed =
            static_cast<pub::Controller::PlayerMissionChangedMessage const*>(messageParms);
        if (changed->playerID != owner->m_PlayerID)
            return m_State;
        if (changed->missionControllerID != owner->m_ControllerID &&
            (changed->missionControllerID & ID_VALUE_MASK) != 0)
            return m_State;
        break;
    }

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
            objective->SetObjectiveType(index != 0 ? 9u : 0x3au);
            m_State = NN_PATH_TIMER_RUNNING;
        }
        else if (launched)
        {
            objective->SetObjectiveType(index != 0 ? 9u : 0x1au);
            m_State = NN_PATH_TIMER_RUNNING;
        }
        else
        {
            objective->SetObjectiveType(index != 0 ? 9u : 0xau);
        }
        sent[(size_t)index].type = objective->GetObjective().type;
        sent[(size_t)index].description = objective->GetObjective().description;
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
