// The nag objects of a mission (CMissionNag and its greet / distance kinds, the values of
// CMissionScript::m_Nags) and the actions that create and remove them (Act_NagGreet,
// Act_NagDistLeaving, Act_NagDistTowards, Act_NagOff). The bodies are in MissionNag.cpp.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#pragma once

#include "MissionAct.h"   // CAct
#include "Server/Controller.h"

#include <vector>

struct MsnNpc;

// ---------------------------------------------------------------------------------------
// Nag objects: the values of the mission's +0x204 map (id -> object), created by
// Act_NagGreet / Act_NagDistTowards / Act_NagDistLeaving, erased by Act_NagOff, fed by the
// dispatcher tail (FUN_06ecef10) and deleted by slot 22 and the dtor.
// ---------------------------------------------------------------------------------------

// Base nag. Vtable 06fb5eb4 (set by the dtor body FUN_06ecc2e0): +0x00 FUN_06ecf4f0 (scalar
// deleting dtor), +0x04 purecall, +0x08 FUN_06ecf190. No ctor of its own (inlined).
class CMissionNag
{
public:
    CMissionNag();
    virtual ~CMissionNag();

    // +0x04 (RET 8): one message of m_MessageIDs.
    virtual bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) = 0;
    // +0x08 FUN_06ecf190 (RET 4): send the nag line Name to the player.
    virtual void Say(char const* name);

    // The stores every nag Act makes after the new; the player state's system record is not
    // null-tested.
    void FillSpeaker(CMissionScript* mission, MsnNpc* npc);

    void SetSpeakerID(unsigned int value) { m_SpeakerID = value; }
    unsigned int GetPlayerID() const { return m_PlayerID; }
    void SetSystemID(unsigned int value) { m_SystemID = value; }
    unsigned int GetLineID() const { return m_LineID; }
    unsigned char GetDone() const { return m_Done; }
    std::vector<pub::Controller::Message> const& GetMessageIDs() const { return m_MessageIDs; }

protected:
    unsigned int m_SpeakerID;           // +0x04 SpaceObj id of the speaker label (0 = none)

private:
    unsigned int m_PlayerID;            // +0x08

protected:
    unsigned int m_SystemID;            // +0x0c the player's system (message 0x3b updates it)

private:
    Costume const* m_SpeakerCostume;    // +0x10 &[NPC] space_costume of the speaker, or null
    unsigned int m_VoiceID;             // +0x14 [NPC] voice, or 0
    unsigned int m_LineID;              // +0x18 GetNicknameId of the last line
    unsigned int m_SpeakerNameID;       // +0x1c [NPC] individual_name, or 1

protected:
    unsigned char m_Done;              // +0x20 set -> FUN_06ecef10 unlinks the object
    std::vector<pub::Controller::Message> m_MessageIDs; // +0x24 messages HandleMessage gets
};

// Greet nag: new(0x34), ctor inline in LAB_06ecc080, vtable 06fb5ea8; messages {0x28}.
class CMissionNagGreet : public CMissionNag
{
public:
    CMissionNagGreet();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override; // FUN_06ecf310
};

// Distance nag: new(0x70), ctor FUN_06ecf3a0, vtable 06fb6098; messages
// {0x20, 0xb, 0x3e, 0x16, 0x11, 0x27}.
class CMissionNagDist : public CMissionNag
{
public:
    CMissionNagDist();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override; // LAB_06ecf5d0
    void Say(char const* name) override;                                  // FUN_06ecf510
    // +0x0c LAB_06ecf5b0: one nag spent; the last one fails the mission with m_FailMadLibID.
    virtual bool CountDown();

    // pub::SpaceObj::GetLocation of the target into m_Position.
    void FetchTargetPosition(Matrix& orientation) { pub::SpaceObj::GetLocation(m_TargetID, m_Position, orientation); }

