// The mission trigger actions: one class per Act_* key of a mission ini [Trigger] section.
//
// Every Act_* key is one retail class created by the opcode factory FUN_06ebb850, pushed onto
// the trigger's action list (trigger+0x08, FUN_06ecfc30) and executed in list order when the
// trigger's condition matches (FUN_06eb9af0 / FUN_06eb82c0). The bodies are in MissionAct.cpp.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#pragma once

#include "Core/ContentPlayerState.h"
#include "Common/Csys.h"
#include "Common/Goods.h"     // EquipDescVector (Act_SetShipAndLoadout)
#include "Common/INIReader.h"
#include "Common/Reputation.h" // Costume
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <list>
#include <vector>

class INIReader;
struct Formation;
struct CMissionScript;

// FUN_06ec9530 (non-virtual mission method, the mission pointer is unused): REP_* name ->
// reputation value (DAT_06fb4658..06fb4670: -1, -0.6, -0.2, 0, 0.2, 0.6, 1); any other name
// gives -2 (the 0xc0000000 default). The name is passed by value (RET 0x44).
float GetRepValueFromName(CMissionScript* script, FixedString<0x40> name);

// Base action. Vtable 06fb5a90: +0x00 LAB_06ec47c0 (scalar deleting dtor), +0x04/+0x08
// purecall. Fields: +0x04 owning mission (trigger+0x14), +0x08 ID_String cleared by the ctor
// and set to the owning trigger's id by FUN_06ebf700 right after Parse.
class CAct
{
public:
    explicit CAct(CMissionScript* inMission);
    virtual ~CAct();

    // +0x04: reads the rest of the Act_* line.
    virtual void Parse(INIReader& reader) = 0;
    // +0x08: runs the action. Called with no arguments by the trigger engine and by the
    // mission timer list (FUN_06eb9c60). Implementations return true.
    virtual bool Execute() = 0;

    // FUN_06ebf700 (shared with Cnd by /OPT:ICF): +0x08 = id.
    void SetTriggerID(unsigned int id);

    CMissionScript* m_Mission; // +0x04
    unsigned int m_TriggerID;  // +0x08 ID_String
};

// Act_ActTrig: new(0x10), ctor FUN_06ec7880, vtable 06fb5ba4.
// +0x0c id of the trigger to activate.
class CActActTrig : public CAct
{
public:
    explicit CActActTrig(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7900
    bool Execute() override;                 // LAB_06ec7920

    unsigned int m_TargetTriggerID; // +0x0c ID_String
};

// Act_ChangeState: new(0x14), ctor FUN_06ec55c0, vtable 06fb5ad0.
// +0x0c desired mission state (mission vtbl +0x68 of s0), +0x10 id (ctor 1).
class CActChangeState : public CAct
{
public:
    explicit CActChangeState(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec55f0
    bool Execute() override;                 // LAB_06ec5640

    int m_State;              // +0x0c (ctor -1)
    unsigned int m_MadLibID;   // +0x10 (ctor 1); passed to mission +0x2e8.
};

// Act_GCSClamp: new(0x10), ctor FUN_06ec8b00, vtable 06fb5c58. +0x0c byte (ctor 0).
class CActGcsClamp : public CAct
{
public:
    explicit CActGcsClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // LAB_06ec8b30

    unsigned char m_Clamp; // +0x0c get_value_bool(0)
};

// Act_RandomPop: new(0x10), ctor FUN_06ecdb10 (+0x0c not set), vtable 06fb5fa8.
class CActRandomPop : public CAct
{
public:
    explicit CActRandomPop(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // LAB_06ecdb50

    unsigned char m_Enabled; // +0x0c get_value_bool(0)
};

// CActRandomPopSphere::Mode, the "on" / "off" of the script line.
enum RandomPopSphereMode
{
    RANDOM_POP_SPHERE_ON = 0,    // remove the exclusion sphere
    RANDOM_POP_SPHERE_OFF = 1    // add it
};

// Act_RandomPopSphere: new(0x20), ctor FUN_06ecdb70 (fields not set), vtable 06fb5fb4.
class CActRandomPopSphere : public CAct
{
public:
    explicit CActRandomPopSphere(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecdb90
    bool Execute() override;                 // LAB_06ecdc80

    float m_CenterX; // +0x0c f0
    float m_CenterY; // +0x10 f1
    float m_CenterZ; // +0x14 f2
    float m_Radius;  // +0x18 f3
    int m_Mode;      // +0x1c s4: "on" 0 (remove the exclusion sphere), "off" 1 (add it)
};

// Act_RpopAttClamp: new(0x10), ctor FUN_06ece780 (+0x0c not set), vtable 06fb6024.
class CActRpopAttClamp : public CAct
{
public:
    explicit CActRpopAttClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // LAB_06ece7a0

