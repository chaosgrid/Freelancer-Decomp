// The nag objects of a mission (CMissionNag and its greet / distance kinds, the values of
// CMissionScript::Nags) and the actions that create and remove them (Act_NagGreet,
// Act_NagDistLeaving, Act_NagDistTowards, Act_NagOff). The bodies are in MissionNag.cpp.
//
// Retail: Content.dll.

#pragma once

#include "MissionAct.h"
#include "Server/Controller.h"

#include <vector>

struct MsnNpc;

// ---------------------------------------------------------------------------------------
// Nag objects: the values of CMissionScript::Nags (id -> object), created by
// Act_NagGreet / Act_NagDistTowards / Act_NagDistLeaving, erased by Act_NagOff, fed by
// CMissionScript::DispatchNagMessage and deleted by CMissionScript::EndMission and the
// mission's dtor.
// ---------------------------------------------------------------------------------------

// Base nag: one nag line source of a mission, fed the messages listed in MessageIDs.
class CMissionNag
{
public:
    CMissionNag();
    virtual ~CMissionNag();

    // One message of MessageIDs.
    virtual bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) = 0;
    // Sends the nag line name to the player.
    virtual void Say(char const* name);

    // The stores every nag Act makes after the new; the player state's system record is not
    // null-tested.
    void FillSpeaker(CMissionScript* mission, MsnNpc* npc);


    unsigned int SpeakerID;           // SpaceObj id of the speaker label (0 = none)

    unsigned int PlayerID;

    unsigned int SystemID;            // the player's system (SYSTEM_ENTER updates it)

    Costume const* SpeakerCostume;    // &[NPC] space_costume of the speaker, or null
    unsigned int VoiceID;             // [NPC] voice, or 0
    unsigned int LineID;              // GetNicknameID of the last line
    unsigned int SpeakerNameID;       // [NPC] individual_name, or 1

    unsigned char Done;              // set: DispatchNagMessage removes the object
    std::vector<pub::Controller::Message> MessageIDs; // messages HandleMessage gets
};

// Greet nag: message LAUNCH_COMPLETE.
class CMissionNagGreet : public CMissionNag
{
public:
    CMissionNagGreet();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
};

// Distance nag: messages HEARTBEAT, COMM_COMPLETE, TIMER_EXPIRED, TRADELANE_ENTER,
// DOCK_COMPLETE and DOCK_EVENT.
class CMissionNagDist : public CMissionNag
{
public:
    CMissionNagDist();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
    void Say(char const* name) override;
    // One nag spent; the last one fails the mission with FailMadLibID.
    virtual bool CountDown();

    // pub::SpaceObj::GetLocation of the target into Position.
    void FetchTargetPosition(Matrix& orientation) { pub::SpaceObj::GetLocation(TargetID, Position, orientation); }


private:
    // Arms the nag timer: threshold 900, a new unique timer id, pub::SetTimer for 20 seconds.
    void StartTimer();

public:
    CMissionScript* Mission;
    unsigned int TargetID;            // SpaceObj id of the target label (0 = position)
    float Distance;
    unsigned int FailMadLibID;
    Vector Position;                  // the target's position
    Vector LastPosition;              // the player's position at the last check
    float Threshold;                  // 900.0 per timer start
    unsigned char PositionMode;      // Say speaks the position lines
    unsigned char NagInCombat;
    unsigned char NagOutOfCombat;
    unsigned char LeavingArea;       // "nag_leaving_mission_area"
    unsigned int TimerID;             // pub::SetTimer id
    unsigned char Armed;
    int NagsLeft;
};

// Act_NagGreet: adds a greet nag under m_NagID.
class CActNagGreet : public CAct
{
public:
    explicit CActNagGreet(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_NagID;      // CreateID(s0)
    FixedString<0x30> m_Speaker;
};

// Act_NagDistLeaving: adds a distance nag under m_NagID, replacing one with the same id.
class CActNagDistLeaving : public CAct
{
public:
    explicit CActNagDistLeaving(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_NagID;             // CreateID(s0)
    FixedString<0x30> m_Speaker;
    FixedString<0x30> m_Target;           // s2 (label, or "position")
    Vector m_Position;                // f3..f5 with "position"
    unsigned char m_HasPosition;
    float m_Distance;
    unsigned int m_FailMadLibID;
    unsigned char m_NagInCombat;
    unsigned char m_NagOutOfCombat;
};

// Act_NagDistTowards: adds a distance nag under m_NagID, replacing one with the same id.
class CActNagDistTowards : public CAct
{
public:
    explicit CActNagDistTowards(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_NagID;             // CreateID(s1)
    FixedString<0x30> m_Speaker;
    FixedString<0x30> m_Target;           // s3 ("OBJ" form)
    float m_Distance;
    unsigned int m_FailMadLibID;
    Vector m_Position;                // f3..f5 ("POS" form)
    unsigned char m_NagInCombat;
    unsigned char m_NagOutOfCombat;
};

// Act_NagOff: removes the nag under m_NagID.
class CActNagOff : public CAct
{
public:
    explicit CActNagOff(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_NagID; // CreateID(s0)
};
