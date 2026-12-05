// The nag objects of a mission (the values of CMissionScript::m_Nags, with the dispatcher
// DispatchNagMessage) and the actions Act_NagGreet / Act_NagDistLeaving / Act_NagDistTowards /
// Act_NagOff declared in MissionNag.h.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#include "MissionNag.h"

#include "Core/ContentInternal.h"    // g_ContentNextUniqueID, ID_VALUE_MASK
#include "Comms/Gcs.h"                // PickVoiceLine (FUN_06eeb010)
#include "Core/ContentPlayerState.h"
#include "NPCs/ContentNpcShip.h"            // CContentNpcShip
#include "MissionScript.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <cmath>
#include <cstdio>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The [NPC] record of the speaker: FUN_06f15560 (the [MsnShip] slot), then the mission's
    // +0x184 map at the slot's npc id (+0x38).
    // Deviation: retail Act_NagGreet and Act_NagDistLeaving do not test for end(), so a slot
    // whose npc has no [NPC] section reads the map head's uninitialised value storage;
    // Act_NagDistTowards tests it. The port takes Act_NagDistTowards' null branch for all three.
    MsnNpc* FindNagSpeakerNpc(CMissionScript* mission, FixedString<0x30> const* speaker)
    {
        CMissionShip* const slot = mission->FindMissionShip(speaker);
        if (slot == nullptr)
            return nullptr;
        std::map<unsigned int, MsnNpc>::iterator it = mission->m_MissionNpcs.find(slot->m_NpcID.m_ID);
        if (it == mission->m_MissionNpcs.end())
            return nullptr;
        return &it->second;
    }

    // The stores every nag Act makes after the new; the player state's system record is not
    // null-tested.
    void FillNagSpeaker(CMissionNag* nag, CMissionScript* mission, MsnNpc* npc)
    {
        nag->m_PlayerID = mission->m_PlayerID;
        nag->m_SystemID = mission->m_PlayerState->GetSystemRecord()->m_SystemID;
        nag->m_SpeakerCostume = npc != nullptr ? &npc->appearance : nullptr;
        nag->m_VoiceID = npc != nullptr ? npc->voice : 0;
        nag->m_SpeakerNameID = npc != nullptr ? (unsigned int)npc->individualName : 1;
    }

    // FUN_06ecf050 (thiscall on the +0x204 map).
    void ReplaceNag(CMissionScript* mission, unsigned int id, CMissionNag* nag)
    {
        std::map<unsigned int, CMissionNag*>::iterator it = mission->m_Nags.find(id);
        if (it != mission->m_Nags.end())
        {
            if (it->second != nullptr)
                delete it->second;
            mission->m_Nags.erase(it);
        }
        if (!mission->m_Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(id, nag)).second)
            delete nag;
    }

    // The combat-mode tail of FUN_06ecb550 / LAB_06ecba90.
    void ParseNagCombatMode(INIReader& reader, unsigned int slot, unsigned char* inCombat,
                            unsigned char* outOfCombat)
    {
        if (_stricmp(reader.GetValueString(slot), "NAG_IN_COMBAT") == 0)
        {
            *inCombat = 1;
            *outOfCombat = 0;
            return;
        }
        if (_stricmp(reader.GetValueString(slot), "NAG_OUT_OF_COMBAT") == 0)
        {
            *inCombat = 0;
            *outOfCombat = 1;
            return;
        }
        if (_stricmp(reader.GetValueString(slot), "NAG_ALWAYS") == 0)
        {
            *inCombat = 1;
            *outOfCombat = 1;
        }
    }

    // Only an exact -1 (DAT_06fb5e84) becomes DAT_06fb4674.
    float NagDistanceOrDefault(float value)
    {
        if (value == -1.0f)
            return 4000.0f;
        return value;
    }
} // namespace

// Inlined in the nag ctors. Retail leaves +0x10 unset; every creator writes it.
CMissionNag::CMissionNag()
    : m_SpeakerID(0)
    , m_PlayerID(0)
    , m_SystemID(0)
    , m_SpeakerCostume(nullptr)
    , m_VoiceID(0)
    , m_LineID(0)
    , m_SpeakerNameID(0)
    , m_Done(0)
{
}

// FUN_06ecf4f0 -> FUN_06ecc2e0.
CMissionNag::~CMissionNag()
{
}

