// MissionNNPath, the NN path objective of a mission: the legs to the target, the type 5
// objectives built from them, the sends to the player and the path timer.
//
// Retail: Content.dll.

#include "MissionNNPath.h"
#include "MissionObject.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/SpacePaths.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <cstdio>

// ---------------------------------------------------------------------------------------
// MissionNNPath
// ---------------------------------------------------------------------------------------

void MissionNNPath::StartTimer()
{
    unsigned int const id = g_ContentNextUniqueID;
    g_ContentNextUniqueID = id + 1;
    m_TimerID = id;
    pub::Controller::TimerExpired timer;
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(m_Mission->ControllerID, timer, 1.0f);
}

// The cases that fall through rebuild, resend and restart the timer.
// Retail: 0x06f1be20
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
            owner->PlayerID == static_cast<pub::Controller::BaseMessage const*>(messageParms)->PlayerID &&
            (owner->PlayerID & ID_VALUE_MASK) != 0)
            m_State = NN_PATH_SUSPENDED;
        return m_State;

    case Message::TRADELANE_ENTER:
    {
        if (m_State != NN_PATH_TIMER_RUNNING || FindContentPlayerState(owner->PlayerID) == nullptr)
            return m_State;
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (lane->ShipID != owner->PlayerState->GetShipID() ||
            (lane->ShipID & ID_VALUE_MASK) == 0)
            return m_State;
        m_State = NN_PATH_SUSPENDED;
        SendObjectives(true, false);
        return m_State;
    }

    case Message::TRADELANE_EXIT:
    {
        if (m_State != NN_PATH_SUSPENDED || FindContentPlayerState(owner->PlayerID) == nullptr)
            return m_State;
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (lane->ShipID != owner->PlayerState->GetShipID() ||
            (lane->ShipID & ID_VALUE_MASK) == 0)
            return m_State;
        StartTimer();
        m_State = NN_PATH_TIMER_RUNNING;
        return m_State;
    }

    case Message::HEARTBEAT:
        if (m_State != NN_PATH_STARTED)
            return m_State;
        StartTimer();
        m_State = NN_PATH_HEARTBEAT_SEEN;
        return m_State;

    case Message::SPACE_ENTER:
        if (owner->PlayerID != static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms)->PlayerID ||
            (owner->PlayerID & ID_VALUE_MASK) == 0)
            return m_State;
        if (m_State == NN_PATH_SUSPENDED)
        {
            StartTimer();
            m_State = NN_PATH_TIMER_RUNNING;
        }
        if (owner->PlayerState->GetSystemID() == m_SystemID)
            m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
        launched = true;
        break;

    case Message::SPACE_EXIT:
        if (owner->PlayerID == static_cast<pub::Controller::SpaceExitMessage const*>(messageParms)->PlayerID &&
            (owner->PlayerID & ID_VALUE_MASK) != 0)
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
        if (systemEnter->PlayerID != owner->PlayerID || FindContentPlayerState(owner->PlayerID) == nullptr)
            return m_State;
        if (systemEnter->SystemID != m_SystemID)
        {
            m_TargetObjectID = 0;
            return m_State;
        }
        if (m_Label.Length != 0)
            m_TargetObjectID = owner->GetLabelObjectID(&m_Label);
        launched = true;
        break;
    }

    case Message::TIMER_EXPIRED:
        // This path's timer, not while docked.
        if (static_cast<pub::Controller::TimerExpired const*>(messageParms)->TimerID != m_TimerID ||
            m_State == NN_PATH_SUSPENDED)
            return m_State;
        break;

    case Message::PLAYER_MISSION_CHANGED:
    {
        pub::Controller::PlayerMissionChangedMessage const* const changed =
            static_cast<pub::Controller::PlayerMissionChangedMessage const*>(messageParms);
        if (changed->PlayerID != owner->PlayerID)
            return m_State;
        if (changed->MissionControllerID != owner->ControllerID &&
            (changed->MissionControllerID & ID_VALUE_MASK) != 0)
            return m_State;
        break;
    }

    default:
        return m_State;
    }

    Rebuild();
    SendObjectives(false, launched);
    StartTimer();
    return m_State;
}

