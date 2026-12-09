// The mission trigger conditions: one class per Cnd_* key of a mission ini [Trigger] section.
//
// Trigger::Load creates the condition of a [Trigger] section (one per trigger) and pushes the
// message ids it listens to into the trigger's EventIDs; each class below names its messages.
// The bodies are in MissionCnd.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

// Recurring forms:
// - IDString fields (label ids from CreateID) are held as unsigned int.
// - Text fields are FixedString<N>; every Parse copy clamps to N-1 characters, a null source
//   giving the empty string.
// - The mission's cached player state is read only after FindContentPlayerState(PlayerID)
//   finds the player (see GetMissionPlayerState in MissionCnd.cpp).

class INIReader;
struct CMissionScript;

// Base condition: the condition of one trigger. m_Mission is the owning mission, m_TriggerID
// the owning trigger's id (set by Trigger::Load).
class CCnd
{
public:
    explicit CCnd(CMissionScript* inMission);
    virtual ~CCnd();

    // Reads the rest of the Cnd_* line.
    virtual void Parse(INIReader& reader) = 0;
    // CMissionScript::DispatchTriggerEvent passes (message id, message parms);
    // CMissionScript::ActivateTrigger passes (-1, null) when the trigger is activated.
    virtual bool Matches(pub::Controller::Message eventID, void const* eventParms) = 0;
    // Called by CMissionScript::ActivateTrigger on activation and by Trigger::Rearm on re-arm.
    virtual void OnActivate();
    // Called by CMissionScript::EndMission for every active trigger; no condition overrides it.
    virtual void OnMissionEnd();
    // Writes the condition state into the save file.
    virtual void Save(FILE* file);
    // Reads it back from the current section.
    virtual void Load(INIReader* reader);

    void SetTriggerID(unsigned int id);

protected:
    CMissionScript* m_Mission;

private:
    unsigned int m_TriggerID;
};

// Cnd_BaseEnter (message BASE_ENTER) and Cnd_BaseExit (BASE_EXIT) share Parse and Matches.
class CCndBaseEnter : public CCnd
{
public:
    explicit CCndBaseEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_BaseID; // "ANY" leaves 0: any base
};

class CCndBaseExit : public CCnd
{
public:
    explicit CCndBaseExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_BaseID;
};

