// The mission trigger conditions: one class per Cnd_* key of a mission ini [Trigger] section.
//
// Every Cnd_* key is one retail class created by the opcode factory FUN_06ebb850 and stored at
// trigger+0x04 (one condition per trigger). The factory also pushes the message id(s) the
// condition listens to into trigger+0x18; the id is noted on each class below ("event"). The
// bodies are in MissionCnd.cpp.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#pragma once

#include "Common/INIReader.h"
#include "Server/Controller.h" // pub::Controller::Message (Matches)
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

// Recurring retail idioms:
// - ID_String fields (ID_String::clear in the ctor) are held as unsigned int.
// - "len dword + char[N]" fields are TString<N> (Common): the ctor writes 0/0 and then
//   assigns "" (FUN_06ed0160 for N = 0x30, FUN_06ead6c0 for N = 0x20); every Parse copy
//   is the same clamp-to-N-1 assignment with a null source giving the empty string.
// - FUN_06f49b00(&mission+0x0c) followed by a read of the mission's cached player state
//   (+0x08): the port looks the state up with FindContentPlayerState(PlayerId) (see
//   MissionCnd.cpp GetMissionPlayerState).

class INIReader;
struct CMissionScript;

// Base condition. Vtable 06fb565c: +0x00 LAB_06ebf6d0 (scalar deleting dtor),
// +0x04/+0x08 purecall, +0x0c/+0x10 FUN_06ebf720 (no-op), +0x14/+0x18 FUN_06ebf6f0 (no-op).
// Fields: +0x04 owning mission (trigger+0x14), +0x08 ID_String cleared by the ctor and set
// to the owning trigger's id by the factory (trigger+0x2c).
// Derived classes use the dtor FUN_06ec44a0 (FUN_06ec44c0 restores the base vptr).
class CCnd
{
public:
    explicit CCnd(CMissionScript* inMission);
    virtual ~CCnd();

    // +0x04: reads the rest of the Cnd_* line.
    virtual void Parse(INIReader& reader) = 0;
    // +0x08: FUN_06eb9af0 passes (event id, message parms); FUN_06eb82c0 passes (-1, null)
    // when the trigger is activated.
    virtual bool Matches(pub::Controller::Message eventID, void const* eventParms) = 0;
    // +0x0c: called by FUN_06eb82c0 on activation and by FUN_06ebb830 on re-arm.
    virtual void OnActivate();
    // +0x10: base FUN_06ebf720 (no-op). The name is a guess.
    virtual void OnMissionEnd();
    // +0x14: writes the condition state into the save file (Cnd_Timer LAB_06ec16c0 fprintf).
    virtual void Save(FILE* file);
    // +0x18: reads it back (Cnd_Timer FUN_06ec16e0 walks the current section).
    virtual void Load(INIReader* reader);

    // FUN_06ebf700 (shared with Act by /OPT:ICF): +0x08 = id.
    void SetTriggerID(unsigned int id);

protected:
    CMissionScript* m_Mission; // +0x04

private:
    unsigned int m_TriggerID;  // +0x08 ID_String
};

// Cnd_BaseEnter: new(0x10), ctor inline in FUN_06ebb850 (06ebb8c0), vtable 06fb5770,
// event 1 (inline push at 06ebb8f4). Cnd_BaseExit: same class shape, vtable 06fb5744,
// event 2. Parse FUN_06ebf770, Matches LAB_06ebf750 (both shared).
class CCndBaseEnter : public CCnd
{
public:
    explicit CCndBaseEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebf770
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ebf750

private:
    unsigned int m_BaseID; // +0x0c (ctor 0; "ANY" leaves 0 = any base)
};

class CCndBaseExit : public CCnd
{
public:
    explicit CCndBaseExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebf770
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ebf750

private:
    unsigned int m_BaseID; // +0x0c
};