    unsigned char m_Clamp; // +0x0c get_value_bool(0)
};

// Act_RpopTLAttacksEnabled: new(0x10), ctor FUN_06ece7b0 (+0x0c not set), vtable 06fb6030.
class CActRpopTlAttacksEnabled : public CAct
{
public:
    explicit CActRpopTlAttacksEnabled(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // LAB_06ece7d0

    unsigned char m_Enabled; // +0x0c get_value_bool(0)
};

// Act_Save: new(0x14), ctor FUN_06ec4750, vtable 06fb5a84.
class CActSave : public CAct
{
public:
    explicit CActSave(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec47e0
    bool Execute() override;                 // FUN_06ec4820

    unsigned int m_SaveTriggerID; // +0x0c ID_String CreateID(s0)
    unsigned int m_SaveType;      // +0x10 (ctor 1) optional i1
};

// Act_SetVibeOfferBaseHack: new(0x10), ctor FUN_06ecab80, vtable 06fb5de8.
class CActSetVibeOfferBaseHack : public CAct
{
public:
    explicit CActSetVibeOfferBaseHack(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecabc0
    bool Execute() override;                 // FUN_06ecabe0

    unsigned int m_BaseID; // +0x0c (ctor 0) pub::GetNicknameId(s0)
};

// Act_AdjAcct: new(0x10), ctor FUN_06ec7ec0, vtable 06fb5be0. +0x0c = 0.
class CActAdjAcct : public CAct
{
public:
    explicit CActAdjAcct(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9ac0
    bool Execute() override;                 // FUN_06ec7ef0

    int m_Amount; // +0x0c get_value_int(0)
};

// Act_ForceLand: new(0x10), ctor FUN_06ec8a30, vtable 06fb5c4c. +0x0c = 0.
class CActForceLand : public CAct
{
public:
    explicit CActForceLand(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec8a60
    bool Execute() override;                 // LAB_06ec8ae0

    unsigned int m_BaseID; // +0x0c pub::GetBaseID(s0 as TString<0x20>)
};

// Act_GiveNNObjs: new(0xc), ctor FUN_06ecad60, vtable 06fb5e00; Parse is the base no-op.
class CActGiveNNObjs : public CAct
{
public:
    explicit CActGiveNNObjs(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ebf6f0
    bool Execute() override;                 // LAB_06ecad80
};

// Act_PlayNN: new(0x10), ctor FUN_06ecd340, vtable 06fb5f24. +0x0c = 0.
class CActPlayNN : public CAct
{
public:
    explicit CActPlayNN(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecabc0
    bool Execute() override;                 // LAB_06ecd370

    unsigned int m_MessageID; // +0x0c pub::GetNicknameId(s0)
};

// Act_PlaySoundEffect: new(0x10), ctor FUN_06ecd390, vtable 06fb5f30. +0x0c = 0.
class CActPlaySoundEffect : public CAct
{
public:
    explicit CActPlaySoundEffect(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecabc0
    bool Execute() override;                 // LAB_06ecd3c0

    unsigned int m_SoundID; // +0x0c pub::GetNicknameId(s0)
};

// Act_PobjIdle: new(0xc), ctor FUN_06ecd4f0, vtable 06fb5f48; Parse is the base no-op.
class CActPobjIdle : public CAct
{
public:
    explicit CActPobjIdle(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ebf6f0
    bool Execute() override;                 // LAB_06ecd510
};

// Act_SetOffer: new(0x10), ctor FUN_06ec9300, vtable 06fb5cec. +0x0c = 0.
class CActSetOffer : public CAct
{
public:
    explicit CActSetOffer(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9ac0
    bool Execute() override;                 // FUN_06ec9330

    unsigned int m_OfferID; // +0x0c get_value_int(0): mad-lib id of mission+0x68
};

// Act_SetTitle: new(0x10), ctor FUN_06ec9a90, vtable 06fb5dac. +0x0c = 0.
class CActSetTitle : public CAct
{
public:
    explicit CActSetTitle(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9ac0
    bool Execute() override;                 // FUN_06ec9ae0

    unsigned int m_TitleID; // +0x0c get_value_int(0): mad-lib id of mission+0x50
};

// Act_RevertCam: new(0xc), ctor FUN_06ece730, vtable 06fb6018; Parse is the base no-op.
class CActRevertCam : public CAct
{
public:
    explicit CActRevertCam(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ebf6f0
    bool Execute() override;                 // FUN_06ece750
};

// Act_DebugMsg: new(0x90), ctor FUN_06ec7a80, vtable 06fb5bbc. +0x0c TString<0x80> "".
class CActDebugMsg : public CAct
{
public:
    explicit CActDebugMsg(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec7af0
    bool Execute() override;                 // LAB_06ea1460

    FixedString<0x80> m_Text; // +0x0c s0
};

// Act_DisableEnc / Act_EnableEnc: new(0x30), ctors FUN_06ec8370 / FUN_06ec85b0, vtables
// 06fb5c04 / 06fb5c28, shared Parse FUN_06ec83e0 (+0x0c TString<0x20> = s0).
class CActDisableEnc : public CAct
{
public:
    explicit CActDisableEnc(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec83e0
    bool Execute() override;                 // LAB_06ec8440

    FixedString<0x20> m_Encounter; // +0x0c [MsnRandEnc] nickname
};

class CActEnableEnc : public CAct
{
public:
    explicit CActEnableEnc(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec83e0
    bool Execute() override;                 // LAB_06ec8620

    FixedString<0x20> m_Encounter; // +0x0c
};

// Act_DisableTradelane: new(0x10), ctor FUN_06ec84c0, vtable 06fb5c10. +0x0c = 0.
class CActDisableTradelane : public CAct
{
public:
    explicit CActDisableTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecabc0
    bool Execute() override;                 // LAB_06ec84f0

    unsigned int m_RingID; // +0x0c pub::GetNicknameId(s0)
};

// Act_DockRequest: new(0x14), ctor FUN_06ec8500, vtable 06fb5c1c. +0x0c = 0; +0x10 is an
// ID_String cleared by the ctor and never written or read again.
class CActDockRequest : public CAct
{
public:
    explicit CActDockRequest(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecabc0
    bool Execute() override;                 // LAB_06ec8570

    unsigned int m_TargetID;   // +0x0c pub::GetNicknameId(s0)
    IDString Field_0x10;    // +0x10 cleared by the ctor (retail calls ID_String::clear; the port
                             // stores 0); Execute (LAB_06ec8570) reads only +0x0c
};

// Act_EnableManeuver: new(0x14), ctor FUN_06ec86a0, vtable 06fb5c34.
class CActEnableManeuver : public CAct
{
public:
    explicit CActEnableManeuver(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec86d0
    bool Execute() override;                 // LAB_06ec8710

    int m_ManeuverID;         // +0x0c (ctor -1) BehaviorTypes::get_behavior_id(s0)
    unsigned char m_Enable;  // +0x10 (ctor 1) get_value_bool(1)
};

// Act_LockManeuvers: new(0x10), ctor FUN_06ec5f70, vtable 06fb5b28. +0x0c = 0.
class CActLockManeuvers : public CAct
{
public:
    explicit CActLockManeuvers(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // LAB_06ec5fa0

    unsigned char m_Lock; // +0x0c get_value_bool(0)
};

// Act_HostileClamp: new(0x10), ctor FUN_06ecaf90, vtable 06fb5e18. +0x0c = 1.
class CActHostileClamp : public CAct
{
public:
    explicit CActHostileClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecafc0
    bool Execute() override;                 // LAB_06ecafe0