// Cnd_CargoScanned: message CARGO_SCANNED.
class CCndCargoScanned : public CCnd
{
public:
    explicit CCndCargoScanned(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ScannerLabel;
    FixedString<0x30> m_ScannedLabel;
    unsigned int m_ScannerID;    // resolved id, written by OnActivate
    unsigned int m_ScannedID;    // resolved id, written by OnActivate
};

// Cnd_CharSelect: message GF_OBJ_SELECT. Cnd_RumorHeard shares its Parse and its fields.
class CCndCharSelect : public CCnd
{
public:
    explicit CCndCharSelect(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_LocationID;  // pub::GF::FindLocation(base, s1)
    FixedString<0x20> m_Character;
    unsigned int m_BaseID;      // pub::GetBaseID(s2)
};

// Cnd_CommComplete: message COMM_COMPLETE.
class CCndCommComplete : public CCnd
{
public:
    explicit CCndCommComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_SourceLabel;  // optional s1
    unsigned int m_CommID;        // pub::GetNicknameID(s0)
    unsigned int m_SourceObjID;
};

// CCndCmpToPlane::m_Side, the "inside" / "outside" of the script line.
enum CndPlaneSide
{
    CND_PLANE_INSIDE = 0,
    CND_PLANE_OUTSIDE = 1
};

// Cnd_CmpToPlane: message HEARTBEAT.
class CCndCmpToPlane : public CCnd
{
public:
    explicit CCndCmpToPlane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    float m_PlaneA;              // f2
    float m_PlaneB;
    float m_PlaneC;
    float m_PlaneD;
    int m_Side;                  // CndPlaneSide
    unsigned int m_ObjectID;     // GetLabelShipID(m_ObjectLabel)
};

// CCndDestroyed::m_Mode: the s2 keywords; SILENT / EXPLODE are compared with the
// ObjectDestroyedMessage's Kind.
enum CndDestroyedMode
{
    CND_DESTROYED_SILENT = 0x0,                 // "SILENT"
    CND_DESTROYED_EXPLODE = 0x1,                // "EXPLODE"
    CND_DESTROYED_ALL_IGNORE_LANDING = 0x3e6,   // "ALL_IGNORE_LANDING" (the default)
    CND_DESTROYED_ALL = 0x3e7,                  // "ALL"
};

// Cnd_Destroyed: message OBJECT_DESTROYED.
class CCndDestroyed : public CCnd
{
public:
    explicit CCndDestroyed(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    int m_Count;                 // destroyed so far (OnActivate 0)
    int m_Needed;                // i1 when >= -1
    unsigned int m_Label;        // CreateID(s0)
    FixedString<0x30> m_KillerLabel; // optional s3
    unsigned int m_KillerObjID;  // GetLabelShipID(m_KillerLabel)
    int m_Mode;                  // CndDestroyedMode (default CND_DESTROYED_ALL_IGNORE_LANDING)
};

// Cnd_DistCircle: message HEARTBEAT.
class CCndDistCircle : public CCnd
{
public:
    explicit CCndDistCircle(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    FixedString<0x30> m_CircleObj;
    unsigned int m_CircleObjID;  // pub::GetNicknameID(m_CircleObj)
    // OnActivate fills the fields below.
    Vector m_LastPosition;       // object position of the previous tick
    Vector m_CircleCenter;       // circle object location, then GetRadius's centre
    Vector m_Normal;             // circle axis: orientation * (0,0,-1), normalised
    float m_Radius;              // pub::SpaceObj::GetRadius
    float m_PlaneOffset;         // -dot(m_Normal, location)
};

// Cnd_DistShip: message HEARTBEAT.
class CCndDistShip : public CCnd
{
public:
    explicit CCndDistShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_ObjectA;
    FixedString<0x30> m_ObjectB;
    float m_DistanceSq;           // f3, squared when > 0
    unsigned char m_Inside;      // "inside" 1 / "outside" 0
    float m_TickTimer;            // OnActivate sets it to m_TickInterval
    float m_TickInterval;         // f4 when > 0
    int m_TickMode;               // CndTickMode (MissionCnd.cpp)
    float m_LastDistanceSq;       // squared distance of the last tick (OnActivate 0)
    unsigned int m_ObjectAID;     // GetLabelObjectID(m_ObjectA)
    unsigned int m_ObjectBID;     // GetLabelObjectID(m_ObjectB)
};

// Cnd_DistVec: message HEARTBEAT.
class CCndDistVec : public CCnd
{
public:
    explicit CCndDistVec(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    float m_PositionX;
    float m_PositionY;
    float m_PositionZ;
    FixedString<0x30> m_ObjectLabel;
    float m_DistanceSq;          // f5, squared when not <= 0
    unsigned char m_Inside;
    float m_TickTimer;           // OnActivate sets it to m_TickInterval
    float m_TickInterval;        // f6 when >= 0
    int m_TickMode;              // CndTickMode (MissionCnd.cpp)
    float m_LastDistanceSq;      // squared distance of the last tick (OnActivate 0)
    unsigned int m_ObjectID;     // GetLabelShipID in OnActivate, GetLabelObjectID in Matches
};

// Cnd_DistVecLbl: message HEARTBEAT.
class CCndDistVecLbl : public CCnd
{
public:
    explicit CCndDistVecLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