// Cnd_CargoScanned: new(0x7c), ctor inline (06ebb9c2), vtable 06fb5710, event 3.
class CCndCargoScanned : public CCnd
{
public:
    explicit CCndCargoScanned(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebf810
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ebf940
    void OnActivate() override;                                 // LAB_06ebf8f0

private:
    FixedString<0x30> m_ScannerLabel; // +0x0c
    FixedString<0x30> m_ScannedLabel; // +0x40
    unsigned int m_ScannerID;    // +0x74 (ctor 0) resolved id, written by OnActivate
    unsigned int m_ScannedID;    // +0x78 (ctor 0) resolved id, written by OnActivate
};

// Cnd_CharSelect: new(0x38), ctor inline (06ebba73), vtable 06fb56e4, event 0x1b.
// Cnd_RumorHeard shares the Parse (FUN_06ebfa20) and the layout (vtable 06fb51dc).
class CCndCharSelect : public CCnd
{
public:
    explicit CCndCharSelect(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebfa20
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ebfac0

private:
    unsigned int m_LocationID;  // +0x0c pub::GF::FindLocation(base, s1)
    FixedString<0x20> m_Character;  // +0x10 s0
    unsigned int m_BaseID;      // +0x34 pub::GetBaseID(s2)
};

// Cnd_CommComplete: new(0x48), ctor inline (06ebbb0e), vtable 06fb56b4, event 0xb.
class CCndCommComplete : public CCnd
{
public:
    explicit CCndCommComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec0ee0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec0f90
    void OnActivate() override;                                 // FUN_06ec0f70

private:
    FixedString<0x30> m_SourceLabel;  // +0x0c optional s1
    unsigned int m_CommID;        // +0x40 pub::GetNicknameId(s0)
    unsigned int m_SourceObjID;   // +0x44 FUN_06f15940(+0x0c)
};

// CCndCmpToPlane::Side, the "inside" / "outside" of the script line.
enum CndPlaneSide
{
    CND_PLANE_INSIDE = 0,
    CND_PLANE_OUTSIDE = 1
};

// Cnd_CmpToPlane: new(0x58), ctor inline (06ebbb9f), vtable 06fb5688, event 0x20.
class CCndCmpToPlane : public CCnd
{
public:
    explicit CCndCmpToPlane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec0ff0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec10e0
    void OnActivate() override;                                 // FUN_06ec10c0

private:
    FixedString<0x30> m_ObjectLabel; // +0x0c s1
    float m_PlaneA;              // +0x40 f2 (not set by the ctor)
    float m_PlaneB;              // +0x44 f3
    float m_PlaneC;              // +0x48 f4
    float m_PlaneD;              // +0x4c f5
    int m_Side;                  // +0x50 "inside" 0 / "outside" 1 (not set by the ctor)
    unsigned int m_ObjectID;     // +0x54 (ctor 0) FUN_06f15940(+0x0c)
};

// CCndDestroyed::Mode: the s2 keywords; SILENT / EXPLODE are compared with message 0x39's
// destroy type (parms +0x10).
enum CndDestroyedMode
{
    CND_DESTROYED_SILENT = 0x0,                 // "SILENT"
    CND_DESTROYED_EXPLODE = 0x1,                // "EXPLODE"
    CND_DESTROYED_ALL_IGNORE_LANDING = 0x3e6,   // "ALL_IGNORE_LANDING" (the default)
    CND_DESTROYED_ALL = 0x3e7,                  // "ALL"
};

// Cnd_Destroyed: new(0x54), ctor inline (06ebbc33), vtable 06fb5640, event 0x39.
class CCndDestroyed : public CCnd
{
public:
    explicit CCndDestroyed(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec0b90
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec0cf0
    void OnActivate() override;                                 // FUN_06ec0cc0
    void Save(FILE* file) override;                             // LAB_06ec0e70
    void Load(INIReader* reader) override;                     // FUN_06ec0e90

private:
    int m_Count;                 // +0x0c destroyed so far (OnActivate 0; not set by the ctor)
    int m_Needed;                // +0x10 (ctor -1) i1 when >= -1
    unsigned int m_Label;        // +0x14 ID_String CreateID(s0)
    FixedString<0x30> m_KillerLabel; // +0x18 optional s3
    unsigned int m_KillerObjID;  // +0x4c (ctor 0) FUN_06f15940(+0x18)
    int m_Mode;                  // +0x50 CndDestroyedMode (ctor CND_DESTROYED_ALL_IGNORE_LANDING)
};

// Cnd_DistCircle: new(0xa4), ctor inline (06ebbce4), vtable 06fb5614, event 0x20.
class CCndDistCircle : public CCnd
{
public:
    explicit CCndDistCircle(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec0360
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec0530
    void OnActivate() override;                                 // FUN_06ec0410

private:
    FixedString<0x30> m_ObjectLabel; // +0x0c s0
    FixedString<0x30> m_CircleObj;   // +0x40 s1
    unsigned int m_CircleObjID;  // +0x74 (ctor 0) pub::GetNicknameId(+0x44)
    // +0x78..+0xa3 are not set by the ctor; OnActivate fills them.
    Vector m_LastPosition;       // +0x78 object position of the previous tick
    Vector m_CircleCenter;       // +0x84 circle object location, then GetRadius's centre
    Vector m_Normal;             // +0x90 circle axis: orientation * (0,0,-1), normalised
    float m_Radius;              // +0x9c pub::SpaceObj::GetRadius
    float m_PlaneOffset;         // +0xa0 -dot(Normal, location)
};

// Cnd_DistShip: new(0x98), ctor inline (06ebbd4b), vtable 06fb55e8, event 0x20.
class CCndDistShip : public CCnd
{
public:
    explicit CCndDistShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec0720
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec0930
    void OnActivate() override;                                 // FUN_06ec08e0
    void Save(FILE* file) override;                             // LAB_06ec0b00
    void Load(INIReader* reader) override;                     // FUN_06ec0b30

private:
    FixedString<0x30> m_ObjectA;      // +0x0c s1
    FixedString<0x30> m_ObjectB;      // +0x40 s2
    float m_DistanceSq;           // +0x74 f3, squared when > 0 (not set by the ctor)
    unsigned char m_Inside;      // +0x78 (ctor 0) "inside" 1 / "outside" 0
    float m_TickTimer;            // +0x7c (OnActivate = +0x80)
    float m_TickInterval;         // +0x80 (ctor 0) f4 when > 0
    int m_TickMode;               // +0x84 (ctor 0) TICK_ALWAYS 0, TICK_TOWARDS 1, TICK_AWAY 2
    float m_LastDistanceSq;       // +0x88 (OnActivate 0) squared distance of the last tick
    unsigned int m_ObjectAID;     // +0x8c (ctor 0) FUN_06f15b90(+0x0c)
    unsigned int m_ObjectBID;     // +0x90 (ctor 0) FUN_06f15b90(+0x40)
};

// Cnd_DistVec: new(0x6c), ctor inline (06ebbdf2), vtable 06fb55c0, event 0x20.
class CCndDistVec : public CCnd
{
public:
    explicit CCndDistVec(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebfb60
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ebfd20
    void OnActivate() override;                                 // FUN_06ebfcf0
    void Save(FILE* file) override;                             // LAB_06ebfe60
    void Load(INIReader* reader) override;                     // FUN_06ebfe90

private:
    float m_PositionX;           // +0x0c f2
    float m_PositionY;           // +0x10 f3
    float m_PositionZ;           // +0x14 f4
    FixedString<0x30> m_ObjectLabel; // +0x18 s1
    float m_DistanceSq;          // +0x4c f5, squared when not <= 0
    unsigned char m_Inside;     // +0x50 (ctor 0)
    float m_TickTimer;           // +0x54 (OnActivate = +0x58)
    float m_TickInterval;        // +0x58 (ctor 0) f6 when >= 0
    int m_TickMode;              // +0x5c (ctor 0)
    float m_LastDistanceSq;      // +0x60 (OnActivate 0) squared distance of the last tick
    unsigned int m_ObjectID;     // +0x64 (ctor 0) FUN_06f15940(+0x18)
};

// Cnd_DistVecLbl: new(0x30), ctor inline (06ebbe6e), vtable 06fb5594, event 0x20 (inline
// push at 06ebbecb).
class CCndDistVecLbl : public CCnd
{
public:
    explicit CCndDistVecLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebfef0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec0280
    void OnActivate() override;                                 // LAB_06ebfff0
    void Save(FILE* file) override;                             // LAB_06ec02f0
    void Load(INIReader* reader) override;                     // FUN_06ec0310