// FUN_06ecf190.
void CMissionNag::Say(char const* name)
{
    CContentPlayerState* const player = FindContentPlayerState(m_PlayerID);
    if (player == nullptr)
        return;
    // A docking ship is not nagged.
    unsigned int const shipID = player->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0 && pub::AI::GetBehaviorID(shipID) == BEHAVIOR_DOCK)
        return;
    if ((m_SpeakerID & ID_VALUE_MASK) == 0)
    {
        // No speaker: the NN line "<Name>_01-".
        char text[0x40];
        sprintf(text, "%s_0%d-", name, 1);
        m_LineID = pub::GetNicknameID(text);
        pub::Player::SendNNMessage(m_PlayerID, m_LineID);
        return;
    }
    // A voice line of the speaker (DAT_06fb6064 = "-").
    FixedString<0x40> line;
    line.Clear();
    if (PickVoiceLine(name, "-", m_VoiceID, &line) != 0)
        return;
    m_LineID = pub::GetNicknameID(line.data);
    CContentPlayerState* const state = FindContentPlayerState(m_PlayerID);
    CSystemInfo* const system = FindSystemInfo(&m_SystemID);
    if (system == nullptr || state == nullptr)
        return;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return;
    // A speaker in the player's system talks itself.
    unsigned int speakerSystem = 0;
    pub::SpaceObj::GetSystem(m_SpeakerID, speakerSystem);
    if ((speakerSystem & ID_VALUE_MASK) != 0 && speakerSystem == state->GetSystemID())
    {
        system->SendComm(m_SpeakerID, state->GetShipID(), m_LineID, 0, 0, nullptr, 0.5f);
        return;
    }
    // Otherwise an anonymous comm with the [NPC] voice, name and costume.
    system->SendComm(0, state->GetShipID(), m_LineID, m_VoiceID, m_SpeakerNameID, m_SpeakerCostume, 0.5f);
}

// Inlined in LAB_06ecc080.
CMissionNagGreet::CMissionNagGreet()
{
    m_MessageIDs.push_back(pub::Controller::Message::LAUNCH_COMPLETE);
}

// FUN_06ecf310: the player's ship, at its launch, greeted by a speaker of the player's system.
bool CMissionNagGreet::HandleMessage(pub::Controller::Message /*MessageId*/, void const* messageParms)
{
    pub::Controller::LaunchCompleteMessage const* launch =
        static_cast<pub::Controller::LaunchCompleteMessage const*>(messageParms);
    CSystemInfo* const system = FindSystemInfo(&m_SystemID);
    CContentPlayerState* const state = FindContentPlayerState(m_PlayerID);
    if ((m_SpeakerID & ID_VALUE_MASK) == 0 || system == nullptr || state == nullptr)
        return true;
    if (state->GetShipID() != launch->shipID)
        return true;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return true;
    // The speaker taken as a ship; IsInCombat is its slot 2.
    CContentShipBase* const speaker = static_cast<CContentShipBase*>(system->FindSpaceObj(m_SpeakerID));
    if (speaker == nullptr)
        return true;
    if (speaker->IsInCombat())
    {
        Say("nag_greet_combat");
        return true;
    }
    Say("nag_greet_normal");
    return true;
}

// FUN_06ecf3a0. Retail leaves +0x5c unset (the timer start writes it before any reader).
CMissionNagDist::CMissionNagDist()
    : m_Mission(nullptr)
    , m_TargetID(0)
    , m_Distance(2000.0f)
    , m_FailMadLibID(1)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_LastPosition{0.0f, 0.0f, 0.0f}
    , m_Threshold(0.0f)
    , m_PositionMode(0)
    , m_NagInCombat(0)
    , m_NagOutOfCombat(1)
    , m_LeavingArea(0)
    , m_TimerID(0)
    , m_Armed(0)
    , m_NagsLeft(4)
{
    m_MessageIDs.push_back(pub::Controller::Message::HEARTBEAT);
    m_MessageIDs.push_back(pub::Controller::Message::COMM_COMPLETE);
    m_MessageIDs.push_back(pub::Controller::Message::TIMER_EXPIRED);
    m_MessageIDs.push_back(pub::Controller::Message::TRADELANE_ENTER);
    m_MessageIDs.push_back(pub::Controller::Message::DOCK_COMPLETE);
    m_MessageIDs.push_back(pub::Controller::Message::Msg0x27);
}

// LAB_06ecf5b0 (SetDesiredMissionState = mission vtbl +0x74).
bool CMissionNagDist::CountDown()
{
    --m_NagsLeft;
    if (m_NagsLeft != 0)
        return true;
    m_Mission->SetDesiredMissionState(MISSION_STATE_FAIL, m_FailMadLibID);
    return false;
}