    void SetMission(CMissionScript* value) { m_Mission = value; }
    void SetTargetID(unsigned int value) { m_TargetID = value; }
    void SetDistance(float value) { m_Distance = value; }
    void SetFailMadLibID(unsigned int value) { m_FailMadLibID = value; }
    void SetPosition(Vector const& value) { m_Position = value; }
    void SetPositionMode(unsigned char value) { m_PositionMode = value; }
    void SetNagInCombat(unsigned char value) { m_NagInCombat = value; }
    void SetNagOutOfCombat(unsigned char value) { m_NagOutOfCombat = value; }
    void SetLeavingArea(unsigned char value) { m_LeavingArea = value; }

private:
    // Arms the nag timer: threshold 900, a new unique timer id, pub::SetTimer for 20 seconds.
    void StartTimer();

    CMissionScript* m_Mission;          // +0x34
    unsigned int m_TargetID;            // +0x38 SpaceObj id of the target label (0 = position)
    float m_Distance;                   // +0x3c (ctor 2000.0)
    unsigned int m_FailMadLibID;        // +0x40 (ctor 1)
    Vector m_Position;                  // +0x44 the target's position
    Vector m_LastPosition;              // +0x50 the player's position at the last check
    float m_Threshold;                  // +0x5c (900.0 per timer start)
    unsigned char m_PositionMode;      // +0x60 Say speaks the position lines (ctor 0)
    unsigned char m_NagInCombat;       // +0x61 (ctor 0)
    unsigned char m_NagOutOfCombat;    // +0x62 (ctor 1)
    unsigned char m_LeavingArea;       // +0x63 (ctor 0) "nag_leaving_mission_area"
    unsigned int m_TimerID;             // +0x64 pub::SetTimer id (DAT_06fce76c)
    unsigned char m_Armed;             // +0x68 (ctor 0)
    int m_NagsLeft;                     // +0x6c (ctor 4)
};

// Act_NagGreet: new(0x44), ctor FUN_06ecbf90, vtable 06fb5e9c.
class CActNagGreet : public CAct
{
public:
    explicit CActNagGreet(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecc000
    bool Execute() override;                 // LAB_06ecc080

private:
    unsigned int m_NagID;      // +0x0c ID_String CreateID(s0)
    FixedString<0x30> m_Speaker;   // +0x10 s1
};

// Act_NagDistLeaving: new(0x94), ctor FUN_06ecb4a0, vtable 06fb5e48.
class CActNagDistLeaving : public CAct
{
public:
    explicit CActNagDistLeaving(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecb550
    bool Execute() override;                 // LAB_06ecb800

private:
    unsigned int m_NagID;             // +0x0c ID_String CreateID(s0)
    FixedString<0x30> m_Speaker;          // +0x10 s1
    FixedString<0x30> m_Target;           // +0x44 s2 (label, or "position")
    Vector m_Position;                // +0x78 (ctor 0) f3..f5 with "position"
    unsigned char m_HasPosition;     // +0x84 (ctor 0)
    float m_Distance;                 // +0x88 (ctor 4000.0)
    unsigned int m_FailMadLibID;      // +0x8c (ctor 1)
    unsigned char m_NagInCombat;     // +0x90 (ctor 0)
    unsigned char m_NagOutOfCombat;  // +0x91 (ctor 1)
};

// Act_NagDistTowards: new(0x90), ctor FUN_06ecb9e0, vtable 06fb5e88.
class CActNagDistTowards : public CAct
{
public:
    explicit CActNagDistTowards(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecba90
    bool Execute() override;                 // LAB_06ecbda0

private:
    unsigned int m_NagID;             // +0x0c ID_String CreateID(s1)
    FixedString<0x30> m_Speaker;          // +0x10 s2
    FixedString<0x30> m_Target;           // +0x44 s3 ("OBJ" form)
    float m_Distance;                 // +0x78 (ctor 4000.0)
    unsigned int m_FailMadLibID;      // +0x7c (ctor 1)
    Vector m_Position;                // +0x80 (ctor 0) f3..f5 ("POS" form)
    unsigned char m_NagInCombat;     // +0x8c (ctor 0)
    unsigned char m_NagOutOfCombat;  // +0x8d (ctor 1)
};

// Act_NagOff: new(0x10), ctor FUN_06ecc310, vtable 06fb5ec0.
class CActNagOff : public CAct
{
public:
    explicit CActNagOff(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7900
    bool Execute() override;                 // LAB_06ecc370

private:
    unsigned int m_NagID; // +0x0c ID_String CreateID(s0)
};