    // FUN_06ec0000 ("any"): ticks while any labelled object is in range.
    bool MatchesAny(float deltaSeconds);
    // FUN_06ec0110: ticks only while every labelled object is in range.
    bool MatchesAll(float deltaSeconds);

private:
    float m_PositionX;       // +0x0c f3
    float m_PositionY;       // +0x10 f4
    float m_PositionZ;       // +0x14 f5
    unsigned int m_Label;    // +0x18 ID_String (ctor DAT_06fcefc8 = CreateID(null)) CreateID(s2)
    float m_DistanceSq;      // +0x1c f6, squared when not <= 0
    unsigned char m_Inside; // +0x20 (ctor 0)
    unsigned char m_Any;    // +0x21 s1 == "any"
    float m_TickTimer;       // +0x24 (OnActivate = +0x28)
    float m_TickInterval;    // +0x28 (ctor 0) f7 when >= 0
};

// Cnd_EncLaunched: new(0x10), ctor inline (06ebbf24), vtable 06fb5568, event 0x100c.
// The message parms are a std::list of launched encounter ids (retail +0x04 = list head,
// node value at +0x08).
class CCndEncLaunched : public CCnd
{
public:
    explicit CCndEncLaunched(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec7900
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec25d0

private:
    unsigned int m_EncounterID; // +0x0c ID_String CreateID(s0)
};

// Cnd_HasMsn: new(0x10), ctor inline (06ebbfaa), vtable 06fb5540, event 0x20.
class CCndHasMsn : public CCnd
{
public:
    explicit CCndHasMsn(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2600
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec26b0

private:
    int m_Wanted; // +0x0c "yes" 0, "no" 1 (not set by the ctor)
};

// Cnd_HealthDec: new(0x80), ctor inline (06ebbffc), vtable 06fb5514, event 0xd.
class CCndHealthDec : public CCnd
{
public:
    explicit CCndHealthDec(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2a90
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec2ba0
    void OnActivate() override;                                 // FUN_06ec2b60

private:
    FixedString<0x30> m_ObjectLabel;   // +0x0c s0
    FixedString<0x30> m_AttackerLabel; // +0x40 optional s2
    float m_Health;                // +0x74 f1 (not set by the ctor)
    unsigned int m_ObjectID;       // +0x78 (ctor 0) FUN_06f15b90(+0x0c)
    unsigned int m_AttackerID;     // +0x7c (ctor 0) FUN_06f15b90(+0x40)
};

// Cnd_InSpace: new(0x10), ctor inline (06ebc0ad), vtable 06fb54ec, event 0x20.
class CCndInSpace : public CCnd
{
public:
    explicit CCndInSpace(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ecdb30
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec2700

private:
    unsigned char m_InSpace; // +0x0c (ctor 1) b0
};

// Cnd_InTradelane: new(0x44), ctor inline (06ebc100), vtable 06fb54c0, event 0x20.
class CCndInTradelane : public CCnd
{
public:
    explicit CCndInTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2750
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec27c0

private:
    FixedString<0x30> m_ObjectLabel; // +0x0c s1
    unsigned char m_InLane;     // +0x40 (ctor 1) b0
};

// Cnd_InZone: new(0x4c), ctor inline (06ebc15e), vtable 06fb5498, event 0x20.
class CCndInZone : public CCnd
{
public:
    explicit CCndInZone(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2850
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec2980
    void OnActivate() override;                                 // FUN_06ec2960

private:
    unsigned char m_InZone;     // +0x0c (ctor 1) b0
    unsigned int m_ZoneFlags;    // +0x10 (ctor 0) OBJECT_ZONE 0x7fc0, EXCLUSION_ZONE 0x30000,
                               //       NEBULA_ZONE 0x8000, DUST_ZONE 0x200000
    FixedString<0x30> m_ObjectLabel; // +0x14 s1
    unsigned int m_ObjectID;     // +0x48 (ctor 0) FUN_06f15b90(+0x14)
};

// Cnd_JumpgateAct: new(0x44), ctor inline (06ebc1bb), vtable 06fb546c, event 0x1007.
class CCndJumpgateAct : public CCnd
{
public:
    explicit CCndJumpgateAct(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2cf0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec2d60

private:
    FixedString<0x30> m_Jumpgate; // +0x0c s0
    unsigned int m_GateID;    // +0x40 (ctor 0) pub::GetNicknameId(+0x10)
};

// Cnd_JumpInComplete: new(0x10), ctor inline (06ebc24b), vtable 06fb543c, event 0x26.
class CCndJumpInComplete : public CCnd
{
public:
    explicit CCndJumpInComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2d80
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec2dd0

private:
    unsigned int m_SystemID; // +0x0c (ctor 0; "ANY" leaves 0)
};

// Cnd_LaunchComplete: new(0x7c), ctor inline (06ebc2bc), vtable 06fb540c, event 0x28.
class CCndLaunchComplete : public CCnd
{
public:
    explicit CCndLaunchComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2e20
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec2f10
    void OnActivate() override;                                 // FUN_06ec2ef0

private:
    FixedString<0x30> m_BaseNickname; // +0x0c optional s1
    FixedString<0x30> m_ShipLabel;    // +0x40 s0
    unsigned int m_BaseID;        // +0x74 (ctor 0) pub::GetNicknameId(+0x10)
    unsigned int m_ShipID;        // +0x78 (ctor 0) FUN_06f15940(+0x40)
};

// Cnd_LocEnter: new(0x14), ctor inline (06ebc33a), vtable 06fb53e0, event 0x29.
// Cnd_LocExit: vtable 06fb53b8, event 0x2a. Parse FUN_06ec2f70 and Matches FUN_06ec2fc0 shared.
class CCndLocEnter : public CCnd
{
public:
    explicit CCndLocEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2f70
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec2fc0

private:
    unsigned int m_LocationID; // +0x0c (ctor 0) pub::GF::FindLocation(base, s0)
    unsigned int m_BaseID;     // +0x10 (ctor 0) pub::GetBaseID(s1)
};

class CCndLocExit : public CCnd
{
public:
    explicit CCndLocExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2f70
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec2fc0

private:
    unsigned int m_LocationID; // +0x0c
    unsigned int m_BaseID;     // +0x10
};

// Cnd_LootAcquired: new(0x4c), ctor inline (06ebc422), vtable 06fb5388, event 0x18 (inline
// push at 06ebc486).
class CCndLootAcquired : public CCnd
{
public:
    explicit CCndLootAcquired(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec3010
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec30c0
    void OnActivate() override;                                 // LAB_06ec30b0
    void Save(FILE* file) override;                             // LAB_06ec31e0
    void Load(INIReader* reader) override;                     // FUN_06ec3200

private:
    unsigned int m_LootLabel;    // +0x0c ID_String (ctor DAT_06fcefc8) CreateID(s0)
    FixedString<0x30> m_ShipLabel;   // +0x10 s1
    int m_Count;                 // +0x44 (OnActivate 0; not set by the ctor)
    int m_Needed;                // +0x48 (ctor -1) optional i2
};

// CCndMsnResponse::Response, the "accept" / "reject" of the script line.
enum CndMsnResponse
{
    CND_MSN_RESPONSE_ACCEPT = 0,
    CND_MSN_RESPONSE_REJECT = 1
};

// Cnd_MsnResponse: new(0x10), ctor inline (06ebc4df), vtable 06fb535c, event 0x2c.
class CCndMsnResponse : public CCnd
{
public:
    explicit CCndMsnResponse(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec3250
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec32b0

private:
    int m_Response; // +0x0c "accept" 0, "reject" 1 (not set by the ctor)
};

// One entry of the Cnd_NPCSystemEnter / Cnd_NPCSystemExit lists (list node 0x40, value
// 0x38): +0x00 ship label, +0x34 system id the ship was last seen entering / leaving
// (Matches 06ec36a1 / 06ec3f0d, saved as "%s,%u").
struct NpcSystemEntry
{
    FixedString<0x30> label;
    unsigned int systemID;
};

// Cnd_NPCSystemEnter: new(0x48), ctor FUN_06ec32e0, vtable 06fb59e4, events 0x100f, 0x20,
// 0x1010 (06ebc56c-06ebc5b5).
class CCndNpcSystemEnter : public CCnd
{
public:
    explicit CCndNpcSystemEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // LAB_06ec33b0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec3640
    void OnActivate() override;                                 // LAB_06ec3530
    void Save(FILE* file) override;                             // FUN_06ec3920
    void Load(INIReader* reader) override;                     // LAB_06ec3970

private:
    std::list<NpcSystemEntry> m_Ships;       // +0x0c parsed labels ("Player" appended)
    // +0x18: copy of +0x24 made by Load; while non-empty, labels without a ship are kept
    // waiting, and message 0x1010 (NPC created) strikes them off by nickname.
    std::list<NpcSystemEntry> m_Awaited;
    std::list<NpcSystemEntry> m_Pending;     // +0x24 working copy (OnActivate = +0x0c)
    unsigned int m_SystemID;                  // +0x30 (ctor 0) pub::GetSystemID(s0)
    unsigned char m_AnySystem;               // +0x34 (ctor 0) s0 == "ANY"
    unsigned char m_DelayRunning;            // +0x35 (ctor 0) set by Matches 0x100f / 0x1010
    float m_DelayStart;                       // +0x38 (ctor 0) mission time (+0x30c) at start
    float m_DelayElapsed;                     // +0x3c (ctor 0) mission time - start (msg 0x20)
    float m_Delay;                            // +0x40 (ctor 0) 10.0 (0x100f) or 2.0 (0x1010)
    unsigned char m_LoadedSameSystem;        // +0x44 (ctor 0) Load: every saved system id equal
};

// Cnd_NPCSystemExit: new(0x38), ctor inline (06ebc5ee, list ctors FUN_06ecffc0), vtable
// 06fb5318, event 0x100a. Dtor FUN_06ec3bc0 and OnActivate LAB_06ec3530 are the same
// bodies as Cnd_NPCSystemEnter's (the first 0x38 bytes have the same layout).
class CCndNpcSystemExit : public CCnd
{
public:
    explicit CCndNpcSystemExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec3cf0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec3e20
    void OnActivate() override;                                 // LAB_06ec3530
    void Save(FILE* file) override;                             // FUN_06ec3f80
    void Load(INIReader* reader) override;                     // LAB_06ec3fd0

private:
    std::list<NpcSystemEntry> m_Ships;       // +0x0c
    std::list<NpcSystemEntry> m_Awaited;     // +0x18 copy of +0x24 made by Load
    std::list<NpcSystemEntry> m_Pending;     // +0x24
    unsigned int m_SystemID;                  // +0x30 (ctor 0)
    unsigned char m_AnySystem;               // +0x34 (ctor 0)
};

// Cnd_PlayerLaunch: new(0xc), ctor inline (06ebc6a9), vtable 06fb52e8, event 6.
// Parse is the base no-op FUN_06ebf6f0.
class CCndPlayerLaunch : public CCnd
{
public:
    explicit CCndPlayerLaunch(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebf6f0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec1f30
};

// Cnd_PlayerManeuver: new(0x4c), ctor inline (06ebc717), vtable 06fb52b8, event 0x2f.
class CCndPlayerManeuver : public CCnd
{
public:
    explicit CCndPlayerManeuver(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1f50
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec2010
    void OnActivate() override;                                 // FUN_06ec1ff0

private:
    int m_BehaviorID;            // +0x0c BehaviorTypes::get_behavior_id(s0) (not set by the ctor)
    FixedString<0x30> m_TargetLabel; // +0x10 optional s1
    unsigned char m_Inverse;    // +0x44 (ctor 0) s1 contains "inverse"
    unsigned int m_TargetID;     // +0x48 (ctor 0) FUN_06f15940(+0x10)
};

// Cnd_PopUpDialog: new(0x10), ctor inline (06ebc7ab), vtable 06fb528c, event 0x30.
class CCndPopUpDialog : public CCnd
{
public:
    explicit CCndPopUpDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec20d0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec21d0

private:
    unsigned int m_ButtonMask; // +0x0c (ctor 0) YES 1, NO 2, LATER 4, CLOSE 8
};

// Cnd_ProjHit: new(0x84), ctor inline (06ebc827), vtable 06fb5264, event 0xd.
class CCndProjHit : public CCnd
{
public:
    explicit CCndProjHit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec21f0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec22c0
    void OnActivate() override;                                 // FUN_06ec2350
    void Save(FILE* file) override;                             // LAB_06ec2390
    void Load(INIReader* reader) override;                     // FUN_06ec23b0

private:
    FixedString<0x30> m_TargetLabel;   // +0x0c s0
    FixedString<0x30> m_ShooterLabel;  // +0x40 optional s2
    int m_Needed;                  // +0x74 (ctor 1) i1
    unsigned int m_TargetID;       // +0x78 (ctor 0) FUN_06f15b90(+0x0c)
    unsigned int m_ShooterID;      // +0x7c (ctor 0) FUN_06f15b90(+0x40)
    int m_Count;                   // +0x80 (ctor 0, OnActivate 0)
};

// Cnd_ProjHitShipToLbl: new(0x50), ctor inline (06ebc8c6), vtable 06fb5230, event 0xd.
class CCndProjHitShipToLbl : public CCnd
{
public:
    explicit CCndProjHitShipToLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec2400
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec24a0
    void OnActivate() override;                                 // FUN_06ec2530
    void Save(FILE* file) override;                             // LAB_06ec2560
    void Load(INIReader* reader) override;                     // FUN_06ec2580

private:
    unsigned int m_TargetLabel;   // +0x0c ID_String CreateID(s0)
    FixedString<0x30> m_ShooterLabel; // +0x10 optional s2
    int m_Needed;                 // +0x44 (ctor 1) i1
    unsigned int m_ShooterID;     // +0x48 (ctor 0) FUN_06f15b90(+0x10)
    int m_Count;                  // +0x4c (ctor 0, OnActivate 0)
};

// Cnd_RTCDone: new(0x90), ctor inline (06ebc941), vtable 06fb5208, event 0x22.
class CCndRTCDone : public CCnd
{
public:
    explicit CCndRTCDone(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1be0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec1c50

private:
    FixedString<0x80> m_RTCFile; // +0x0c s0 (clamped to 0x7f)
};

// Cnd_RumorHeard: new(0x38), ctor inline (06ebc9b6), vtable 06fb51dc, event 0x100d.
class CCndRumorHeard : public CCnd
{
public:
    explicit CCndRumorHeard(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ebfa20
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec1cc0

private:
    unsigned int m_LocationID; // +0x0c (ctor 0)
    FixedString<0x20> m_Rumor;     // +0x10
    unsigned int m_BaseID;     // +0x34 (ctor 0)
};

// Cnd_SpaceEnter: new(0x10), ctor inline (06ebca2e), vtable 06fb51b0, event 0x36.
// Cnd_SpaceExit: vtable 06fb5184, event 0x37. Parse FUN_06ec1d00, Matches LAB_06ebf750.
class CCndSpaceEnter : public CCnd
{
public:
    explicit CCndSpaceEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1d00
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ebf750

private:
    unsigned int m_SystemID; // +0x0c (ctor 0)
};

class CCndSpaceExit : public CCnd
{
public:
    explicit CCndSpaceExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1d00
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ebf750

private:
    unsigned int m_SystemID; // +0x0c
};

// Cnd_SystemEnter: new(0x14), ctor inline (06ebcb10), vtable 06fb5158, event 0x3b.
class CCndSystemEnter : public CCnd
{
public:
    explicit CCndSystemEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1db0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec1e30

private:
    unsigned int m_FromSystemID; // +0x0c (ctor 0) optional s1
    unsigned int m_SystemID;     // +0x10 (ctor 0) s0
};

// Cnd_SystemExit: new(0x14), ctor inline (06ebcb7f), vtable 06fb512c, event 0x3a.
class CCndSystemExit : public CCnd
{
public:
    explicit CCndSystemExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1e80
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec1f00

private:
    unsigned int m_SystemID;   // +0x0c (ctor 0) s0
    unsigned int m_ToSystemID; // +0x10 (ctor 0) optional s1
};

// Cnd_TetherBroke: new(0x98), ctor inline (06ebcc14), vtable 06fb5100, event 0x1011.
class CCndTetherBroke : public CCnd
{
public:
    explicit CCndTetherBroke(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec11c0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec1330
    void OnActivate() override;                                 // LAB_06ec12f0
    void Save(FILE* file) override;                             // LAB_06ec14d0
    void Load(INIReader* reader) override;                     // FUN_06ec1500

private:
    FixedString<0x30> m_ShipA;      // +0x0c s0
    FixedString<0x30> m_ShipB;      // +0x40 s1
    unsigned int m_ShipAID;     // +0x74 (ctor 0) FUN_06f15940(+0x0c)
    unsigned int m_ShipBID;     // +0x78 (ctor 0) FUN_06f15940(+0x40)
    unsigned char m_Tethered; // +0x7c (ctor 0) tethered: event parms (A, B, .., +0xc byte 0)
    float m_DistanceSq;         // +0x80 (ctor 0) f2, squared when > 0: broken beyond this
    float m_InnerDistanceSq;         // +0x84 (ctor 0) optional f4, squared when not < 0: inside it
                              //       only a growing distance counts
    float m_LastDistanceSq;         // +0x88 (OnActivate 0) squared distance of the last check
    float m_BreakDuration;         // +0x8c (ctor 0) f3: seconds beyond the tether that break it
    float m_ElapsedBeyond;         // +0x90 (ctor 0, OnActivate 0) seconds beyond so far
    float m_LastCheckTime;         // +0x94 (OnActivate 0) mission time (+0x30c) of the last check
};

// FUN_06f242e0 (TU39; callers Cnd_TetherBroke 06ec13aa and TU60 06f82ae0): squared distance
// of the two objects' locations, -1.0 when either GetLocation fails. The sum stays on the
// x87 stack (returned as double).
double __cdecl GetObjectDistanceSq(unsigned int const* idA, unsigned int const* idB);

// Cnd_Timer: new(0x18), ctor FUN_06ec1560, vtable 06fb5884, event 0x20.
// +0x0c elapsed seconds, +0x10 duration, +0x14 byte "count while docked" (ctor 1).
class CCndTimer : public CCnd
{
public:
    explicit CCndTimer(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                           // LAB_06ec1590
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;        // FUN_06ec1660
    void OnActivate() override;                                        // LAB_06ec1650
    void Save(FILE* file) override;                                    // LAB_06ec16c0
    void Load(INIReader* reader) override;                            // FUN_06ec16e0

private:
    float m_Elapsed;           // +0x0c
    float m_Duration;          // +0x10
    unsigned char m_RunOnBase; // +0x14
};

// Cnd_TLEntered: new(0xb4), ctor FUN_06ec1730, vtable 06fb58d0, event 0x16.
class CCndTlEntered : public CCnd
{
public:
    explicit CCndTlEntered(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // FUN_06ec1830
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec1900
    void OnActivate() override;                                 // FUN_06ec1b20

private:
    FixedString<0x30> m_ShipLabel; // +0x0c s0
    FixedString<0x30> m_RingA;     // +0x40 s1
    FixedString<0x30> m_RingB;     // +0x74 s2
    unsigned int m_ShipID;     // +0xa8 (ctor 0) FUN_06f15940(+0x0c)
    unsigned int m_RingAID;    // +0xac (ctor 0) pub::GetNicknameId(+0x44)
    unsigned int m_RingBID;    // +0xb0 (ctor 0) pub::GetNicknameId(+0x78)
};

// Cnd_TLExited: new(0xb4), ctor FUN_06ec1950, vtable 06fb58ec, event 0x17.
// OnActivate FUN_06ec1b20 is Cnd_TLEntered's.
class CCndTlExited : public CCnd
{
public:
    explicit CCndTlExited(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // LAB_06ec1a20
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // FUN_06ec1b40
    void OnActivate() override;                                 // FUN_06ec1b20

private:
    FixedString<0x30> m_ShipLabel; // +0x0c s0
    FixedString<0x30> m_RingA;     // +0x40 s1
    FixedString<0x30> m_RingB;     // +0x74 optional s2 (the ctor only zeroes it)
    unsigned int m_ShipID;     // +0xa8 (ctor 0)
    unsigned int m_RingBID;    // +0xac (ctor 0) pub::GetNicknameId(+0x78)
    unsigned int m_RingAID;    // +0xb0 (ctor 0) pub::GetNicknameId(+0x44) unless "ANY"
};

// Cnd_True: new(0xc), ctor FUN_06ec1bb0, vtable 06fb5908, event 0x20.
// Parse FUN_06ebf6f0, Matches LAB_06ec1bd0 (always true), other slots base.
class CCndTrue : public CCnd
{
public:
    explicit CCndTrue(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
};

// Cnd_WatchTrigger: new(0x14), ctor FUN_06ec42a0, vtable 06fb5a40, event 0x20.
class CCndWatchTrigger : public CCnd
{
public:
    explicit CCndWatchTrigger(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // LAB_06ec4310
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec4350

private:
    unsigned int m_WatchedTriggerID; // +0x0c ID_String CreateID(s0)
    unsigned int m_WantedState;      // +0x10 ID_String CreateID(s1): ACTIVE/INACTIVE/COMPLETE/ON/OFF
};

// CCndWatchVibe::Compare, the fourth value of the script line.
enum CndVibeCompare
{
    CND_VIBE_LESS = 0,      // "lt"
    CND_VIBE_GREATER = 1,   // "gt"
    CND_VIBE_EQUAL = 2      // "eq"
};

// Cnd_WatchVibe: new(0x84), ctor FUN_06ec43e0, vtable 06fb5a5c, event 0x20.
class CCndWatchVibe : public CCnd
{
public:
    explicit CCndWatchVibe(CMissionScript* inMission);
    void Parse(INIReader& reader) override;                    // LAB_06ec44d0
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override; // LAB_06ec4670
    void OnActivate() override;                                 // FUN_06ec4640

private:
    int m_Compare;               // +0x0c (ctor 0) "lt" 0, "gt" 1, "eq" 2
    FixedString<0x30> m_ObjectA;     // +0x10 s0
    FixedString<0x30> m_ObjectB;     // +0x44 s1
    unsigned int m_ObjectAID;    // +0x78 (ctor 0) FUN_06f15b90(+0x10)
    unsigned int m_ObjectBID;    // +0x7c (ctor 0) FUN_06f15b90(+0x44)
    float m_Value;               // +0x80 (ctor 0) f2 or FUN_06ec9530(REP_* name)
};