// FUN_06ecf510: no line while the speaker NPC flies in the player's formation (+0x154).
// Without a speaker every line spends a nag (slot 3).
void CMissionNagDist::Say(char const* name)
{
    CContentPlayerState* const state = FindContentPlayerState(m_PlayerID);
    CContentNpcShip* const npc =
        (m_SpeakerID & ID_VALUE_MASK) != 0 ? m_Mission->FindNpcByID(&m_SpeakerID) : nullptr;
    CContentPlayerShip* const ship = state != nullptr ? state->m_ShipObject : nullptr;
    bool const sameGroup = npc != nullptr && ship != nullptr &&
                            npc->m_FormationID == ship->m_FormationID && npc->m_FormationID != NO_FORMATION_ID;
    if (!sameGroup)
    {
        if (m_PositionMode != 0)
            CMissionNag::Say(m_LeavingArea != 0 ? "nag_leaving_mission_area" : "nag_pos");
        else
            CMissionNag::Say(name);
    }
    if ((m_SpeakerID & ID_VALUE_MASK) == 0)
        CountDown();
}

// Helpers local to this file.
namespace
{
    // Inlined in LAB_06ecf5d0; the timer id comes from DAT_06fce76c.
    void StartNagTimer(CMissionNagDist* nag)
    {
        nag->m_Threshold = 900.0f;
        unsigned int const id = g_ContentNextUniqueID;
        g_ContentNextUniqueID = id + 1;
        nag->m_TimerID = id;
        pub::Controller::TimerExpired timer;
        timer.param1 = id;
        timer.param2 = 0;
        pub::SetTimer(nag->m_Mission->m_ControllerID, timer, 20.0f);
    }
} // namespace

