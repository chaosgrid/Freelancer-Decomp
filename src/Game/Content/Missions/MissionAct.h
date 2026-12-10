// The mission trigger actions: one class per Act_* key of a mission ini [Trigger] section.
//
// Every Act_* key becomes one object of its class, kept in the trigger's action list and
// executed in list order when the trigger's condition matches. The bodies are in MissionAct.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentPlayerState.h"
#include "Common/Costume.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"
#include "Common/EquipDesc.h"

#include <list>
#include <vector>

class INIReader;
struct Formation;
struct CMissionScript;

// REP_* name -> reputation value (-1, -0.6, -0.2, 0, 0.2, 0.6, 1); any other name gives -2.
// The script pointer is unused. The name is passed by value.
float GetRepValueFromName(CMissionScript* script, FixedString<0x40> name);

// Base of the trigger actions. m_Mission is the owning trigger's mission; m_TriggerID is the
// owning trigger's id, set by SetTriggerID right after Parse.
class CAct
{
public:
    explicit CAct(CMissionScript* inMission);
    virtual ~CAct();

    // Reads the rest of the Act_* line.
    virtual void Parse(INIReader& reader) = 0;
    // Runs the action. Called with no arguments by the trigger engine and by the mission
    // timer list. Most implementations return true.
    virtual bool Execute() = 0;

    // Shared with the Cnd_* conditions: stores the owning trigger's id.
    void SetTriggerID(unsigned int id);

protected:
    CMissionScript* m_Mission;
    unsigned int m_TriggerID;
};

