// The nag objects of a mission (the values of CMissionScript::Nags, with the dispatcher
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
        std::map<unsigned int, MsnNpc>::iterator it = mission->MissionNpcs.find(slot->NpcID.ID);
        if (it == mission->MissionNpcs.end())
            return nullptr;
        return &it->second;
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

// FUN_06ecf050 (thiscall on the +0x204 map).
void CMissionScript::ReplaceNag(unsigned int id, CMissionNag* nag)
{
    std::map<unsigned int, CMissionNag*>::iterator it = Nags.find(id);
    if (it != Nags.end())
    {
        if (it->second != nullptr)
            delete it->second;
        Nags.erase(it);
    }
    if (!Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(id, nag)).second)
        delete nag;
}

// Inlined in the nag ctors. Retail leaves +0x10 unset; every creator writes it.
CMissionNag::CMissionNag()
    : SpeakerID(0)
    , PlayerID(0)
    , SystemID(0)
    , SpeakerCostume(nullptr)
    , VoiceID(0)
    , LineID(0)
    , SpeakerNameID(0)
    , Done(0)
{
}

// FUN_06ecf4f0 -> FUN_06ecc2e0.
CMissionNag::~CMissionNag()
{
}

// The stores every nag Act makes after the new; the player state's system record is not
// null-tested.
void CMissionNag::FillSpeaker(CMissionScript* mission, MsnNpc* npc)
{
    PlayerID = mission->PlayerID;
    SystemID = mission->PlayerState->GetSystemRecord()->GetSystemID();
    SpeakerCostume = npc != nullptr ? &npc->Appearance : nullptr;
    VoiceID = npc != nullptr ? npc->Voice : 0;
    SpeakerNameID = npc != nullptr ? (unsigned int)npc->IndividualName : 1;
}

// FUN_06ecf190.
void CMissionNag::Say(char const* name)
{
    CContentPlayerState* const player = FindContentPlayerState(PlayerID);
    if (player == nullptr)
        return;
    // A docking ship is not nagged.
    unsigned int const shipID = player->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0 && pub::AI::GetBehaviorID(shipID) == BEHAVIOR_DOCK)
        return;
    if ((SpeakerID & ID_VALUE_MASK) == 0)
    {
        // No speaker: the NN line "<Name>_01-".
        char text[0x40];
        sprintf(text, "%s_0%d-", name, 1);
        LineID = pub::GetNicknameID(text);
        pub::Player::SendNNMessage(PlayerID, LineID);
        return;
    }
    // A voice line of the speaker (DAT_06fb6064 = "-").
    FixedString<0x40> line;
    line.Clear();
    if (PickVoiceLine(name, "-", VoiceID, &line) != 0)
        return;
    LineID = pub::GetNicknameID(line.Data);
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    if (system == nullptr || state == nullptr)
        return;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return;
    // A speaker in the player's system talks itself.
    unsigned int speakerSystem = 0;
    pub::SpaceObj::GetSystem(SpeakerID, speakerSystem);
    if ((speakerSystem & ID_VALUE_MASK) != 0 && speakerSystem == state->GetSystemID())
    {
        system->SendComm(SpeakerID, state->GetShipID(), LineID, 0, 0, nullptr, 0.5f);
        return;
    }
    // Otherwise an anonymous comm with the [NPC] voice, name and costume.
    system->SendComm(0, state->GetShipID(), LineID, VoiceID, SpeakerNameID, SpeakerCostume, 0.5f);
}

// Inlined in LAB_06ecc080.
CMissionNagGreet::CMissionNagGreet()
{
    MessageIDs.push_back(pub::Controller::Message::LAUNCH_COMPLETE);
}