// LAB_06ecf5d0. True on every path but message 0xb, which returns CountDown's result.
bool CMissionNagDist::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    CSystemInfo* const system = FindSystemInfo(&m_SystemID);
    if (system == nullptr)
        return true;
    CContentPlayerState* const state = FindContentPlayerState(m_PlayerID);
    if (state == nullptr)
        return true;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return true;

    if (messageID == Message::HEARTBEAT)
    {
        // A target object refreshes the position.
        if ((m_TargetID & ID_VALUE_MASK) != 0)
        {
            Matrix orientation;
            pub::SpaceObj::GetLocation(m_TargetID, m_Position, orientation);
        }
        if (m_Armed != 0)
            return true;
        // Armed once the player is farther than Distance (only when D*D is below; unordered
        // returns).
        Vector here;
        state->GetPosition(&here);
        double const DX = (double)m_Position.x - (double)here.x;
        double const DY = (double)m_Position.y - (double)here.y;
        double const DZ = (double)m_Position.z - (double)here.z;
        double const distSq = DZ * DZ + DY * DY + DX * DX;
        double const range = (double)m_Distance;
        if (!(range * range < distSq))
            return true;
        state->GetPosition(&m_LastPosition);
        m_Armed = 1;
        StartNagTimer(this);
        return true;
    }
    if (messageID == Message::COMM_COMPLETE)
    {
        // The speaker's (or an anonymous) comm of the last line finished (result 0) spends a
        // nag.
        pub::Controller::CommCompleteMessage const* done =
            static_cast<pub::Controller::CommCompleteMessage const*>(messageParms);
        if (m_SpeakerID != done->speakerID && (done->speakerID & ID_VALUE_MASK) != 0)
            return true;
        if (m_LineID != done->lastTextID)
            return true;
        if (done->result != 0)
            return true;
        return CountDown();
    }
    if (messageID == Message::TIMER_EXPIRED)
    {
        // The nag timer. Nag when the player came less than Threshold closer since the last
        // check and is still farther than Distance (unordered disarms); otherwise disarm.
        if (m_Armed == 0)
            return true;
        if (static_cast<pub::Controller::TimerExpired const*>(messageParms)->param1 != m_TimerID)
            return true;
        float const lastX = (float)((double)m_LastPosition.x - m_Position.x);
        float const lastY = (float)((double)m_LastPosition.y - m_Position.y);
        float const lastZ = (float)((double)m_LastPosition.z - m_Position.z);
        Vector here;
        state->GetPosition(&here);
        double const EX = (double)here.x - (double)m_Position.x;
        double const EY = (double)here.y - (double)m_Position.y;
        double const EZ = (double)here.z - (double)m_Position.z;
        double const hereDist = sqrt(EZ * EZ + EY * EY + EX * EX);
        double const lastDist = sqrt((double)lastZ * lastZ +
                                     (double)lastY * lastY +
                                     (double)lastX * lastX);
        if (!(lastDist - hereDist < (double)m_Threshold) ||
            !(hereDist > (double)m_Distance))
        {
            m_TimerID = 0;
            m_Armed = 0;
            m_NagsLeft = 4;
            return true;
        }
        state->GetPosition(&m_LastPosition);
        unsigned int type = 0;
        if ((m_TargetID & ID_VALUE_MASK) == 0)
        {
            Say("nag_pos");
        }
        else if (pub::SpaceObj::GetType(m_TargetID, type) == 0)
        {
            if ((type & OBJ_SHIP_MASK) != 0)
            {
                // A ship target, by its combat flag (slot 2).
                CContentShipBase* const target =
                    static_cast<CContentShipBase*>(system->FindSpaceObj(m_TargetID));
                if (target != nullptr)
                {
                    if (target->IsInCombat() && m_NagInCombat != 0)
                        Say("nag_dst_ship");
                    else if (!target->IsInCombat() && m_NagOutOfCombat != 0)
                        Say("nag_pos");
                    else
                        m_Armed = 0;
                }
            }
            else if ((type & OBJ_STATION) != 0 || (type & OBJ_DOCKING_RING) != 0)
            {
                Say("nag_dst_base");
            }
            else if ((type & OBJ_JUMP_HOLE) != 0)
            {
                Say("nag_dst_hole");
            }
            else if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                Say("nag_dst_gate");
            }
            else if ((type & OBJ_TRADELANE_RING) != 0)
            {
                Say("nag_dst_tl");
            }
        }
        if (m_Armed == 0)
            return true;
        state->GetPosition(&m_LastPosition);
        StartNagTimer(this);
        return true;
    }
    if (messageID == Message::DOCK_COMPLETE)
    {
        // The player's ship jumped through the gate target.
        pub::Controller::DockCompleteMessage const* const docked =
            static_cast<pub::Controller::DockCompleteMessage const*>(messageParms);
        unsigned int type = 0;
        if (pub::SpaceObj::GetType(m_TargetID, type) != 0)
            return true;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return true;
        if (m_TargetID != docked->dockID)
            return true;
        if (state->GetShipID() != docked->shipID)
            return true;
        m_Done = 1;
        return true;
    }
    if (messageID == Message::TRADELANE_ENTER)
    {
        // The player's ship entered the trade lane at the target.
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (m_TargetID != lane->entranceRingID)
            return true;
        if (state->GetShipID() != lane->shipID)
            return true;
        m_Done = 1;
        return true;
    }
    if (messageID != Message::Msg0x27)
        return true;

    // The player's ship docks with the target: a station whose docking target is the entry's
    // base, or the docking ring itself.
    pub::Controller::DockEventMessage const* const dock =
        static_cast<pub::Controller::DockEventMessage const*>(messageParms);
    unsigned int const docker = dock->shipID;
    if (docker != state->GetShipID())
        return true;
    if ((docker & ID_VALUE_MASK) == 0)
        return true;
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(m_TargetID, type) != 0)
        return true;
    unsigned int dockTarget = 0;
    pub::SpaceObj::GetDockingTarget(m_TargetID, dockTarget);
    if ((type & OBJ_STATION) != 0 && (dock->baseID & ID_VALUE_MASK) != 0 && dockTarget == dock->baseID)
    {
        m_Done = 1;
        return true;
    }
    if ((type & OBJ_DOCKING_RING) != 0 && m_TargetID == dock->targetID)
        m_Done = 1;
    return true;
}