    unsigned char m_Clamp; // +0x0c !get_value_bool(0)
};

// Act_NagClamp: new(0x10), ctor FUN_06ecb3f0, vtable 06fb5e3c. +0x0c = 0, +0x0d = +0x0e = 1.
class CActNagClamp : public CAct
{
public:
    explicit CActNagClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdb30
    bool Execute() override;                 // FUN_06ecb420

    unsigned char m_Clamp;     // +0x0c get_value_bool(0)
    // +0x0d / +0x0e: 1 from the ctor (06ecb405); Parse (FUN_06ecdb30) and Execute
    // (FUN_06ecb420) do not touch them.
    unsigned char Field_0x0d;
    unsigned char Field_0x0e;
};

// Act_PlayerEnemyClamp: new(0x14), ctor FUN_06eccb30, vtable 06fb5ef4. +0x0c = +0x10 = 2.
class CActPlayerEnemyClamp : public CAct
{
public:
    explicit CActPlayerEnemyClamp(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06eccb60
    bool Execute() override;                 // FUN_06eccb90

    int m_MinClamp; // +0x0c get_value_int(0)
    int m_MaxClamp; // +0x10 get_value_int(1)
};

// Act_MovePlayer: new(0x1c), ctor FUN_06ecb350 (fields not set), vtable 06fb5e30.
class CActMovePlayer : public CAct
{
public:
    explicit CActMovePlayer(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecb370
    bool Execute() override;                 // LAB_06ecb3d0

    Vector m_Position; // +0x0c f0..f2
    float m_RadiusSq;  // +0x18 f3 * f3
};

// Act_RemoveRTC: new(0x90), ctor FUN_06ece170, vtable 06fb5fe0. +0x0c TString<0x80> "".
class CActRemoveRTC : public CAct
{
public:
    explicit CActRemoveRTC(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec1be0 (shared with Cnd_RTCDone)
    bool Execute() override;                 // LAB_06ece1e0

    FixedString<0x80> m_RTCFile; // +0x0c s0
};

// Act_SetNNHidden: new(0x14), ctor FUN_06ec8f20, vtable 06fb5c94. +0x0c = 0, +0x10 =
// CreateID("").
class CActSetNNHidden : public CAct
{
public:
    explicit CActSetNNHidden(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec8fa0
    bool Execute() override;                 // FUN_06ec8fe0

    unsigned char m_Visible;  // +0x0c !get_value_bool(1)
    unsigned int m_ObjectiveID; // +0x10 ID_String CreateID(s0)
};

// CActSetNNObj::State of the script keywords (the objective's Type, CMissionObjective).
enum NNObjKeywordState
{
    NN_OBJ_STATE_HISTORY = 0x12a,            // HISTORY
    NN_OBJ_STATE_OBJECTIVE = 0x11a,          // OBJECTIVE
    NN_OBJ_STATE_OBJECTIVE_HISTORY = 0x13a    // OBJECTIVE_HISTORY
};

// Act_SetNNObj: new(0x14), ctor FUN_06ec9030, vtable 06fb5ca4. +0x0c = CreateID(""),
// +0x10 = 0x3a.
class CActSetNNObj : public CAct
{
public:
    explicit CActSetNNObj(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec90b0
    bool Execute() override;                 // FUN_06ec9150

    unsigned int m_ObjectiveID; // +0x0c ID_String CreateID(s0)
    int m_State;                // +0x10 objective state (HISTORY 0x12a, OBJECTIVE 0x11a,
                              // OBJECTIVE_HISTORY 0x13a)
};

// Act_SetNNState: new(0x14), ctor FUN_06ec91a0, vtable 06fb5cd8. +0x0c = CreateID(""),
// +0x10 = 4.
class CActSetNNState : public CAct
{
public:
    explicit CActSetNNState(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9220
    bool Execute() override;                 // LAB_06ec92e0

    unsigned int m_ObjectiveID; // +0x0c ID_String CreateID(s0)
    int m_State;                // +0x10 ACTIVE 1, INACTIVE 4, COMPLETE 3, FAILED 2
};

// Act_NNIds: new(0x14), ctor FUN_06ecc720, vtable 06fb5edc. +0x0c = 1, +0x10 = 9.
class CActNNIDs : public CAct
{
public:
    explicit CActNNIDs(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecc750
    bool Execute() override;                 // FUN_06ecc7f0

    int m_TextID;      // +0x0c get_value_int(0)
    int m_MessageType; // +0x10 OBJECTIVE 7, HISTORY 8, OBJECTIVE_HISTORY 9
};

// Act_PlayMusic: new(0x28), ctor FUN_06ecd120, vtable 06fb5f18. +0x0c the pub::Audio
// track (4 ids 0, byte 0, fade -1.0f), +0x24 cancel flag 0.
class CActPlayMusic : public CAct
{
public:
    explicit CActPlayMusic(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecd160
    bool Execute() override;                 // LAB_06ecd310

    pub::Audio::Tryptich m_Music; // +0x0c ids s0..s3, +0x1c b5, +0x20 fade f4 (float bits)
    unsigned char m_Cancel;      // +0x24 no values / "no_params"
};

// Act_PlayerCanDock: new(0x20), ctor FUN_06ecc8b0, vtable 06fb5ee8 (own dtor FUN_06ecc8f0,
// the vector at +0x10). +0x0c is not set by the ctor.
class CActPlayerCanDock : public CAct
{
public:
    explicit CActPlayerCanDock(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecc910
    bool Execute() override;                 // FUN_06eccb00

    unsigned char m_CanDock;                   // +0x0c get_value_bool(0)
    std::vector<unsigned int> m_Exceptions;     // +0x10 GetNicknameId(s1..)
};

// Act_PlayerCanTradelane: new(0x20), ctor FUN_06eccbe0, vtable 06fb5f00 (dtor FUN_06ecc8f0).
class CActPlayerCanTradelane : public CAct
{
public:
    explicit CActPlayerCanTradelane(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06eccc50
    bool Execute() override;                 // FUN_06ecce90

    unsigned char m_CanTradelane;              // +0x0c (ctor 1) get_value_bool(0)
    std::vector<TlrException> m_Exceptions;    // +0x10 {GetNicknameId(s_i), GetNicknameId(s_i+1)}
};

// Act_DisableFriendlyFire: new(0x18), ctor FUN_06ec8080, vtable 06fb5bf8 (own dtor
// FUN_06ec8100, the list at +0x0c).
class CActDisableFriendlyFire : public CAct
{
public:
    explicit CActDisableFriendlyFire(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec81a0
    bool Execute() override;                 // LAB_06ec8270

    std::list<FixedString<0x30>> m_Labels;          // +0x0c s0.. (node 0x3c)
};

// Act_SetInitialPlayerPos: new(0x3c), ctor FUN_06ecd990, vtable 06fb5f9c. +0x0c identity
// matrix, +0x30 position 0.
class CActSetInitialPlayerPos : public CAct
{
public:
    explicit CActSetInitialPlayerPos(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecd9e0
    bool Execute() override;                 // FUN_06ecdad0

    Matrix m_Orientation; // +0x0c quaternion (W=f3, X=f4, Y=f5, Z=f6) through the math engine
    Vector m_Position;    // +0x30 f0..f2
};

// Act_DeactTrig: new(0x10), ctor FUN_06ec79e0, vtable 06fb5bb0.
// +0x0c id of the trigger to deactivate.
class CActDeactTrig : public CAct
{
public:
    explicit CActDeactTrig(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7900
    bool Execute() override;                 // LAB_06ec7a60

    unsigned int m_TargetTriggerID; // +0x0c ID_String
};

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