    // With "any": ticks while any labelled object is in range.
    bool MatchesAny(float deltaSeconds);
    // Ticks only while every labelled object is in range.
    bool MatchesAll(float deltaSeconds);

private:
    float m_PositionX;
    float m_PositionY;
    float m_PositionZ;
    unsigned int m_Label;    // CreateID(s2); CreateID(null) until parsed
    float m_DistanceSq;      // f6, squared when not <= 0
    unsigned char m_Inside;
    unsigned char m_Any;    // s1 == "any"
    float m_TickTimer;       // OnActivate sets it to m_TickInterval
    float m_TickInterval;    // f7 when >= 0
};

// Cnd_EncLaunched: message ENCOUNTER_LAUNCHED. The message parms are a std::list of launched
// encounter ids.
class CCndEncLaunched : public CCnd
{
public:
    explicit CCndEncLaunched(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_EncounterID; // CreateID(s0)
};

// Cnd_HasMsn: message HEARTBEAT.
class CCndHasMsn : public CCnd
{
public:
    explicit CCndHasMsn(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    int m_Wanted; // "yes" 0, "no" 1
};

// Cnd_HealthDec: message OBJECT_DAMAGED.
class CCndHealthDec : public CCnd
{
public:
    explicit CCndHealthDec(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    FixedString<0x30> m_AttackerLabel; // optional s2
    float m_Health;                // f1
    unsigned int m_ObjectID;       // GetLabelObjectID(m_ObjectLabel)
    unsigned int m_AttackerID;     // GetLabelObjectID(m_AttackerLabel)
};

// Cnd_InSpace: message HEARTBEAT.
class CCndInSpace : public CCnd
{
public:
    explicit CCndInSpace(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned char m_InSpace; // b0
};

// Cnd_InTradelane: message HEARTBEAT.
class CCndInTradelane : public CCnd
{
public:
    explicit CCndInTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_ObjectLabel;
    unsigned char m_InLane;     // b0
};

// Cnd_InZone: message HEARTBEAT.
class CCndInZone : public CCnd
{
public:
    explicit CCndInZone(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    unsigned char m_InZone;     // b0
    unsigned int m_ZoneFlags;    // Universe::ZONE_PROP_* mask named by s2 (0 without one)
    FixedString<0x30> m_ObjectLabel;
    unsigned int m_ObjectID;     // GetLabelObjectID in OnActivate, GetLabelShipID in Matches
};

// Cnd_JumpgateAct: message JUMPGATE_ACT.
class CCndJumpgateAct : public CCnd
{
public:
    explicit CCndJumpgateAct(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_Jumpgate;
    unsigned int m_GateID;    // pub::GetNicknameID(m_Jumpgate)
};

// Cnd_JumpInComplete: message JUMP_IN_COMPLETE.
class CCndJumpInComplete : public CCnd
{
public:
    explicit CCndJumpInComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_SystemID; // "ANY" leaves 0
};

// Cnd_LaunchComplete: message LAUNCH_COMPLETE.
class CCndLaunchComplete : public CCnd
{
public:
    explicit CCndLaunchComplete(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_BaseNickname; // optional s1
    FixedString<0x30> m_ShipLabel;
    unsigned int m_BaseID;        // pub::GetNicknameID(m_BaseNickname)
    unsigned int m_ShipID;        // GetLabelShipID(m_ShipLabel)
};

// Cnd_LocEnter (message LOCATION_ENTER) and Cnd_LocExit (LOCATION_EXIT) share Parse and
// Matches.
class CCndLocEnter : public CCnd
{
public:
    explicit CCndLocEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_LocationID; // pub::GF::FindLocation(base, s0)
    unsigned int m_BaseID;     // pub::GetBaseID(s1)
};

class CCndLocExit : public CCnd
{
public:
    explicit CCndLocExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_LocationID;
    unsigned int m_BaseID;
};

// Cnd_LootAcquired: message LOOT_ACQUIRED.
class CCndLootAcquired : public CCnd
{
public:
    explicit CCndLootAcquired(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    unsigned int m_LootLabel;    // CreateID(s0); CreateID(null) until parsed
    FixedString<0x30> m_ShipLabel;
    int m_Count;                 // OnActivate 0
    int m_Needed;                // optional i2
};

// CCndMsnResponse::m_Response, the "accept" / "reject" of the script line.
enum CndMsnResponse
{
    CND_MSN_RESPONSE_ACCEPT = 0,
    CND_MSN_RESPONSE_REJECT = 1
};

// Cnd_MsnResponse: message MISSION_RESPONSE.
class CCndMsnResponse : public CCnd
{
public:
    explicit CCndMsnResponse(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    int m_Response; // CndMsnResponse
};

// One entry of the Cnd_NPCSystemEnter / Cnd_NPCSystemExit lists: a ship label and the system
// id the ship was last seen entering / leaving (saved as "%s,%u").
struct NpcSystemEntry
{
    FixedString<0x30> Label;
    unsigned int SystemID;
};

// Cnd_NPCSystemEnter: messages NPC_SYSTEM_ENTER, HEARTBEAT and NPC_SHIP_CREATED.
class CCndNpcSystemEnter : public CCnd
{
public:
    explicit CCndNpcSystemEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    std::list<NpcSystemEntry> m_Ships;       // parsed labels ("Player" appended)
    // Copy of m_Pending made by Load; while non-empty, labels without a ship are kept
    // waiting, and NPC_SHIP_CREATED strikes them off by nickname.
    std::list<NpcSystemEntry> m_Awaited;
    std::list<NpcSystemEntry> m_Pending;     // working copy (OnActivate copies m_Ships)
    unsigned int m_SystemID;                  // pub::GetSystemID(s0)
    unsigned char m_AnySystem;               // s0 == "ANY"
    unsigned char m_DelayRunning;            // set by Matches on NPC_SYSTEM_ENTER / NPC_SHIP_CREATED
    float m_DelayStart;                       // mission time at start
    float m_DelayElapsed;                     // mission time - start (HEARTBEAT)
    float m_Delay;                            // 10.0 (NPC_SYSTEM_ENTER) or 2.0 (NPC_SHIP_CREATED)
    unsigned char m_LoadedSameSystem;        // Load: every saved system id equal
};

// Cnd_NPCSystemExit: message NPC_SYSTEM_EXIT. Its OnActivate is Cnd_NPCSystemEnter's.
class CCndNpcSystemExit : public CCnd
{
public:
    explicit CCndNpcSystemExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    std::list<NpcSystemEntry> m_Ships;
    std::list<NpcSystemEntry> m_Awaited;     // copy of m_Pending made by Load
    std::list<NpcSystemEntry> m_Pending;
    unsigned int m_SystemID;
    unsigned char m_AnySystem;
};

// Cnd_PlayerLaunch: message PLAYER_LAUNCH. Parse does nothing.
class CCndPlayerLaunch : public CCnd
{
public:
    explicit CCndPlayerLaunch(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
};

// Cnd_PlayerManeuver: message PLAYER_MANEUVER.
class CCndPlayerManeuver : public CCnd
{
public:
    explicit CCndPlayerManeuver(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    int m_BehaviorID;            // BehaviorTypes::GetBehaviorID(s0)
    FixedString<0x30> m_TargetLabel; // optional s1
    unsigned char m_Inverse;    // s1 contains "inverse"
    unsigned int m_TargetID;     // GetLabelShipID(m_TargetLabel)
};

// Cnd_PopUpDialog: message POP_UP_DIALOG.
class CCndPopUpDialog : public CCnd
{
public:
    explicit CCndPopUpDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_ButtonMask; // the POP_UP_BUTTON_* bit named by s0
};

// Cnd_ProjHit: message OBJECT_DAMAGED.
class CCndProjHit : public CCnd
{
public:
    explicit CCndProjHit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_TargetLabel;
    FixedString<0x30> m_ShooterLabel;  // optional s2
    int m_Needed;                  // i1
    unsigned int m_TargetID;       // GetLabelObjectID(m_TargetLabel)
    unsigned int m_ShooterID;      // GetLabelObjectID(m_ShooterLabel)
    int m_Count;                   // OnActivate 0
};

// Cnd_ProjHitShipToLbl: message OBJECT_DAMAGED.
class CCndProjHitShipToLbl : public CCnd
{
public:
    explicit CCndProjHitShipToLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    unsigned int m_TargetLabel;   // CreateID(s0)
    FixedString<0x30> m_ShooterLabel; // optional s2
    int m_Needed;                 // i1
    unsigned int m_ShooterID;     // GetLabelObjectID(m_ShooterLabel)
    int m_Count;                  // OnActivate 0
};

// Cnd_RTCDone: message RTC_DONE.
class CCndRTCDone : public CCnd
{
public:
    explicit CCndRTCDone(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x80> m_RTCFile; // s0 (at most 0x7f characters)
};

// Cnd_RumorHeard: message RUMOR_HEARD.
class CCndRumorHeard : public CCnd
{
public:
    explicit CCndRumorHeard(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_LocationID;
    FixedString<0x20> m_Rumor;
    unsigned int m_BaseID;
};

// Cnd_SpaceEnter (message SPACE_ENTER) and Cnd_SpaceExit (SPACE_EXIT) share Parse and
// Matches; Matches is Cnd_BaseEnter's.
class CCndSpaceEnter : public CCnd
{
public:
    explicit CCndSpaceEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_SystemID;
};

class CCndSpaceExit : public CCnd
{
public:
    explicit CCndSpaceExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_SystemID;
};

// Cnd_SystemEnter: message SYSTEM_ENTER.
class CCndSystemEnter : public CCnd
{
public:
    explicit CCndSystemEnter(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_FromSystemID; // optional s1
    unsigned int m_SystemID;     // s0
};

// Cnd_SystemExit: message SYSTEM_EXIT.
class CCndSystemExit : public CCnd
{
public:
    explicit CCndSystemExit(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_SystemID;   // s0
    unsigned int m_ToSystemID; // optional s1
};

// Cnd_TetherBroke: message TETHER_OBJECT.
class CCndTetherBroke : public CCnd
{
public:
    explicit CCndTetherBroke(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_ShipA;
    FixedString<0x30> m_ShipB;
    unsigned int m_ShipAID;     // GetLabelShipID(m_ShipA)
    unsigned int m_ShipBID;     // GetLabelShipID(m_ShipB)
    unsigned char m_Tethered; // set by a TETHER_OBJECT message for A and B that does not release the tether
    float m_DistanceSq;         // f2, squared when > 0: broken beyond this
    // Optional f4, squared when not < 0: inside it only a growing distance counts.
    float m_InnerDistanceSq;
    float m_LastDistanceSq;         // squared distance of the last check (OnActivate 0)
    float m_BreakDuration;         // f3: seconds beyond the tether that break it
    float m_ElapsedBeyond;         // seconds beyond so far (OnActivate 0)
    float m_LastCheckTime;         // mission time of the last check (OnActivate 0)
};

// Squared distance of the two objects' locations, -1.0 when either GetLocation fails. The sum
// is returned unrounded, as double.
double __cdecl GetObjectDistanceSq(unsigned int const* idA, unsigned int const* idB);

// Cnd_Timer: message HEARTBEAT. m_Elapsed counts seconds up to m_Duration; m_RunOnBase lets
// docked time count.
class CCndTimer : public CCnd
{
public:
    explicit CCndTimer(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    float m_Elapsed;
    float m_Duration;
    unsigned char m_RunOnBase;
};

// Cnd_TLEntered: message TRADELANE_ENTER.
class CCndTlEntered : public CCnd
{
public:
    explicit CCndTlEntered(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ShipLabel;
    FixedString<0x30> m_RingA;
    FixedString<0x30> m_RingB;
    unsigned int m_ShipID;     // GetLabelShipID(m_ShipLabel)
    unsigned int m_RingAID;    // pub::GetNicknameID(m_RingA)
    unsigned int m_RingBID;    // pub::GetNicknameID(m_RingB)
};

// Cnd_TLExited: message TRADELANE_EXIT. Its OnActivate is Cnd_TLEntered's.
class CCndTlExited : public CCnd
{
public:
    explicit CCndTlExited(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ShipLabel;
    FixedString<0x30> m_RingA;
    FixedString<0x30> m_RingB;     // optional s2
    unsigned int m_ShipID;
    unsigned int m_RingBID;    // pub::GetNicknameID(m_RingB)
    unsigned int m_RingAID;    // pub::GetNicknameID(m_RingA) unless "ANY"
};

// Cnd_True: message HEARTBEAT; always matches.
class CCndTrue : public CCnd
{
public:
    explicit CCndTrue(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
};

// Cnd_WatchTrigger: message HEARTBEAT.
class CCndWatchTrigger : public CCnd
{
public:
    explicit CCndWatchTrigger(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_WatchedTriggerID; // CreateID(s0)
    unsigned int m_WantedState;      // CreateID(s1): ACTIVE/INACTIVE/COMPLETE/ON/OFF
};

// CCndWatchVibe::m_Compare, the fourth value of the script line.
enum CndVibeCompare
{
    CND_VIBE_LESS = 0,      // "lt"
    CND_VIBE_GREATER = 1,   // "gt"
    CND_VIBE_EQUAL = 2      // "eq"
};

// Cnd_WatchVibe: message HEARTBEAT.
class CCndWatchVibe : public CCnd
{
public:
    explicit CCndWatchVibe(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    int m_Compare;               // CndVibeCompare
    FixedString<0x30> m_ObjectA;
    FixedString<0x30> m_ObjectB;
    unsigned int m_ObjectAID;    // GetLabelObjectID(m_ObjectA)
    unsigned int m_ObjectBID;    // GetLabelObjectID(m_ObjectB)
    float m_Value;               // f2, or GetRepValueFromName of a REP_* name
};