// FUN_06ecef10.
void CMissionScript::DispatchNagMessage(pub::Controller::Message messageID,
                                        void const* messageParms)
{
    std::map<unsigned int, CMissionNag*>& nags = this->m_Nags;
    // System enter moves the player's nags to the new system.
    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        std::map<unsigned int, CMissionNag*>::iterator it = nags.begin();
        for (; it != nags.end(); ++it)
        {
            if (it->second->m_PlayerID == systemEnter->playerID)
                it->second->m_SystemID = systemEnter->systemID;
        }
    }
    // Retail reads it as the map's +0x14 (mission +0x218).
    if (m_NagClamp != 0)
        return;
    std::map<unsigned int, CMissionNag*>::iterator it = nags.begin();
    while (it != nags.end())
    {
        CMissionNag* const nag = it->second;
        bool listens = false;
        std::vector<pub::Controller::Message>::iterator idIt = nag->m_MessageIDs.begin();
        for (; idIt != nag->m_MessageIDs.end(); ++idIt)
        {
            if (*idIt == messageID)
            {
                listens = true;
                break;
            }
        }
        if (!listens)
        {
            ++it;
            continue;
        }
        nag->HandleMessage(messageID, messageParms);
        // A done nag is unlinked (FUN_06f20e00). Retail does not delete the object (06ecefcd),
        // so it leaks; the port deletes it as every other nag removal does (CActNagOff,
        // ReplaceNag, EndMission).
        if (it->second->m_Done != 0)
        {
            delete it->second;
            it = nags.erase(it);
            continue;
        }
        ++it;
    }
}

// ---------------------------------------------------------------------------------------
// Act_NagGreet
// ---------------------------------------------------------------------------------------

// FUN_06ecbf90.
CActNagGreet::CActNagGreet(CMissionScript* inMission)
    : CAct(inMission)
    , m_NagID(0)
{
    m_Speaker.Clear();
}

// FUN_06ecc000.
void CActNagGreet::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
    m_Speaker = reader.GetValueString(1);
}

// LAB_06ecc080.
bool CActNagGreet::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    CMissionNagGreet* const nag = new CMissionNagGreet();
    // DAT_06fb57a0 = "none".
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    // The speaker id is resolved even for "none".
    nag->m_SpeakerID = m_Mission->GetLabelObjectID(&m_Speaker);
    FillNagSpeaker(nag, m_Mission, npc);
    // Unlike the distance nags, an existing id keeps its nag and the new one is deleted.
    if (!m_Mission->m_Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(m_NagID, nag)).second)
        delete nag;
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_NagDistLeaving
// ---------------------------------------------------------------------------------------

// FUN_06ecb4a0.
CActNagDistLeaving::CActNagDistLeaving(CMissionScript* inMission)
    : CAct(inMission)
    , m_NagID(0)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_HasPosition(0)
    , m_Distance(4000.0f)
    , m_FailMadLibID(1)
    , m_NagInCombat(0)
    , m_NagOutOfCombat(1)
{
    m_Speaker.Clear();
    m_Target.Clear();
}

// FUN_06ecb550: "position" (06fb4678) takes f3..f5 and the optional i6 / f7 / s8, a label
// the optional i3 / f4 / s5.
void CActNagDistLeaving::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
    m_Speaker = reader.GetValueString(1);
    m_Target = reader.GetValueString(2);
    if (_stricmp(m_Target.data, "position") == 0)
    {
        // Read in the order 5, 4, 3.
        float const z = reader.GetValueFloat(5);
        float const y = reader.GetValueFloat(4);
        float const x = reader.GetValueFloat(3);
        m_Position = {x, y, z};
        m_HasPosition = 1;
        if (!reader.IsValueEmpty(6))
            m_FailMadLibID = (unsigned int)reader.GetValueInt(6);
        if (!reader.IsValueEmpty(7))
            m_Distance = NagDistanceOrDefault(reader.GetValueFloat(7));
        if (!reader.IsValueEmpty(8))
            ParseNagCombatMode(reader, 8, &m_NagInCombat, &m_NagOutOfCombat);
        return;
    }
    if (!reader.IsValueEmpty(3))
        m_FailMadLibID = (unsigned int)reader.GetValueInt(3);
    if (!reader.IsValueEmpty(4))
        m_Distance = NagDistanceOrDefault(reader.GetValueFloat(4));
    if (!reader.IsValueEmpty(5))
        ParseNagCombatMode(reader, 5, &m_NagInCombat, &m_NagOutOfCombat);
}