// Act_ActTrig: activates another trigger of the mission.
class CActActTrig : public CAct
{
public:
    explicit CActActTrig(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_TargetTriggerID;
};

// Act_ChangeState: sets the mission's desired state.
class CActChangeState : public CAct
{
public:
    explicit CActChangeState(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_State;              // (ctor -1) MissionStateFromName(s0)
    unsigned int m_MadLibID;   // (ctor 1) optional i1; passed with the state to SetDesiredMissionState
};

// Act_GCSClamp: turns the GCS clamp of the space population on or off.
class CActGcsClamp : public CAct
{
public:
    explicit CActGcsClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Clamp; // (ctor 0) GetValueBool(0)
};

// Act_RandomPop: turns the random space population on or off.
class CActRandomPop : public CAct
{
public:
    explicit CActRandomPop(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Enabled; // GetValueBool(0)
};

// CActRandomPopSphere::m_Mode, the "on" / "off" of the script line.
enum RandomPopSphereMode
{
    RANDOM_POP_SPHERE_ON = 0,    // remove the exclusion sphere
    RANDOM_POP_SPHERE_OFF = 1    // add it
};

// Act_RandomPopSphere: adds or removes a sphere that keeps the random population out.
class CActRandomPopSphere : public CAct
{
public:
    explicit CActRandomPopSphere(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    float m_CenterX;
    float m_CenterY;
    float m_CenterZ;
    float m_Radius;
    int m_Mode;      // s4: "on" removes the exclusion sphere, "off" adds it
};

// Act_RpopAttClamp: clamps the attacks of the random population.
class CActRpopAttClamp : public CAct
{
public:
    explicit CActRpopAttClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Clamp; // GetValueBool(0)
};

// Act_RpopTLAttacksEnabled: turns trade lane attacks by the random population on or off.
class CActRpopTlAttacksEnabled : public CAct
{
public:
    explicit CActRpopTlAttacksEnabled(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Enabled; // GetValueBool(0)
};

// Act_Save: saves the player's game at a mission save point.
class CActSave : public CAct
{
public:
    explicit CActSave(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_SaveTriggerID; // CreateID(s0)
    unsigned int m_SaveType;      // (ctor 1) optional i1
};

// Act_SetVibeOfferBaseHack: sets a base's attitude towards the player to 1.0.
class CActSetVibeOfferBaseHack : public CAct
{
public:
    explicit CActSetVibeOfferBaseHack(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_BaseID; // (ctor 0) pub::GetNicknameID(s0)
};

// Act_AdjAcct: adds an amount (negative to take) to the player's cash.
class CActAdjAcct : public CAct
{
public:
    explicit CActAdjAcct(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_Amount; // (ctor 0) GetValueInt(0)
};

// Act_ForceLand: lands the player on a base.
class CActForceLand : public CAct
{
public:
    explicit CActForceLand(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_BaseID; // (ctor 0) pub::GetBaseID(s0)
};

// Act_GiveNNObjs: renumbers the mission objectives; Parse reads nothing.
class CActGiveNNObjs : public CAct
{
public:
    explicit CActGiveNNObjs(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;
};

// Act_PlayNN: sends the player a neural net message.
class CActPlayNN : public CAct
{
public:
    explicit CActPlayNN(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_MessageID; // (ctor 0) pub::GetNicknameID(s0)
};

// Act_PlaySoundEffect: plays a sound effect for the player.
class CActPlaySoundEffect : public CAct
{
public:
    explicit CActPlaySoundEffect(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_SoundID; // (ctor 0) pub::GetNicknameID(s0)
};

// Act_PobjIdle: gives the player's ship an idle directive; Parse reads nothing.
class CActPobjIdle : public CAct
{
public:
    explicit CActPobjIdle(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;
};

// Act_SetOffer: sets the mission offer text.
class CActSetOffer : public CAct
{
public:
    explicit CActSetOffer(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_OfferID; // (ctor 0) GetValueInt(0): mad-lib id of MissionOffer
};

// Act_SetTitle: sets the mission title text.
class CActSetTitle : public CAct
{
public:
    explicit CActSetTitle(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_TitleID; // (ctor 0) GetValueInt(0): mad-lib id of MissionTitle
};

// Act_RevertCam: returns the player's camera from a static camera; Parse reads nothing.
class CActRevertCam : public CAct
{
public:
    explicit CActRevertCam(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;
};

// Act_DebugMsg: holds a debug text (s0) that is never shown.
class CActDebugMsg : public CAct
{
public:
    explicit CActDebugMsg(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x80> m_Text;
};

// Act_DisableEnc / Act_EnableEnc: turn a [MsnRandEnc] encounter of the mission off / on.
class CActDisableEnc : public CAct
{
public:
    explicit CActDisableEnc(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x20> m_Encounter; // s0: [MsnRandEnc] nickname
};

class CActEnableEnc : public CAct
{
public:
    explicit CActEnableEnc(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x20> m_Encounter;
};

// Act_DisableTradelane: shuts down a trade lane ring by draining its shields.
class CActDisableTradelane : public CAct
{
public:
    explicit CActDisableTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_RingID; // (ctor 0) pub::GetNicknameID(s0)
};

// Act_DockRequest: makes the first player's ship request docking at an object.
class CActDockRequest : public CAct
{
public:
    explicit CActDockRequest(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_TargetID;   // (ctor 0) pub::GetNicknameID(s0)
    // The original has an id here that the constructor clears; nothing reads it.
};

// Act_EnableManeuver: allows or forbids one maneuver for the player's ship.
class CActEnableManeuver : public CAct
{
public:
    explicit CActEnableManeuver(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_ManeuverID;         // (ctor -1) BehaviorTypes::GetBehaviorID(s0)
    unsigned char m_Enable;  // (ctor 1) GetValueBool(1)
};

// Act_LockManeuvers: locks or unlocks the maneuvers of the player's ship.
class CActLockManeuvers : public CAct
{
public:
    explicit CActLockManeuvers(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Lock; // (ctor 0) GetValueBool(0)
};

// Act_HostileClamp: sets the hostile clamp of the space population.
class CActHostileClamp : public CAct
{
public:
    explicit CActHostileClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Clamp; // (ctor 1) !GetValueBool(0)
};

// Act_NagClamp: mutes or unmutes the comms of the mission NPCs and sets the mission's nag
// clamp.
class CActNagClamp : public CAct
{
public:
    explicit CActNagClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Clamp;     // (ctor 0) GetValueBool(0)
    // The original has two bytes here that the constructor sets to 1; nothing reads them.
};

// Act_PlayerEnemyClamp: sets the enemy clamp range of the player's ship.
class CActPlayerEnemyClamp : public CAct
{
public:
    explicit CActPlayerEnemyClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_MinClamp; // (ctor 2) GetValueInt(0)
    int m_MaxClamp; // (ctor 2) GetValueInt(1)
};

// Act_MovePlayer: moves the player to a position within a radius.
class CActMovePlayer : public CAct
{
public:
    explicit CActMovePlayer(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    Vector m_Position;
    float m_RadiusSq;
};

// Act_RemoveRTC: removes a real-time cutscene from the mission.
class CActRemoveRTC : public CAct
{
public:
    explicit CActRemoveRTC(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x80> m_RTCFile;
};

// Act_SetNNHidden: hides or shows a neural net objective; "all" hides every objective.
class CActSetNNHidden : public CAct
{
public:
    explicit CActSetNNHidden(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Visible;  // (ctor 0) !GetValueBool(1)
    unsigned int m_ObjectiveID; // (ctor CreateID("")) CreateID(s0)
};

// CActSetNNObj::m_State of the script keywords (the objective's Type, a MissionObjectiveState).
// The meaning of 0x100 is not known; MissionPlayer's resend clears it first.
enum NNObjKeywordState
{
    // HISTORY
    NN_OBJ_STATE_HISTORY = 0x100 | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_STATE_NUMBERED,
    // OBJECTIVE
    NN_OBJ_STATE_OBJECTIVE = 0x100 | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED,
    // OBJECTIVE_HISTORY
    NN_OBJ_STATE_OBJECTIVE_HISTORY =
        0x100 | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED
};

// Act_SetNNObj: makes one objective the only visible one and sets its state.
class CActSetNNObj : public CAct
{
public:
    explicit CActSetNNObj(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_ObjectiveID; // (ctor CreateID("")) CreateID(s0)
    // The objective state (ctor OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING |
    // OBJECTIVE_STATE_NUMBERED); s1 picks an NNObjKeywordState.
    int m_State;
};

// Act_SetNNState: sets the state of a neural net objective.
class CActSetNNState : public CAct
{
public:
    explicit CActSetNNState(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_ObjectiveID; // (ctor CreateID("")) CreateID(s0)
    // s1 "ACTIVE", "INACTIVE", "COMPLETE" or "FAILED" (ctor NN_OBJECTIVE_INACTIVE).
    int m_State;
};

// Act_NNIds: shows the player a mad-lib text as an objective or history message.
class CActNNIDs : public CAct
{
public:
    explicit CActNNIDs(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_TextID;      // (ctor 1) GetValueInt(0)
    // s1 "OBJECTIVE", "HISTORY" or "OBJECTIVE_HISTORY" (ctor MISSION_MSG_OBJECTIVE_HISTORY).
    int m_MessageType;
};

// Act_PlayMusic: sets the player's music tracks; no values or "no_params" cancel the music.
class CActPlayMusic : public CAct
{
public:
    explicit CActPlayMusic(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    // Track ids s0..s3 (ctor 0), PlayOnce b5 (ctor 0), fade f4 kept as float bits (ctor -1.0f).
    pub::Audio::Tryptich m_Music;
    unsigned char m_Cancel;      // (ctor 0) no values / "no_params"
};

// Act_PlayerCanDock: allows or forbids the player to dock, with a list of exceptions.
class CActPlayerCanDock : public CAct
{
public:
    explicit CActPlayerCanDock(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_CanDock;                   // GetValueBool(0)
    std::vector<unsigned int> m_Exceptions;     // GetNicknameID(s1..)
};

// Act_PlayerCanTradelane: allows or forbids the player to use trade lanes, with a list of
// exceptions.
class CActPlayerCanTradelane : public CAct
{
public:
    explicit CActPlayerCanTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_CanTradelane;              // (ctor 1) GetValueBool(0)
    std::vector<TlrException> m_Exceptions;    // ring nickname pairs from s1 on
};

// Act_DisableFriendlyFire: adds labels to the mission's list of labels without friendly fire.
class CActDisableFriendlyFire : public CAct
{
public:
    explicit CActDisableFriendlyFire(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    std::list<FixedString<0x30>> m_Labels;          // s0..
};

// Act_SetInitialPlayerPos: sets the player's start position and orientation.
class CActSetInitialPlayerPos : public CAct
{
public:
    explicit CActSetInitialPlayerPos(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    Matrix m_Orientation; // (ctor identity) quaternion (W=f3, X=f4, Y=f5, Z=f6) through the math engine
    Vector m_Position;
};

// Act_DeactTrig: deactivates another trigger of the mission.
class CActDeactTrig : public CAct
{
public:
    explicit CActDeactTrig(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_TargetTriggerID;
};

// ---------------------------------------------------------------------------------------
// Objects, formations and scripts
// ---------------------------------------------------------------------------------------

// Act_AdjHealth: adds a delta to the relative health of every object with a label, clamped
// to 0..1.
class CActAdjHealth : public CAct
{
public:
    explicit CActAdjHealth(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_FormationID; // CreateID(s0): a key of the mission's LabelObjects
    float m_Delta;              // (ctor 0) f1
};

// Act_CallThorn: runs a Thorn script on an object or at a position.
class CActCallThorn : public CAct
{
public:
    explicit CActCallThorn(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Target;    // "" / s1 / "Player"
    FixedString<0x80> m_Script;
    Vector m_Position;         // (ctor 0) (i1, i2, i3) as floats
    int m_Mode;                // (ctor 0) 1 object, 2 position
};

// Act_Cloak: cloaks or decloaks every object with a label.
class CActCloak : public CAct
{
public:
    explicit CActCloak(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Formation; // s0 (its CreateID is the LabelObjects key)
    unsigned char m_Cloak;    // (ctor 0) b1
};

// CActLockDock::m_Mode, the "lock" / "unlock" of the script line.
enum LockDockMode
{
    LOCK_DOCK_UNLOCK = 0,
    LOCK_DOCK_LOCK = 1
};

// Act_LockDock: locks or unlocks a gate for the player or for everyone.
class CActLockDock : public CAct
{
public:
    explicit CActLockDock(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Target; // s0: "Player" or "Everyone"
    FixedString<0x30> m_Gate;   // s1: gate nickname (pub::GetNicknameID)
    // s2: "lock" gives LOCK_DOCK_LOCK, "unlock" LOCK_DOCK_UNLOCK, anything else leaves it. The
    // original constructor never writes it; here it starts at -1, a value Execute ignores like
    // any other that is not a LockDockMode.
    int m_Mode;
};

// Act_Destroy: destroys a labelled object, with an explosion or silently.
class CActDestroy : public CAct
{
public:
    explicit CActDestroy(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;
    // (ctor DESTROY_FUSE) s1 "EXPLODE" gives DESTROY_FUSE, "SILENT" DESTROY_VANISH.
    int m_DestroyMode;
};

// Act_LightFuse: lights a fuse on a labelled object.
class CActLightFuse : public CAct
{
public:
    explicit CActLightFuse(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x40> m_Fuse;
    FixedString<0x30> m_Label;
    float m_Delay;             // (ctor 0) optional f2
};

// Act_AddAmbient: starts an ambient script in a base room and records it in the mission's
// AmbientScenes.
class CActAddAmbient : public CAct
{
public:
    explicit CActAddAmbient(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x80> m_Path;
    int m_Handle;              // (ctor -1)
    unsigned int m_RoomID;     // (ctor 0) pub::GF::FindLocation(base, s1)
    unsigned int m_BaseID;     // (ctor 0) pub::GetBaseID(s2)
};

// Act_RemoveAmbient: stops an ambient script started by Act_AddAmbient.
class CActRemoveAmbient : public CAct
{
public:
    explicit CActRemoveAmbient(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x80> m_Path;
};

// Act_AddRTC: starts a real-time cutscene and adds it to the mission.
class CActAddRTC : public CAct
{
public:
    explicit CActAddRTC(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x80> m_Path;
    unsigned char m_Repeatable; // (ctor 0) s1 == "repeatable"
};

// Act_PilotParams: sets the flee mode of a mission NPC's pilot.
class CActPilotParams : public CAct
{
public:
    explicit CActPilotParams(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    int m_FleeMode;            // the flee mode named by s1
    FixedString<0x30> m_Label;
};

// Act_PopUpDialog: shows the player a pop-up dialog.
class CActPopUpDialog : public CAct
{
public:
    explicit CActPopUpDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_TitleID;    // (ctor 1) i0
    unsigned int m_TextID;     // (ctor 1) i1
    // (ctor 0) s2 "YES_NO", "YES_NO_LATER" or "CLOSE" as POP_UP_BUTTON_* flags.
    unsigned int m_Buttons;
};

// CActSetPriority::m_Priority of the script keywords.
enum ScriptPriority
{
    SCRIPT_PRIORITY_ALWAYS_EXECUTE = 0,   // ALWAYS_EXECUTE
    SCRIPT_PRIORITY_NORMAL = 1           // NORMAL
};

// Act_SetPriority: sets the script priority of every NPC with a label.
class CActSetPriority : public CAct
{
public:
    explicit CActSetPriority(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_FormationID; // CreateID(s0)
    // (ctor SCRIPT_PRIORITY_ALWAYS_EXECUTE) s1 "NORMAL" or "ALWAYS_EXECUTE".
    int m_Priority;
};

// CActSetFlee::m_Mode, the first keyword of the script line.
enum SetFleeMode
{
    SET_FLEE_POSITION = 0,   // SET_POS
    SET_FLEE_OBJECT = 1,     // SET_OBJ
    SET_FLEE_CLEAR = 2       // CLEAR
};

// Act_SetFlee: sets or clears where a mission NPC flees to.
class CActSetFlee : public CAct
{
public:
    explicit CActSetFlee(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Npc;
    // (ctor SET_FLEE_CLEAR) s0 "SET_POS", "SET_OBJ" or "CLEAR".
    int m_Mode;
    // The original constructor leaves m_Position, m_Distance and m_Dock unset.
    Vector m_Position;          // SET_POS f2..f4
    FixedString<0x30> m_Target;     // SET_OBJ s2
    float m_Distance;           // f5 / f3
    unsigned char m_Dock;      // b6 / b4; SetFleeObject's third argument
};

// Act_SetLifeTime: sets the life time of a mission NPC, or of every NPC with a label.
class CActSetLifeTime : public CAct
{
public:
    explicit CActSetLifeTime(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;      // s0 (an NPC, else a label of the NpcObjects)
    float m_LifeTime;           // (ctor 1.0f) f1
};

// Act_GiveMB / Act_GiveObjList: give an NPC a [MetaBehavior] / an [ObjList] (Act_GiveObjList
// also takes the player). Both share one Parse.
class CActGiveMb : public CAct
{
public:
    explicit CActGiveMb(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Npc;
    unsigned int m_ListID;      // CreateID(s1): [MetaBehavior] nickname
};

class CActGiveObjList : public CAct
{
public:
    explicit CActGiveObjList(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Npc;        // s0 (an NPC, or "Player")
    unsigned int m_ListID;      // CreateID(s1): [ObjList] nickname
};

// Act_Invulnerable: makes the player, the objects with a label or a named system object
// invulnerable or vulnerable.
class CActInvulnerable : public CAct
{
public:
    explicit CActInvulnerable(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;         // s0: "Player", a LabelObjects key or a label
    unsigned char m_Invulnerable; // (ctor 0) b1
    unsigned char m_PlayerCanDamage; // (ctor 0) optional b2: SetInvincible's third argument (!fromPlayers)
    float m_MaxHPLoss;             // (ctor 0) optional f3: SetInvincible's max HP loss fraction
};

// Act_MarkObj: marks or unmarks objects for the player.
class CActMarkObj : public CAct
{
public:
    explicit CActMarkObj(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;     // s0: a LabelObjects key or a label
    int m_Mode;                // (ctor 0) i1: pub::Player::MarkObj mode (0 unmark, 1 mark)
};

// Act_Jumper: sets whether the mission NPCs with a label are jumpers.
class CActJumper : public CAct
{
public:
    explicit CActJumper(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_LabelID;    // CreateID(s0): a label on the NPCs
    unsigned char m_Jumper;   // (ctor 0) b1
};

// Act_SendComm: sends a comm from a labelled object to another, to the player or to anyone.
class CActSendComm : public CAct
{
public:
    explicit CActSendComm(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Sender;    // s0 (label)
    FixedString<0x30> m_Receiver;  // s1 (label, "Player" or "anyone")
    unsigned int m_TextID;     // (ctor 0) pub::GetNicknameID(s2)
    // s6 head ("NO_HEAD" for none), s7 body, s8.. accessories.
    Costume m_SpeakerCostume;
    unsigned int m_VoiceID;    // (ctor 0) pub::GetVoiceID(s4)
    unsigned int m_CaptionIDs;   // (ctor 0) optional i5
    int m_Duration;            // (ctor -1) optional i3; kept only for -1 and 1..10
};

// Act_EtherComm: sends a comm without a sender object to a labelled ship.
class CActEtherComm : public CAct
{
public:
    explicit CActEtherComm(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Receiver;  // s2 (label)
    // s5 head ("NO_HEAD" for none), s6 body, s7.. accessories.
    Costume m_SpeakerCostume;
    unsigned int m_VoiceID;    // (ctor 0) pub::GetVoiceID(s0)
    unsigned int m_CaptionIDs;   // (ctor 0) i1
    unsigned int m_TextID;     // (ctor 0) pub::GetNicknameID(s3)
    int m_Duration;            // (ctor -1) i4; kept only for -1 and 1..10
};

// Act_SetOrient: turns a labelled object to a new orientation in place.
class CActSetOrient : public CAct
{
public:
    explicit CActSetOrient(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;
    Quaternion m_Orientation;   // f1..f4 (W, X, Y, Z; not normalized)
};

// Act_RelocateForm / Act_RelocateShip: move the formation of a mission NPC / a labelled
// object to a new placement. Both share one Parse.
class CActRelocateForm : public CAct
{
public:
    explicit CActRelocateForm(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;     // s0: the formation's NPC
    // Rotation from the normalized quaternion f4..f7 (identity without it), position f1..f3.
    Transform m_Placement;
};

class CActRelocateShip : public CAct
{
public:
    explicit CActRelocateShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;     // s0: a label
    Transform m_Placement;    // as in CActRelocateForm
};

// Act_RemoveCargo: removes a mission loot item from the player's cargo.
class CActRemoveCargo : public CAct
{
public:
    explicit CActRemoveCargo(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Loot;      // s0: a [MsnLoot] nickname
    int m_Count;               // (ctor 1) optional i1
};

// Act_RepChangeRequest: arms the mission's reputation pop-up for a system and a list of
// reputation groups.
class CActRepChangeRequest : public CAct
{
public:
    explicit CActRepChangeRequest(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned char m_Shown;               // (ctor 0; Parse leaves it)
    unsigned char m_Armed;               // (ctor 0; Parse sets 1)
    unsigned int m_SystemID;              // (ctor 0) pub::GetSystemID(s0)
    std::vector<unsigned int> m_Groups;   // GetReputationGroup(s1..s49), unique
};

// Act_StaticCam: puts the player's camera at a fixed placement and starts the cutscene clamps.
class CActStaticCam : public CAct
{
public:
    explicit CActStaticCam(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    // Rotation from the normalized quaternion f3..f6 (ctor identity), position f0..f2.
    Transform m_Camera;
    float m_Fov;               // (ctor 0) optional f7
    float m_Aspect;            // (ctor 0) optional f8
};

// Act_NNPath: points the player's neural net path at a position or a named system object.
class CActNNPath : public CAct
{
public:
    explicit CActNNPath(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    Vector m_Position;         // f2..f4, or the named system object's position
    FixedString<0x30> m_Label;     // s2 (label form)
    unsigned int m_SystemID;   // (ctor 0) pub::GetSystemID(s5 / s3)
    int m_TravelIDs;           // i0
    int m_TargetIDs;           // i1
};

// Act_PlayerForm: puts the player's ship and a mission NPC into a formation.
class CActPlayerForm : public CAct
{
public:
    explicit CActPlayerForm(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Npc;
    Formation* m_Formation;   // FindFormation(CreateID(s0))
};

// Act_SetRep: sets the reputation of the player or of a labelled object towards a faction.
class CActSetRep : public CAct
{
public:
    explicit CActSetRep(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Label;     // s0 (a label, or "Player")
    FixedString<0x30> m_Faction;
    unsigned int m_GroupID;    // (ctor 0) pub::Reputation::GetReputationGroup(s1)
    float m_Value;             // (ctor 0) f2, or the REP_* name of value 2
};

// Act_SetShipAndLoadout: gives the player a new ship and loadout.
class CActSetShipAndLoadout : public CAct
{
public:
    explicit CActSetShipAndLoadout(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x20> m_LoadoutName; // with value 1 present: value 0 again (as in the original)
    FixedString<0x20> m_ShipName;
    EquipDescVector m_Loadout;   // pub::GetLoadout of GetLoadoutID(s1) unless "none"
    unsigned int m_ShipArchID;   // (ctor 0) pub::GetShipID(s0) unless "none"
};

// Act_SetVibe: sets the attitude between two labelled objects.
class CActSetVibe : public CAct
{
public:
    explicit CActSetVibe(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_LabelA;
    FixedString<0x30> m_LabelB;
    float m_Lo;                // (ctor 0) value 2
    float m_Hi;                // (ctor 0) value 3, else value 2
};

// Act_SetVibeLbl: sets the attitude between every mission NPC or solar of one label and every
// one of another.
class CActSetVibeLbl : public CAct
{
public:
    explicit CActSetVibeLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_LabelA;     // CreateID(s0) (ctor CreateID(null), which is 0)
    unsigned int m_LabelB;     // CreateID(s1) (ctor CreateID(null), which is 0)
    float m_Lo;                // (ctor 0) value 2
    float m_Hi;                // (ctor 0) value 3, else value 2
};

// Act_SetVibeLblToShip: sets the attitude of every object with a label towards a labelled
// ship.
class CActSetVibeLblToShip : public CAct
{
public:
    explicit CActSetVibeLblToShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_FormationID; // CreateID(s0): a LabelObjects key
    FixedString<0x30> m_Ship;       // s1 (label)
    float m_Lo;                 // value 2
    float m_Hi;                 // value 3, else value 2
};

// Act_SetVibeShipToLbl: sets the attitude of a labelled ship towards every object with a
// label.
class CActSetVibeShipToLbl : public CAct
{
public:
    explicit CActSetVibeShipToLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Ship;       // s0 (label)
    unsigned int m_FormationID; // CreateID(s1): a LabelObjects key
    float m_Lo;                 // value 2
    float m_Hi;                 // value 3, else value 2
};

// ---------------------------------------------------------------------------------------
// Spawners: a copy of a mission object record handed to
// CMissionObject::SpawnMissionShipGroup / SpawnMissionSolar / SpawnMissionLoot.
// ---------------------------------------------------------------------------------------

// Act_SpawnShip: spawns a [MsnShip] / [MsnFormation] record, optionally at a new placement
// and with other objectives.
class CActSpawnShip : public CAct
{
public:
    explicit CActSpawnShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Name;        // s0: [MsnShip] / [MsnFormation] nickname
    FixedString<0x30> m_NewNickname; // (ctor "") the first slot's nickname with m_Rename
    // Rotation from the normalized quaternion f5..f8 (ctor identity), position f2..f4.
    Transform m_Placement;
    unsigned char m_Position;   // (ctor 0) value 2 present
    unsigned char m_Orientation; // (ctor 0) value 5 present
    // (ctor 0) Parse never sets it, as in the original, so Execute's rename branch never runs.
    unsigned char m_Rename;
    unsigned int m_ObjList;      // CreateID(s1): the first slot's init_objectives
};

// CActSpawnShipRel::m_Mode, the fourth value of the script line.
enum SpawnRelMode
{
    SPAWN_REL_POINT = 0,         // POINT
    SPAWN_REL_DIRECTIONAL = 1,   // DIRECTIONAL
    SPAWN_REL_RELATIVE = 2       // RELATIVE
};

// Act_SpawnShipRel: spawns a ship placed relative to a labelled object.
class CActSpawnShipRel : public CAct
{
public:
    explicit CActSpawnShipRel(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Name;        // s0: a ship slot or [MsnShip] / [MsnFormation] nickname
    FixedString<0x30> m_RelObj;      // s2: label of the reference object
    FixedString<0x30> m_NewNickname; // s8 (with m_Rename)
    Transform m_Offset;         // rotation identity (never parsed), offset f4..f6
    // s3: "POINT", "DIRECTIONAL" or "RELATIVE" (SpawnRelMode), else unchanged. The original
    // constructor never writes it; here it starts at -1, a mode ComputeSpawnPlacement treats
    // like any other that is not a SpawnRelMode (rotation only).
    int m_Mode;
    // The original has a byte here that the constructor zeroes; nothing reads it.
    unsigned char m_Rename;     // (ctor 0) value 8 present
    unsigned int m_ObjList;      // CreateID(s1)
    float m_Heading;             // (ctor -1.0f) optional f7, degrees about Y (< 0: none)
};

// Act_SpawnSolar / Act_SpawnFormation / Act_SpawnLoot: spawn a [MsnSolar], a [MsnShip] /
// [MsnFormation] or a [MsnLoot] record, optionally at a new placement. All three share one
// Parse.
class CActSpawnSolar : public CAct
{
public:
    explicit CActSpawnSolar(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Name;         // s0: [MsnSolar] nickname
    // Rotation from the normalized quaternion f4..f7 (ctor identity), position f1..f3.
    Transform m_Placement;
    unsigned char m_Position;    // (ctor 0) value 1 present
    unsigned char m_Orientation; // (ctor 0) value 4 present
};

class CActSpawnFormation : public CAct
{
public:
    explicit CActSpawnFormation(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Name;         // s0: [MsnShip] / [MsnFormation] nickname
    Transform m_Placement;       // as in CActSpawnSolar
    unsigned char m_Position;
    unsigned char m_Orientation;
};

class CActSpawnLoot : public CAct
{
public:
    explicit CActSpawnLoot(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    FixedString<0x30> m_Name;         // s0: [MsnLoot] nickname
    Transform m_Placement;       // as in CActSpawnSolar
    unsigned char m_Position;
    unsigned char m_Orientation;
};

// Act_StartDialog: starts a mission dialog, optionally after a delay.
class CActStartDialog : public CAct
{
public:
    explicit CActStartDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override;
    bool Execute() override;

private:
    unsigned int m_DialogID;      // CreateID(s0), a [Dialog] nickname
    int m_DelaySeconds;           // i1 (ctor -1): 1..10 (and -1) arm the delay
    // (ctor 0) The next Execute queues the action on the mission timers for m_DelaySeconds
    // instead of starting the dialog.
    unsigned char m_DelayPending;
};