    unsigned int m_SpeakerID;           // +0x04 SpaceObj id of the speaker label (0 = none)
    unsigned int m_PlayerID;            // +0x08
    unsigned int m_SystemID;            // +0x0c the player's system (message 0x3b updates it)
    Costume const* m_SpeakerCostume;    // +0x10 &[NPC] space_costume of the speaker, or null
    unsigned int m_VoiceID;             // +0x14 [NPC] voice, or 0
    unsigned int m_LineID;              // +0x18 GetNicknameId of the last line
    unsigned int m_SpeakerNameID;       // +0x1c [NPC] individual_name, or 1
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

    unsigned int m_NagID; // +0x0c ID_String CreateID(s0)
};

// ---------------------------------------------------------------------------------------
// Objects, formations and scripts
// ---------------------------------------------------------------------------------------

// Act_AdjHealth: new(0x14), ctor FUN_06ec4e50, vtable 06fb5ab8.
class CActAdjHealth : public CAct
{
public:
    explicit CActAdjHealth(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec4ec0
    bool Execute() override;                 // FUN_06ec4f00

    unsigned int m_FormationID; // +0x0c ID_String CreateID(s0): key of the mission +0xec multimap
    float m_Delta;              // +0x10 (ctor 0) f1
};

// Act_CallThorn: new(0xd4), ctor FUN_06ec51f0, vtable 06fb5ac4.
class CActCallThorn : public CAct
{
public:
    explicit CActCallThorn(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec52e0
    bool Execute() override;                 // LAB_06ec54b0

    FixedString<0x30> m_Target;    // +0x0c "" / s1 / "Player"
    FixedString<0x80> m_Script;    // +0x40 s0
    Vector m_Position;         // +0xc4 (ctor 0) (i1, i2, i3) as floats
    int m_Mode;                // +0xd0 (ctor 0) 1 object, 2 position
};

// Act_Cloak: new(0x44), ctor FUN_06ec5660, vtable 06fb5adc.
class CActCloak : public CAct
{
public:
    explicit CActCloak(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec5690
    bool Execute() override;                 // LAB_06ec5700

    FixedString<0x30> m_Formation; // +0x0c s0 (CreateID -> the +0xec multimap key)
    unsigned char m_Cloak;    // +0x40 (ctor 0) b1
};

// CActLockDock::Mode, the "lock" / "unlock" of the script line.
enum LockDockMode
{
    LOCK_DOCK_UNLOCK = 0,
    LOCK_DOCK_LOCK = 1
};

// Act_LockDock: new(0x78), ctor FUN_06ec5cb0, vtable 06fb5b00.
class CActLockDock : public CAct
{
public:
    explicit CActLockDock(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec5d60
    bool Execute() override;                 // LAB_06ec5e60

    FixedString<0x30> m_Target; // +0x0c s0: "Player" or "Everyone"
    FixedString<0x30> m_Gate;   // +0x40 s1: gate nickname (pub::GetNicknameId)
    // +0x74 s2: "lock" -> 1, "unlock" -> 0, anything else leaves it. Retail's ctor never writes
    // it (raw operator new memory); the port starts it at -1, a value Execute ignores like any
    // other that is neither 0 nor 1.
    int m_Mode;
};

// Act_Destroy: new(0x44), ctor FUN_06ec7f20, vtable 06fb5bec.
class CActDestroy : public CAct
{
public:
    explicit CActDestroy(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec7f90
    bool Execute() override;                 // FUN_06ec8050

    FixedString<0x30> m_Label;     // +0x0c s0
    int m_DestroyMode;         // +0x40 (ctor 1) "EXPLODE" 1 / "SILENT" 0
};

// Act_LightFuse: new(0x88), ctor FUN_06ec58a0, vtable 06fb5ae8.
class CActLightFuse : public CAct
{
public:
    explicit CActLightFuse(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec5960
    bool Execute() override;                 // LAB_06ec5a40

    FixedString<0x40> m_Fuse;      // +0x0c s1
    FixedString<0x30> m_Label;     // +0x50 s0
    float m_Delay;             // +0x84 (ctor 0) optional f2
};

// Act_AddAmbient: new(0x9c), ctor FUN_06ec7b50, vtable 06fb5bc8. +0x0c is the 0x90-byte
// ambient scene record appended to mission +0x310.
class CActAddAmbient : public CAct
{
public:
    explicit CActAddAmbient(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec7b90
    bool Execute() override;                 // LAB_06ec7c30

    FixedString<0x80> m_Path;      // +0x0c s0
    int m_Handle;              // +0x90 (ctor -1)
    unsigned int m_RoomID;     // +0x94 (ctor 0) pub::GF::FindLocation(base, s1)
    unsigned int m_BaseID;     // +0x98 (ctor 0) pub::GetBaseID(s2)
};

// Act_RemoveAmbient: new(0x90), ctor FUN_06ece1f0, vtable 06fb5fec.
class CActRemoveAmbient : public CAct
{
public:
    explicit CActRemoveAmbient(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec1be0
    bool Execute() override;                 // FUN_06ece220

    FixedString<0x80> m_Path;      // +0x0c s0
};

// Act_AddRTC: new(0x94), ctor FUN_06ec7cd0, vtable 06fb5bd4.
class CActAddRTC : public CAct
{
public:
    explicit CActAddRTC(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec7d40
    bool Execute() override;                 // LAB_06ec7de0

    FixedString<0x80> m_Path;       // +0x0c s0
    unsigned char m_Repeatable; // +0x90 (ctor 0) s1 == "repeatable"
};

// Act_PilotParams: new(0x44), ctor FUN_06ecd3e0, vtable 06fb5f3c.
class CActPilotParams : public CAct
{
public:
    explicit CActPilotParams(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecd410
    bool Execute() override;                 // FUN_06ecd4c0

    int m_FleeMode;            // +0x0c (not set by the ctor) DAT_06fce300 value of s1
    FixedString<0x30> m_Label;     // +0x10 s0
};

// Act_PopUpDialog: new(0x18), ctor FUN_06ecd560, vtable 06fb5f54.
class CActPopUpDialog : public CAct
{
public:
    explicit CActPopUpDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecd5a0
    bool Execute() override;                 // FUN_06ecd6a0