// LAB_06ecb800.
bool CActNagDistLeaving::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->m_SpeakerID = _stricmp(m_Speaker.data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    FillNagSpeaker(nag, m_Mission, npc);
    nag->m_Mission = m_Mission;
    // A label target, else ("" or "position") no speaker and the leaving-area line.
    unsigned int targetObjectID = 0;
    if (m_Target.length != 0 && _stricmp(m_Target.data, "position") != 0)
    {
        targetObjectID = m_Mission->GetLabelObjectID(&m_Target);
    }
    else
    {
        nag->m_SpeakerID = 0;
        nag->m_LeavingArea = 1;
    }
    nag->m_TargetID = targetObjectID;
    nag->m_Distance = m_Distance;
    nag->m_FailMadLibID = m_FailMadLibID;
    nag->m_NagInCombat = m_NagInCombat;
    nag->m_NagOutOfCombat = m_NagOutOfCombat;
    nag->m_PositionMode = m_HasPosition;
    if (m_HasPosition != 0)
        nag->m_Position = m_Position;
    ReplaceNag(m_Mission, m_NagID, nag);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_NagDistTowards
// ---------------------------------------------------------------------------------------

// FUN_06ecb9e0.
CActNagDistTowards::CActNagDistTowards(CMissionScript* inMission)
    : CAct(inMission)
    , m_NagID(0)
    , m_Distance(4000.0f)
    , m_FailMadLibID(1)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_NagInCombat(0)
    , m_NagOutOfCombat(1)
{
    m_Speaker.Clear();
    m_Target.Clear();
}

// LAB_06ecba90: s0 "OBJ" (06fb5e98) / "POS" (06fb5e94) picks the form, POS by default. The POS
// form calls is_value_empty(5) / (9) without using them, and its f7 has no -1 default.
void CActNagDistTowards::Parse(INIReader& reader)
{
    bool objectForm = false;
    if (_stricmp(reader.GetValueString(0), "OBJ") == 0)
        objectForm = true;
    else if (_stricmp(reader.GetValueString(0), "POS") == 0)
        objectForm = false;
    m_NagID = CreateID(reader.GetValueString(1));
    m_Speaker = reader.GetValueString(2);
    if (objectForm)
    {
        m_Target = reader.GetValueString(3);
        if (!reader.IsValueEmpty(4))
            m_FailMadLibID = (unsigned int)reader.GetValueInt(4);
        if (!reader.IsValueEmpty(5))
            m_Distance = NagDistanceOrDefault(reader.GetValueFloat(5));
        if (!reader.IsValueEmpty(6))
            ParseNagCombatMode(reader, 6, &m_NagInCombat, &m_NagOutOfCombat);
        return;
    }
    (void)reader.IsValueEmpty(5);
    (void)reader.IsValueEmpty(9);
    float const z = reader.GetValueFloat(5);
    float const y = reader.GetValueFloat(4);
    float const x = reader.GetValueFloat(3);
    m_Position = {x, y, z};
    if (!reader.IsValueEmpty(6))
        m_FailMadLibID = (unsigned int)reader.GetValueInt(6);
    if (!reader.IsValueEmpty(7))
        m_Distance = reader.GetValueFloat(7);
    if (!reader.IsValueEmpty(8))
        ParseNagCombatMode(reader, 8, &m_NagInCombat, &m_NagOutOfCombat);
}

// LAB_06ecbda0.
bool CActNagDistTowards::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->m_SpeakerID = _stricmp(m_Speaker.data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    FillNagSpeaker(nag, m_Mission, npc);
    nag->m_Mission = m_Mission;
    nag->m_NagInCombat = m_NagInCombat;
    nag->m_NagOutOfCombat = m_NagOutOfCombat;
    nag->m_PositionMode = 1;
    if (m_Target.length != 0)
    {
        nag->m_TargetID = m_Mission->GetLabelObjectID(&m_Target);
        Matrix orientation;
        pub::SpaceObj::GetLocation(nag->m_TargetID, nag->m_Position, orientation);
    }
    else
    {
        nag->m_Position = m_Position;
        nag->m_TargetID = 0;
    }
    nag->m_Distance = m_Distance;
    nag->m_FailMadLibID = m_FailMadLibID;
    ReplaceNag(m_Mission, m_NagID, nag);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_NagOff
// ---------------------------------------------------------------------------------------

// FUN_06ecc310.
CActNagOff::CActNagOff(CMissionScript* inMission)
    : CAct(inMission)
    , m_NagID(0)
{
}

// FUN_06ec7900.
void CActNagOff::Parse(INIReader& reader)
{
    m_NagID = CreateID(reader.GetValueString(0));
}

// LAB_06ecc370.
bool CActNagOff::Execute()
{
    std::map<unsigned int, CMissionNag*>::iterator it = m_Mission->m_Nags.find(m_NagID);
    if (it == m_Mission->m_Nags.end())
        return true;
    if (it->second != nullptr)
        delete it->second;
    m_Mission->m_Nags.erase(it);
    return true;
}