// Retail: 0x06f1c3f0
void MissionNNPath::Save(FILE* file)
{
    fprintf(file, "nnpath = %u, %u, %f, %f, %f, %s, %u\n", m_TravelIDs, m_TargetIDs,
            (double)m_Position.x, (double)m_Position.y,
            (double)m_Position.z, m_Label.Data, m_SystemID);
}

// The position is read in the order 4, 3, 2.
// Retail: 0x06f1c430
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

// In the path's system with a ship, the target is the label's object (resolved once;
// GetLocation runs even for 0); elsewhere it is the next gate (GetNextHopConnectionObject) and
// the destination its position (GetConnectionPosition). BuildNNPath gets the radius plus 200.
// One leg or none left in the path's system switches to m_TargetIDs and, the first time,
// NN_PATH_ARRIVED. BuildPathObjectives builds the objectives (types 8, 9, 8).
// Retail: 0x06f1c530
void MissionNNPath::Rebuild()
{
    CMissionObject* owner = m_Mission;
    if (FindContentPlayerState(owner->PlayerID) == nullptr)
        return;
    CSystemInfo* system = owner->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;

    unsigned int target = 0;
    // The original leaves the destination indeterminate when GetConnectionPosition finds no
    // connection; here it is zero.
    Vector destination = {0.0f, 0.0f, 0.0f};
    bool const hasShip = owner->PlayerState->GetShipObject() != nullptr;
    if (system->GetSystemID() == m_SystemID)
    {
        if (hasShip && m_Label.Length != 0)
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
        target = GetNextHopConnectionObject(system->GetSystemID(), m_SystemID, CONN_TYPE_JUMP_GATE);
        if ((target & ID_VALUE_MASK) == 0)
            target = GetNextHopConnectionObject(system->GetSystemID(), m_SystemID, CONN_TYPE_ALL);
        GetConnectionPosition(system->GetSystemID(), target, &destination);
    }

    m_Objectives.Clear();
    m_Legs.clear();
    float const radius = m_TargetRadius + 200.0f;
    // The BuildNNPath result is not read.
    Vector playerPosition;
    BuildNNPath(system, owner->PlayerState->GetPosition(&playerPosition), &destination, &m_Legs,
                0x19, &radius, 0);

    int ids = m_TravelIDs;
    if (m_Legs.size() <= 1 && system->GetSystemID() == m_SystemID)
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

// The array is sent with Count, not the number filled (unfilled entries stay
// Type 1 with an empty text).
// Retail: 0x06f1c7c0
void MissionNNPath::SendObjectives(bool skipFirst, bool launched)
{
    int const count = (int)m_Objectives.GetObjectives().size() - (skipFirst ? 1 : 0);
    if (count <= 0)
        return;

    std::vector<pub::Player::MissionObjective> sent((size_t)count);
    for (int slot = 0; slot < count; ++slot)
        sent[(size_t)slot].Type = 1;

    int index = 0;
    std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        if (skipFirst && it == m_Objectives.GetObjectives().begin())
            continue;
        CMissionObjective* objective = *it;
        if (!objective->BuildDescription())
            continue;
        unsigned int type = OBJECTIVE_STATE_NUMBERED;
        if (m_State == NN_PATH_HEARTBEAT_SEEN || m_State == NN_PATH_ARRIVED)
        {
            type = OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED;
            m_State = NN_PATH_TIMER_RUNNING;
        }
        else if (launched)
        {
            type = OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED;
            m_State = NN_PATH_TIMER_RUNNING;
        }
        // Every objective but the first is unnumbered.
        objective->Objective.Type = index != 0 ? (unsigned int)OBJECTIVE_STATE_NO_NUMBER : type;
        sent[(size_t)index].Type = objective->Objective.Type;
        sent[(size_t)index].Description = objective->Objective.Description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_Mission->PlayerID, m_Mission->ControllerID, sent.data(),
                                      (unsigned int)count, m_Mission->MissionTitle,
                                      m_Mission->MissionType, m_Mission->MissionOffer);
}

// The label is cleared twice and the list's Owner is left alone, as in the original.
// Retail: 0x06f1c990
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