    unsigned int m_TitleID;    // +0x0c (ctor 1) i0
    unsigned int m_TextID;     // +0x10 (ctor 1) i1
    unsigned int m_Buttons;    // +0x14 (ctor 0) YES_NO 3, YES_NO_LATER 7, CLOSE 8
};

// CActSetPriority::Priority of the script keywords.
enum ScriptPriority
{
    SCRIPT_PRIORITY_ALWAYS_EXECUTE = 0,   // ALWAYS_EXECUTE
    SCRIPT_PRIORITY_NORMAL = 1           // NORMAL
};

// Act_SetPriority: new(0x14), ctor FUN_06ecd7d0, vtable 06fb5f78.
class CActSetPriority : public CAct
{
public:
    explicit CActSetPriority(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecd840
    bool Execute() override;                 // LAB_06ecd8b0

    unsigned int m_FormationID; // +0x0c ID_String CreateID(s0)
    int m_Priority;             // +0x10 (ctor 0) NORMAL 1, ALWAYS_EXECUTE 0
};

// CActSetFlee::Mode, the first keyword of the script line.
enum SetFleeMode
{
    SET_FLEE_POSITION = 0,   // SET_POS
    SET_FLEE_OBJECT = 1,     // SET_OBJ
    SET_FLEE_CLEAR = 2       // CLEAR
};

// Act_SetFlee: new(0x8c), ctor FUN_06ec8b50, vtable 06fb5c64.
class CActSetFlee : public CAct
{
public:
    explicit CActSetFlee(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec8b90
    bool Execute() override;                 // LAB_06ec8d40

    FixedString<0x30> m_Npc;        // +0x0c s1
    int m_Mode;                 // +0x40 (ctor 2) SET_POS 0, SET_OBJ 1, CLEAR 2
    Vector m_Position;          // +0x44 SET_POS f2..f4 (not set by the ctor)
    FixedString<0x30> m_Target;     // +0x50 SET_OBJ s2
    float m_Distance;           // +0x84 f5 / f3 (not set by the ctor)
    unsigned char m_Flag;      // +0x88 b6 / b4 (not set by the ctor); SetFleeObject's third
};

// Act_SetLifeTime: new(0x44), ctor FUN_06ec8dd0, vtable 06fb5c88.
class CActSetLifeTime : public CAct
{
public:
    explicit CActSetLifeTime(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec8e00
    bool Execute() override;                 // LAB_06ec8e70

    FixedString<0x30> m_Label;      // +0x0c s0 (an NPC, else a label of the +0xa4 NPCs)
    float m_LifeTime;           // +0x40 (ctor 1.0f) f1
};

// Act_GiveMB / Act_GiveObjList: new(0x44), ctors FUN_06ecac70 / FUN_06ecad90, vtables
// 06fb5df4 / 06fb5e0c, shared Parse FUN_06ecae40.
class CActGiveMb : public CAct
{
public:
    explicit CActGiveMb(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecae40
    bool Execute() override;                 // LAB_06ecace0

    FixedString<0x30> m_Npc;        // +0x0c s0
    unsigned int m_ListID;      // +0x40 ID_String CreateID(s1): [MetaBehavior] nickname
};

class CActGiveObjList : public CAct
{
public:
    explicit CActGiveObjList(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecae40
    bool Execute() override;                 // LAB_06ecaec0

    FixedString<0x30> m_Npc;        // +0x0c s0 (an NPC, or "Player")
    unsigned int m_ListID;      // +0x40 ID_String CreateID(s1): [m_ObjList] nickname
};

// Act_Invulnerable: new(0x48), ctor FUN_06ecb000, vtable 06fb5e24.
class CActInvulnerable : public CAct
{
public:
    explicit CActInvulnerable(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecb030
    bool Execute() override;                 // LAB_06ecb0d0

    FixedString<0x30> m_Label;         // +0x0c s0: "Player", a formation (+0xec key) or a label
    unsigned char m_Invulnerable; // +0x40 (ctor 0) b1
    unsigned char m_PlayerCanDamage; // +0x41 (ctor 0) optional b2: SetInvincible's third argument (!fromPlayers)
    float m_MaxHPLoss;             // +0x44 (ctor 0) optional f3: SetInvincible's max HP loss fraction
};

// Act_MarkObj: new(0x44), ctor FUN_06ec5fc0, vtable 06fb5b34.
class CActMarkObj : public CAct
{
public:
    explicit CActMarkObj(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec6050
    bool Execute() override;                 // LAB_06ec60c0

    FixedString<0x30> m_Label;     // +0x0c s0: a formation (+0xec key) or a label
    int m_Mode;                // +0x40 (ctor 0) i1: pub::Player::MarkObj mode (0 unmark, 1 mark)
};

// Act_Jumper: new(0x14), ctor FUN_06ec5a90, vtable 06fb5af4.
class CActJumper : public CAct
{
public:
    explicit CActJumper(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec5b00
    bool Execute() override;                 // LAB_06ec5b40

    unsigned int m_LabelID;    // +0x0c ID_String CreateID(s0): a label on the NPCs (+0x17c)
    unsigned char m_Jumper;   // +0x10 (ctor 0) b1
};

// Act_SendComm: new(0xbc), ctor FUN_06ec4910, vtable 06fb5a9c.
class CActSendComm : public CAct
{
public:
    explicit CActSendComm(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec49f0
    bool Execute() override;                 // LAB_06ec4cf0

    FixedString<0x30> m_Sender;    // +0x0c s0 (label)
    FixedString<0x30> m_Receiver;  // +0x40 s1 (label, "Player" or "anyone")
    unsigned int m_TextID;     // +0x74 (ctor 0) pub::GetNicknameId(s2)
    // +0x78 (ctor: the four parts and the count 0, the accessories not written) s6 head
    // ("NO_HEAD" 0), s7 body, s8.. accessories.
    Costume m_SpeakerCostume;
    unsigned int m_VoiceID;    // +0xac (ctor 0) pub::GetVoiceID(s4)
    unsigned int m_CaptionIDs;   // +0xb0 (ctor 0) optional i5
    int m_Duration;            // +0xb4 (ctor -1) optional i3; kept only for -1 and 1..10
};

// Act_EtherComm: new(0x84), ctor FUN_06ec8730, vtable 06fb5c40.
class CActEtherComm : public CAct
{
public:
    explicit CActEtherComm(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ec87c0
    bool Execute() override;                 // LAB_06ec8990

    FixedString<0x30> m_Receiver;  // +0x0c s2 (label)
    // +0x40 (ctor: the four parts and the count 0, the accessories not written) s5 head
    // ("NO_HEAD" 0), s6 body, s7.. accessories.
    Costume m_SpeakerCostume;
    unsigned int m_VoiceID;    // +0x74 (ctor 0) pub::GetVoiceID(s0)
    unsigned int m_CaptionIDs;   // +0x78 (ctor 0) i1
    unsigned int m_TextID;     // +0x7c (ctor 0) pub::GetNicknameId(s3)
    int m_Duration;            // +0x80 (ctor -1) i4; kept only for -1 and 1..10
};

// Act_SetOrient: new(0x50), ctor FUN_06ec93a0, vtable 06fb5cf8.
class CActSetOrient : public CAct
{
public:
    explicit CActSetOrient(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec93d0
    bool Execute() override;                 // LAB_06ec9470

    FixedString<0x30> m_Label;       // +0x0c s0
    Quaternion m_Orientation;   // +0x40 f1..f4 (W, X, Y, Z; not normalized; not set by the ctor)
};

// Act_RelocateForm / Act_RelocateShip: new(0x70), ctors FUN_06ecdce0 / FUN_06ece060, vtables
// 06fb5fc8 / 06fb5fd4, shared Parse FUN_06ecdd30.
class CActRelocateForm : public CAct
{
public:
    explicit CActRelocateForm(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdd30
    bool Execute() override;                 // FUN_06ecdea0

    FixedString<0x30> m_Label;     // +0x0c s0: the formation's NPC
    Transform m_Placement;    // +0x40 rotation (identity) from the normalized quaternion
                             // f4..f7, +0x64 position f1..f3
};

class CActRelocateShip : public CAct
{
public:
    explicit CActRelocateShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ecdd30
    bool Execute() override;                 // LAB_06ece100