// FUN_06ecf310: the player's ship, at its launch, greeted by a speaker of the player's system.
bool CMissionNagGreet::HandleMessage(pub::Controller::Message /*MessageId*/, void const* messageParms)
{
    pub::Controller::LaunchCompleteMessage const* launch =
        static_cast<pub::Controller::LaunchCompleteMessage const*>(messageParms);
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    if ((SpeakerID & ID_VALUE_MASK) == 0 || system == nullptr || state == nullptr)
        return true;
    if (state->GetShipID() != launch->ShipID)
        return true;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return true;
    // The speaker taken as a ship; IsInCombat is its slot 2.
    CContentShipBase* const speaker = static_cast<CContentShipBase*>(system->FindSpaceObj(SpeakerID));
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
    : Mission(nullptr)
    , TargetID(0)
    , Distance(2000.0f)
    , FailMadLibID(1)
    , Position{0.0f, 0.0f, 0.0f}
    , LastPosition{0.0f, 0.0f, 0.0f}
    , Threshold(0.0f)
    , PositionMode(0)
    , NagInCombat(0)
    , NagOutOfCombat(1)
    , LeavingArea(0)
    , TimerID(0)
    , Armed(0)
    , NagsLeft(4)
{
    MessageIDs.push_back(pub::Controller::Message::HEARTBEAT);
    MessageIDs.push_back(pub::Controller::Message::COMM_COMPLETE);
    MessageIDs.push_back(pub::Controller::Message::TIMER_EXPIRED);
    MessageIDs.push_back(pub::Controller::Message::TRADELANE_ENTER);
    MessageIDs.push_back(pub::Controller::Message::DOCK_COMPLETE);
    MessageIDs.push_back(pub::Controller::Message::DOCK_EVENT);
}

// LAB_06ecf5b0 (SetDesiredMissionState = mission vtbl +0x74).
bool CMissionNagDist::CountDown()
{
    --NagsLeft;
    if (NagsLeft != 0)
        return true;
    Mission->SetDesiredMissionState(MISSION_STATE_FAIL, FailMadLibID);
    return false;
}

// FUN_06ecf510: no line while the speaker NPC flies in the player's formation (+0x154).
// Without a speaker every line spends a nag (slot 3).
void CMissionNagDist::Say(char const* name)
{
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    CContentNpcShip* const npc =
        (SpeakerID & ID_VALUE_MASK) != 0 ? Mission->FindNpcByID(&SpeakerID) : nullptr;
    CContentPlayerShip* const ship = state != nullptr ? state->GetShipObject() : nullptr;
    bool const sameGroup = npc != nullptr && ship != nullptr &&
                            npc->GetFormationID() == ship->GetFormationID() && npc->GetFormationID() != NO_FORMATION_ID;
    if (!sameGroup)
    {
        if (PositionMode != 0)
            CMissionNag::Say(LeavingArea != 0 ? "nag_leaving_mission_area" : "nag_pos");
        else
            CMissionNag::Say(name);
    }
    if ((SpeakerID & ID_VALUE_MASK) == 0)
        CountDown();
}

// Inlined in LAB_06ecf5d0; the timer id comes from DAT_06fce76c.
void CMissionNagDist::StartTimer()
{
    Threshold = 900.0f;
    unsigned int const id = g_ContentNextUniqueID;
    g_ContentNextUniqueID = id + 1;
    TimerID = id;
    pub::Controller::TimerExpired timer;
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(Mission->ControllerID, timer, 20.0f);
}

// LAB_06ecf5d0. True on every path but message 0xb, which returns CountDown's result.
bool CMissionNagDist::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    CSystemInfo* const system = FindSystemInfo(&SystemID);
    if (system == nullptr)
        return true;
    CContentPlayerState* const state = FindContentPlayerState(PlayerID);
    if (state == nullptr)
        return true;
    if ((state->GetShipID() & ID_VALUE_MASK) == 0)
        return true;

    if (messageID == Message::HEARTBEAT)
    {
        // A target object refreshes the position.
        if ((TargetID & ID_VALUE_MASK) != 0)
        {
            Matrix orientation;
            pub::SpaceObj::GetLocation(TargetID, Position, orientation);
        }
        if (Armed != 0)
            return true;
        // Armed once the player is farther than Distance (only when D*D is below; unordered
        // returns).
        Vector here;
        state->GetPosition(&here);
        double const DX = (double)Position.x - (double)here.x;
        double const DY = (double)Position.y - (double)here.y;
        double const DZ = (double)Position.z - (double)here.z;
        double const distSq = DZ * DZ + DY * DY + DX * DX;
        double const range = (double)Distance;
        if (!(range * range < distSq))
            return true;
        state->GetPosition(&LastPosition);
        Armed = 1;
        StartTimer();
        return true;
    }
    if (messageID == Message::COMM_COMPLETE)
    {
        // The speaker's (or an anonymous) comm of the last line finished (result 0) spends a
        // nag.
        pub::Controller::CommCompleteMessage const* done =
            static_cast<pub::Controller::CommCompleteMessage const*>(messageParms);
        if (SpeakerID != done->SpeakerID && (done->SpeakerID & ID_VALUE_MASK) != 0)
            return true;
        if (LineID != done->LastTextID)
            return true;
        if (done->Result != 0)
            return true;
        return CountDown();
    }
    if (messageID == Message::TIMER_EXPIRED)
    {
        // The nag timer. Nag when the player came less than Threshold closer since the last
        // check and is still farther than Distance (unordered disarms); otherwise disarm.
        if (Armed == 0)
            return true;
        if (static_cast<pub::Controller::TimerExpired const*>(messageParms)->TimerID != TimerID)
            return true;
        float const lastX = (float)((double)LastPosition.x - Position.x);
        float const lastY = (float)((double)LastPosition.y - Position.y);
        float const lastZ = (float)((double)LastPosition.z - Position.z);
        Vector here;
        state->GetPosition(&here);
        double const EX = (double)here.x - (double)Position.x;
        double const EY = (double)here.y - (double)Position.y;
        double const EZ = (double)here.z - (double)Position.z;
        double const hereDist = sqrt(EZ * EZ + EY * EY + EX * EX);
        double const lastDist = sqrt((double)lastZ * lastZ +
                                     (double)lastY * lastY +
                                     (double)lastX * lastX);
        if (!(lastDist - hereDist < (double)Threshold) ||
            !(hereDist > (double)Distance))
        {
            TimerID = 0;
            Armed = 0;
            NagsLeft = 4;
            return true;
        }
        state->GetPosition(&LastPosition);
        unsigned int type = 0;
        if ((TargetID & ID_VALUE_MASK) == 0)
        {
            Say("nag_pos");
        }
        else if (pub::SpaceObj::GetType(TargetID, type) == 0)
        {
            if ((type & OBJ_SHIP_MASK) != 0)
            {
                // A ship target, by its combat flag (slot 2).
                CContentShipBase* const target =
                    static_cast<CContentShipBase*>(system->FindSpaceObj(TargetID));
                if (target != nullptr)
                {
                    if (target->IsInCombat() && NagInCombat != 0)
                        Say("nag_dst_ship");
                    else if (!target->IsInCombat() && NagOutOfCombat != 0)
                        Say("nag_pos");
                    else
                        Armed = 0;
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
        if (Armed == 0)
            return true;
        state->GetPosition(&LastPosition);
        StartTimer();
        return true;
    }
    if (messageID == Message::DOCK_COMPLETE)
    {
        // The player's ship jumped through the gate target.
        pub::Controller::DockCompleteMessage const* const docked =
            static_cast<pub::Controller::DockCompleteMessage const*>(messageParms);
        unsigned int type = 0;
        if (pub::SpaceObj::GetType(TargetID, type) != 0)
            return true;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return true;
        if (TargetID != docked->DockID)
            return true;
        if (state->GetShipID() != docked->ShipID)
            return true;
        Done = 1;
        return true;
    }
    if (messageID == Message::TRADELANE_ENTER)
    {
        // The player's ship entered the trade lane at the target.
        pub::Controller::TradelaneMessage const* lane =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        if (TargetID != lane->EntranceRingID)
            return true;
        if (state->GetShipID() != lane->ShipID)
            return true;
        Done = 1;
        return true;
    }
    if (messageID != Message::DOCK_EVENT)
        return true;

    // The player's ship docks with the target: a station whose docking target is the entry's
    // base, or the docking ring itself.
    pub::Controller::DockEventMessage const* const dock =
        static_cast<pub::Controller::DockEventMessage const*>(messageParms);
    unsigned int const docker = dock->ShipID;
    if (docker != state->GetShipID())
        return true;
    if ((docker & ID_VALUE_MASK) == 0)
        return true;
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(TargetID, type) != 0)
        return true;
    unsigned int dockTarget = 0;
    pub::SpaceObj::GetDockingTarget(TargetID, dockTarget);
    if ((type & OBJ_STATION) != 0 && (dock->BaseID & ID_VALUE_MASK) != 0 && dockTarget == dock->BaseID)
    {
        Done = 1;
        return true;
    }
    if ((type & OBJ_DOCKING_RING) != 0 && TargetID == dock->TargetID)
        Done = 1;
    return true;
}

// FUN_06ecef10.
void CMissionScript::DispatchNagMessage(pub::Controller::Message messageID,
                                        void const* messageParms)
{
    std::map<unsigned int, CMissionNag*>& nags = this->Nags;
    // System enter moves the player's nags to the new system.
    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        std::map<unsigned int, CMissionNag*>::iterator it = nags.begin();
        for (; it != nags.end(); ++it)
        {
            if (it->second->PlayerID == systemEnter->PlayerID)
                it->second->SystemID = systemEnter->SystemID;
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
        std::vector<pub::Controller::Message>::const_iterator idIt = nag->MessageIDs.begin();
        for (; idIt != nag->MessageIDs.end(); ++idIt)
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
        if (it->second->Done != 0)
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
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    CMissionNagGreet* const nag = new CMissionNagGreet();
    // DAT_06fb57a0 = "none".
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    // The speaker id is resolved even for "none".
    nag->SpeakerID = m_Mission->GetLabelObjectID(&m_Speaker);
    nag->FillSpeaker(m_Mission, npc);
    // Unlike the distance nags, an existing id keeps its nag and the new one is deleted.
    if (!m_Mission->Nags.insert(std::map<unsigned int, CMissionNag*>::value_type(m_NagID, nag)).second)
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
    if (_stricmp(m_Target.Data, "position") == 0)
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
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    // A label target, else ("" or "position") no speaker and the leaving-area line.
    unsigned int targetObjectID = 0;
    if (m_Target.Length != 0 && _stricmp(m_Target.Data, "position") != 0)
    {
        targetObjectID = m_Mission->GetLabelObjectID(&m_Target);
    }
    else
    {
        nag->SpeakerID = 0;
        nag->LeavingArea = 1;
    }
    nag->TargetID = targetObjectID;
    nag->Distance = m_Distance;
    nag->FailMadLibID = m_FailMadLibID;
    nag->NagInCombat = m_NagInCombat;
    nag->NagOutOfCombat = m_NagOutOfCombat;
    nag->PositionMode = m_HasPosition;
    if (m_HasPosition != 0)
        nag->Position = m_Position;
    m_Mission->ReplaceNag(m_NagID, nag);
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
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    MsnNpc* npc = nullptr;
    if (_stricmp(m_Speaker.Data, "none") != 0)
        npc = FindNagSpeakerNpc(m_Mission, &m_Speaker);
    CMissionNagDist* const nag = new CMissionNagDist();
    nag->SpeakerID = _stricmp(m_Speaker.Data, "none") != 0 ? m_Mission->GetLabelObjectID(&m_Speaker) : 0;
    nag->FillSpeaker(m_Mission, npc);
    nag->Mission = m_Mission;
    nag->NagInCombat = m_NagInCombat;
    nag->NagOutOfCombat = m_NagOutOfCombat;
    nag->PositionMode = 1;
    if (m_Target.Length != 0)
    {
        nag->TargetID = m_Mission->GetLabelObjectID(&m_Target);
        Matrix orientation;
        nag->FetchTargetPosition(orientation);
    }
    else
    {
        nag->Position = m_Position;
        nag->TargetID = 0;
    }
    nag->Distance = m_Distance;
    nag->FailMadLibID = m_FailMadLibID;
    m_Mission->ReplaceNag(m_NagID, nag);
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
    std::map<unsigned int, CMissionNag*>::iterator it = m_Mission->Nags.find(m_NagID);
    if (it == m_Mission->Nags.end())
        return true;
    if (it->second != nullptr)
        delete it->second;
    m_Mission->Nags.erase(it);
    return true;
}