    FixedString<0x30> m_Label;     // +0x0c s0: a label
    Transform m_Placement;    // +0x40 / +0x64 as Act_RelocateForm
};

// Act_RemoveCargo: new(0x44), ctor FUN_06ece2a0, vtable 06fb5ff8.
class CActRemoveCargo : public CAct
{
public:
    explicit CActRemoveCargo(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ece2d0
    bool Execute() override;                 // LAB_06ece350

    FixedString<0x30> m_Loot;      // +0x0c s0: a [MsnLoot] nickname
    int m_Count;               // +0x40 (ctor 1) optional i1
};

// Act_RepChangeRequest: new(0x24), ctor FUN_06ece430, vtable 06fb600c (own dtor FUN_06ece470,
// the vector at +0x14).
class CActRepChangeRequest : public CAct
{
public:
    explicit CActRepChangeRequest(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ece4c0
    bool Execute() override;                 // LAB_06ece590

    unsigned char m_Shown;               // +0x0c (ctor 0; Parse leaves it) -> mission +0x2cc
    unsigned char m_Armed;               // +0x0d (ctor 0; Parse sets 1) -> mission +0x2cd
    unsigned int m_SystemID;              // +0x10 (ctor 0) pub::GetSystemID(s0) -> mission +0x2d0
    std::vector<unsigned int> m_Groups;   // +0x14 GetReputationGroup(s1..s49), unique -> +0x2d4
};

// Act_StaticCam: new(0x44), ctor FUN_06ece960, vtable 06fb6048.
class CActStaticCam : public CAct
{
public:
    explicit CActStaticCam(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ece9b0
    bool Execute() override;                 // FUN_06eceae0

    Transform m_Camera;        // +0x0c rotation (identity) from the normalized quaternion f3..f6,
                             // +0x30 position f0..f2
    float m_Fov;               // +0x3c (ctor 0) optional f7
    float m_Aspect;            // +0x40 (ctor 0) optional f8
};

// Act_NNPath: new(0x58), ctor FUN_06ecc3f0, vtable 06fb5ecc.
class CActNNPath : public CAct
{
public:
    explicit CActNNPath(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // LAB_06ecc420
    bool Execute() override;                 // LAB_06ecc610

    Vector m_Position;         // +0x0c f2..f4, or the named system object's position (not set by
                             // the ctor)
    FixedString<0x30> m_Label;     // +0x18 s2 (label form)
    unsigned int m_SystemID;   // +0x4c (ctor 0) pub::GetSystemID(s5 / s3)
    int m_TravelIDs;           // +0x50 i0 (not set by the ctor)
    int m_TargetIDs;           // +0x54 i1 (not set by the ctor)
};

// Act_PlayerForm: new(0x44), ctor FUN_06eccec0, vtable 06fb5f0c.
class CActPlayerForm : public CAct
{
public:
    explicit CActPlayerForm(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06eccf30
    bool Execute() override;                 // LAB_06eccfc0

    FixedString<0x30> m_Npc;       // +0x0c s1
    Formation* m_Formation;   // +0x40 FUN_06efd1a0(CreateID(s0)) (not set by the ctor)
};

// Act_SetRep: new(0x7c), ctor FUN_06ec9620, vtable 06fb5d94.
class CActSetRep : public CAct
{
public:
    explicit CActSetRep(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec96a0
    bool Execute() override;                 // LAB_06ec97e0

    FixedString<0x30> m_Label;     // +0x0c s0 (a label, or "Player")
    FixedString<0x30> m_Faction;   // +0x40 s1
    unsigned int m_GroupID;    // +0x74 (ctor 0) pub::Reputation::GetReputationGroup(s1)
    float m_Value;             // +0x78 (ctor 0) f2, or the REP_* name of value 2
};

// Act_SetShipAndLoadout: new(0x68), ctor FUN_06ec98b0, vtable 06fb5da0 (own dtor FUN_06ec98f0,
// the EquipDescVector at +0x54).
class CActSetShipAndLoadout : public CAct
{
public:
    explicit CActSetShipAndLoadout(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9940
    bool Execute() override;                 // LAB_06ec9a70

    FixedString<0x20> m_LoadoutName; // +0x0c with value 1 present: value 0 again (as retail)
    FixedString<0x20> m_ShipName;    // +0x30 s0
    EquipDescVector m_Loadout;   // +0x54 pub::GetLoadout of GetLoadoutID(s1) unless "none"
    unsigned int m_ShipArchID;   // +0x64 (ctor 0) pub::GetShipID(s0) unless "none"
};

// Act_SetVibe: new(0x7c), ctor FUN_06ec9df0, vtable 06fb5db8.
class CActSetVibe : public CAct
{
public:
    explicit CActSetVibe(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec9ea0
    bool Execute() override;                 // LAB_06eca050

    FixedString<0x30> m_LabelA;    // +0x0c s0
    FixedString<0x30> m_LabelB;    // +0x40 s1
    float m_Lo;                // +0x74 (ctor 0) value 2
    float m_Hi;                // +0x78 (ctor 0) value 3, else value 2
};

// Act_SetVibeLbl: new(0x1c), ctor FUN_06eca0a0, vtable 06fb5dc4.
class CActSetVibeLbl : public CAct
{
public:
    explicit CActSetVibeLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06eca130
    bool Execute() override;                 // FUN_06eca2b0

    unsigned int m_LabelA;     // +0x0c ID_String CreateID(s0) (ctor CreateID(null) = 0)
    unsigned int m_LabelB;     // +0x10 ID_String CreateID(s1) (ctor CreateID(null) = 0)
    float m_Lo;                // +0x14 (ctor 0) value 2
    float m_Hi;                // +0x18 (ctor 0) value 3, else value 2
};

// Act_SetVibeLblToShip: new(0x4c), ctor FUN_06eca550, vtable 06fb5dd0.
class CActSetVibeLblToShip : public CAct
{
public:
    explicit CActSetVibeLblToShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06eca610
    bool Execute() override;                 // FUN_06eca7a0

    unsigned int m_FormationID; // +0x0c ID_String CreateID(s0): the +0xec multimap key
    FixedString<0x30> m_Ship;       // +0x10 s1 (label)
    float m_Lo;                 // +0x44 value 2 (not set by the ctor)
    float m_Hi;                 // +0x48 value 3, else value 2 (not set by the ctor)
};

// Act_SetVibeShipToLbl: new(0x4c), ctor FUN_06eca860, vtable 06fb5ddc.
class CActSetVibeShipToLbl : public CAct
{
public:
    explicit CActSetVibeShipToLbl(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06eca920
    bool Execute() override;                 // FUN_06ecaab0

    FixedString<0x30> m_Ship;       // +0x0c s0 (label)
    unsigned int m_FormationID; // +0x40 ID_String CreateID(s1): the +0xec multimap key
    float m_Lo;                 // +0x44 value 2 (not set by the ctor)
    float m_Hi;                 // +0x48 value 3, else value 2 (not set by the ctor)
};

// ---------------------------------------------------------------------------------------
// Spawners: a copy of a mission object record handed to the TU38 creators
// (CMissionObject::SpawnMissionShipGroup / SpawnMissionSolar / SpawnMissionLoot).
// ---------------------------------------------------------------------------------------

// Act_SpawnShip: new(0xac), ctor FUN_06ec62b0, vtable 06fb5b40.
class CActSpawnShip : public CAct
{
public:
    explicit CActSpawnShip(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec63f0
    bool Execute() override;                 // FUN_06ec6580

    FixedString<0x30> m_Name;        // +0x0c s0: [MsnShip] / [MsnFormation] nickname
    FixedString<0x30> m_NewNickname; // +0x40 (ctor "") the first slot's nickname with +0xa6
    Transform m_Placement;      // +0x74 rotation (identity) from the normalized quaternion f5..f8,
                               // +0x98 position f2..f4
    unsigned char m_Position;   // +0xa4 (ctor 0) value 2 present
    unsigned char m_Orientation; // +0xa5 (ctor 0) value 5 present
    unsigned char m_Rename;     // +0xa6 (ctor 0) no writer in the listing
    unsigned int m_ObjList;      // +0xa8 ID_String CreateID(s1): the first slot's init_objectives
};

// CActSpawnShipRel::Mode, the fourth value of the script line.
enum SpawnRelMode
{
    SPAWN_REL_POINT = 0,         // POINT
    SPAWN_REL_DIRECTIONAL = 1,   // DIRECTIONAL
    SPAWN_REL_RELATIVE = 2       // RELATIVE
};

// Act_SpawnShipRel: new(0xe8), ctor FUN_06ec69c0, vtable 06fb5b54.
class CActSpawnShipRel : public CAct
{
public:
    explicit CActSpawnShipRel(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec6aa0
    bool Execute() override;                 // FUN_06ec6c40

    FixedString<0x30> m_Name;        // +0x0c s0: a ship slot or [MsnShip] / [MsnFormation] nickname
    FixedString<0x30> m_RelObj;      // +0x40 s2: label of the reference object
    FixedString<0x30> m_NewNickname; // +0x74 s8 (with +0xdd)
    Transform m_Offset;         // +0xa8 rotation identity (never parsed), +0xcc offset f4..f6
    // +0xd8 s3: "POINT" 0, "DIRECTIONAL" 1, "RELATIVE" 2, else unchanged. Retail's ctor never
    // writes it; the port starts it at -1, a mode FUN_06ecebc0 treats like any other that is not
    // 0..2 (rotation only).
    int m_Mode;
    unsigned char Field_0xdc;  // +0xdc 0 from the ctor (06ec6a68); Parse / Execute never touch it
    unsigned char m_Rename;     // +0xdd (ctor 0) value 8 present
    unsigned int m_ObjList;      // +0xe0 ID_String CreateID(s1)
    float m_Heading;             // +0xe4 (ctor -1.0f) optional f7, degrees about Y (< 0: none)
};

// Act_SpawnSolar / Act_SpawnFormation / Act_SpawnLoot: new(0x74), ctors FUN_06ec6fc0 /
// FUN_06ec7130 / FUN_06ec73f0, vtables 06fb5b80 / 06fb5b8c / 06fb5b98, shared Parse
// FUN_06ec7450.
class CActSpawnSolar : public CAct
{
public:
    explicit CActSpawnSolar(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7450
    bool Execute() override;                 // FUN_06ec7060

    FixedString<0x30> m_Name;         // +0x0c s0: [MsnSolar] nickname
    Transform m_Placement;       // +0x40 rotation (identity) from the normalized quaternion
                                // f4..f7, +0x64 position f1..f3
    unsigned char m_Position;    // +0x70 (ctor 0) value 1 present
    unsigned char m_Orientation; // +0x71 (ctor 0) value 4 present
};

class CActSpawnFormation : public CAct
{
public:
    explicit CActSpawnFormation(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7450
    bool Execute() override;                 // FUN_06ec71d0

    FixedString<0x30> m_Name;         // +0x0c s0: [MsnShip] / [MsnFormation] nickname
    Transform m_Placement;       // +0x40 / +0x64 as Act_SpawnSolar
    unsigned char m_Position;    // +0x70
    unsigned char m_Orientation; // +0x71
};

class CActSpawnLoot : public CAct
{
public:
    explicit CActSpawnLoot(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ec7450
    bool Execute() override;                 // FUN_06ec75d0

    FixedString<0x30> m_Name;         // +0x0c s0: [MsnLoot] nickname
    Transform m_Placement;       // +0x40 / +0x64 as Act_SpawnSolar
    unsigned char m_Position;    // +0x70
    unsigned char m_Orientation; // +0x71
};

// Act_StartDialog: new(0x18), ctor FUN_06ece7f0, vtable 06fb603c.
class CActStartDialog : public CAct
{
public:
    explicit CActStartDialog(CMissionScript* inMission);
    void Parse(INIReader& reader) override; // FUN_06ece860
    bool Execute() override;                 // FUN_06ece8c0

    unsigned int m_DialogID;      // +0x0c ID_String: CreateID(s0), a [Dialog] nickname
    int m_DelaySeconds;           // +0x10 i1 (ctor -1): 1..10 (and -1) arm the delay
    // +0x14 (ctor 0): the next Execute queues the action on the mission timers (+0x1f8) for
    // m_DelaySeconds instead of starting the dialog.
    unsigned char m_DelayPending;
};
