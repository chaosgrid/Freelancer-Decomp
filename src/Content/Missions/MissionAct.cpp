// Parse and Execute of every mission trigger action (Act_*) declared in MissionAct.h.
//
// The code is part of retail TU21's object. Its static ids (06ec4200-06ec4280) continue TU21's
// .data run, so the file has no static-id set of its own; TU21's set is MissionScript.cpp's.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#include "Missions/MissionAct.h"
// The Act_* code is part of retail TU21's object (its static ids at 06ec4200-06ec4280 continue
// TU21's .data run), so it has no static-id set of its own: TU21's set is MissionScript.cpp's
// ContentStaticIds.h copy. The set at 06ed3d90 heads TU22 (BaseDB.cpp).
#include "Core/ContentInternal.h"
#include "Comms/Gcs.h"                // FormatTString64 (FUN_06eec2b0), PickVoiceLine (FUN_06eeb010)
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"         // RelocateShip, CollectFormationMembers, FormFormation (TU53)
#include "Encounters/Formations.h"         // Formation, FindFormation (TU31)
#include "Guides/Guides.h"             // CMetaBehavior (Act_GiveMB)
#include "NPCs/NpcShip.h"            // CContentNpcShip::SetGuideFromDesc (Act_GiveMB)
#include "Missions/MissionDialogs.h"     // StartMissionDialog (FUN_06ef2a10)
#include "Missions/MissionScript.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"   // CRandEncPopulator::Reset (Act_EnableEnc)
#include "RandomMissions/RandomMissionGen.h"
#include "Universe/SystemInfo.h"
#include "common_goods.h"   // AmbientScriptDescription
#include "common_id.h"
#include "common_iface.h"
#include "common_ini.h"
#include "common_misc.h"    // SUBOBJ_ID_NONE
#include "server_pub.h"
#include "server_controller.h"
#include "common_text.h"
#include "bit_cast.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string.h>

namespace
{
    // FUN_06ecdb30 (Parse shared by Act_GCSClamp, Act_LockManeuvers, Act_NagClamp,
    // Act_RandomPop, Act_RpopAttClamp, Act_RpopTLAttacksEnabled).
    unsigned char ParseBoolSlot0(INIReader& reader)
    {
        return reader.GetValueBool(0) ? 1 : 0;
    }
}

// FUN_06ec9530.
float GetRepValueFromName(CMissionScript* /*Script*/, FixedString<0x40> name)
{
    if (_stricmp(name.data, "REP_HOSTILE_MAXIMUM") == 0)
        return -1.0f;
    if (_stricmp(name.data, "REP_HOSTILE_THRESHOLD") == 0)
        return -0.6f;
    if (_stricmp(name.data, "REP_NEUTRAL_HOSTILE") == 0)
        return -0.2f;
    if (_stricmp(name.data, "REP_NEUTRAL") == 0)
        return 0.0f;
    if (_stricmp(name.data, "REP_NEUTRAL_FRIENDLY") == 0)
        return 0.2f;
    if (_stricmp(name.data, "REP_FRIEND_THRESHOLD") == 0)
        return 0.6f;
    if (_stricmp(name.data, "REP_FRIEND_MAXIMUM") == 0)
        return 1.0f;
    return -2.0f;
}

// Inlined in every Act_* ctor (vptr 06fb5a90).
CAct::CAct(CMissionScript* inMission)
    : m_Mission(inMission)
    , m_TriggerID(0)
{
}

// LAB_06ec47c0.
CAct::~CAct()
{
}

// FUN_06ebf700.
void CAct::SetTriggerID(unsigned int id)
{
    m_TriggerID = id;
}

// ---------------------------------------------------------------------------------------
// Act_ActTrig
// ---------------------------------------------------------------------------------------

// FUN_06ec7880 (DAT_06fb572c is the empty string).
CActActTrig::CActActTrig(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// FUN_06ec7900.
void CActActTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// LAB_06ec7920: mission+0x1d0 is a unique-key map (no insert when the key exists);
// FUN_06eb9af0 drains it after the event pass.
bool CActActTrig::Execute()
{
    if (m_Mission != nullptr)
    {
        m_Mission->m_PendingActivations.insert(
            std::map<unsigned int, unsigned int>::value_type(m_TargetTriggerID, m_TriggerID));
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_ChangeState
// ---------------------------------------------------------------------------------------

// FUN_06ec55c0.
CActChangeState::CActChangeState(CMissionScript* inMission)
    : CAct(inMission)
    , m_State(-1)
    , m_MadLibID(1)
{
}

// FUN_06ec55f0. MissionStateFromName is mission vtbl +0x68 (LAB_06eb8260, shared by every
// mission vtable).
void CActChangeState::Parse(INIReader& reader)
{
    m_State = m_Mission->MissionStateFromName(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_MadLibID = (unsigned int)reader.GetValueInt(1);
}

// LAB_06ec5640: mission vtbl +0x74 (LAB_06eb9730).
bool CActChangeState::Execute()
{
    m_Mission->SetDesiredMissionState(m_State, m_MadLibID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DeactTrig
// ---------------------------------------------------------------------------------------

// FUN_06ec79e0: same body as FUN_06ec7880 with vptr 06fb5bb0.
CActDeactTrig::CActDeactTrig(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// FUN_06ec7900 (shared with Act_ActTrig / Cnd_EncLaunched / Act_NagOff).
void CActDeactTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// LAB_06ec7a60: FUN_06eb83e0.
bool CActDeactTrig::Execute()
{
    if (m_Mission != nullptr)
        m_Mission->DeactivateTrigger(&m_TargetTriggerID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GCSClamp
// ---------------------------------------------------------------------------------------

// FUN_06ec8b00.
CActGcsClamp::CActGcsClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
{
}

// FUN_06ecdb30.
void CActGcsClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// LAB_06ec8b30: FUN_06f5cf60 (tail jump to FUN_06eeba10).
bool CActGcsClamp::Execute()
{
    SpacePopSetGcsClampEnabled(m_Clamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RandomPop
// ---------------------------------------------------------------------------------------

// FUN_06ecdb10 (+0x0c is left to Parse).
CActRandomPop::CActRandomPop(CMissionScript* inMission)
    : CAct(inMission)
    , m_Enabled(0)
{
}

// FUN_06ecdb30.
void CActRandomPop::Parse(INIReader& reader)
{
    m_Enabled = ParseBoolSlot0(reader);
}

// LAB_06ecdb50: FUN_06f5a800 (DAT_06fd0e58).
bool CActRandomPop::Execute()
{
    SpacePopSetPopulationEnabled(m_Enabled);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RandomPopSphere
// ---------------------------------------------------------------------------------------

// FUN_06ecdb70 (the fields are left to Parse).
CActRandomPopSphere::CActRandomPopSphere(CMissionScript* inMission)
    : CAct(inMission)
    , m_CenterX(0.0f)
    , m_CenterY(0.0f)
    , m_CenterZ(0.0f)
    , m_Radius(0.0f)
    , m_Mode(RANDOM_POP_SPHERE_ON)
{
}

// LAB_06ecdb90. Any other mode name leaves +0x1c.
void CActRandomPopSphere::Parse(INIReader& reader)
{
    m_CenterX = reader.GetValueFloat(0);
    m_CenterY = reader.GetValueFloat(1);
    m_CenterZ = reader.GetValueFloat(2);
    m_Radius = reader.GetValueFloat(3);
    FixedString<0x40> modeName;
    modeName.length = 0;
    modeName.data[0] = '\0';
    modeName = reader.GetValueString(4);
    if (_stricmp(modeName.data, "on") == 0)
    {
        m_Mode = RANDOM_POP_SPHERE_ON;
        return;
    }
    if (_stricmp(modeName.data, "off") == 0)
        m_Mode = RANDOM_POP_SPHERE_OFF;
}

// LAB_06ecdc80: FUN_06f5aaf0 / FUN_06f5a840.
bool CActRandomPopSphere::Execute()
{
    if (m_Mode == RANDOM_POP_SPHERE_ON)
        SpacePopRemoveExclusionSphere(m_CenterX, m_CenterY, m_CenterZ, m_Radius);
    else if (m_Mode == RANDOM_POP_SPHERE_OFF)
        SpacePopAddExclusionSphere(m_CenterX, m_CenterY, m_CenterZ, m_Radius);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RpopAttClamp
// ---------------------------------------------------------------------------------------

// FUN_06ece780.
CActRpopAttClamp::CActRpopAttClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
{
}

// FUN_06ecdb30.
void CActRpopAttClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// LAB_06ece7a0: DAT_06fd1c78 (SpacePop.cpp).
bool CActRpopAttClamp::Execute()
{
    SpacePopSetAttackClamp(m_Clamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RpopTLAttacksEnabled
// ---------------------------------------------------------------------------------------

// FUN_06ece7b0.
CActRpopTlAttacksEnabled::CActRpopTlAttacksEnabled(CMissionScript* inMission)
    : CAct(inMission)
    , m_Enabled(0)
{
}

// FUN_06ecdb30.
void CActRpopTlAttacksEnabled::Parse(INIReader& reader)
{
    m_Enabled = ParseBoolSlot0(reader);
}

// LAB_06ece7d0: FUN_06f5a820.
bool CActRpopTlAttacksEnabled::Execute()
{
    SpacePopSetEncounterEnabled(m_Enabled);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Save
// ---------------------------------------------------------------------------------------

// FUN_06ec4750.
CActSave::CActSave(CMissionScript* inMission)
    : CAct(inMission)
    , m_SaveTriggerID(0)
    , m_SaveType(1)
{
}

// LAB_06ec47e0.
void CActSave::Parse(INIReader& reader)
{
    m_SaveTriggerID = CreateID(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_SaveType = (unsigned int)reader.GetValueInt(1);
}

// FUN_06ec4820.
bool CActSave::Execute()
{
    m_Mission->m_TriggerSavePending = 1;
    m_Mission->m_SaveTriggerID = m_SaveTriggerID;
    // Retail does this lookup (FUN_06fa7200) and discards the result.
    (void)m_Mission->m_TriggerMap.lower_bound(m_SaveTriggerID);
    FmtStr text;
    text.BeginMadLib(0x762);
    text.EndMadLib();
    pub::Player::DisplayMissionMessage(m_Mission->m_PlayerID, text,
                                       MISSION_MSG_OBJECTIVE, true);
    pub::Save(m_Mission->m_PlayerID, m_SaveType);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetVibeOfferBaseHack
// ---------------------------------------------------------------------------------------

// FUN_06ecab80.
CActSetVibeOfferBaseHack::CActSetVibeOfferBaseHack(CMissionScript* inMission)
    : CAct(inMission)
    , m_BaseID(0)
{
}

// FUN_06ecabc0 (shared with Act_DisableTradelane, Act_DockRequest, Act_PlayNN,
// Act_PlaySoundEffect).
void CActSetVibeOfferBaseHack::Parse(INIReader& reader)
{
    m_BaseID = pub::GetNicknameID(reader.GetValueString(0));
}

// FUN_06ecabe0: the player's reputation towards the base becomes 1.0 (SetAttitude of the
// base's vibe to the player's).
bool CActSetVibeOfferBaseHack::Execute()
{
    if (m_Mission->m_PlayerState == nullptr)
        return true;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    if (m_Mission->m_PlayerState->m_ShipObject == nullptr)
        return true;
    int baseRep = -1;
    int playerRep = -1;
    if (pub::SpaceObj::GetSolarRep(m_BaseID, baseRep) != 0)
        return true;
    if (pub::Player::GetRep(m_Mission->m_PlayerID, playerRep) != 0)
        return true;
    pub::Reputation::SetAttitude(baseRep, playerRep, 1.0f);
    return true;
}

namespace
{
    // Inlined in Act_SetTitle and Act_SetOffer: destroy, inline default construction, then the
    // new mad lib.
    void ResetMadLib(FmtStr& text, unsigned int madLibID)
    {
        text.Destroy();
        text.m_Head = nullptr;
        text.m_MadLibID = 0;
        for (int index = 0; index < FmtStr::KIND_COUNT; ++index)
            text.m_ValueIndex[index] = 0;
        text.BeginMadLib(madLibID);
        text.EndMadLib();
    }
}

// ---------------------------------------------------------------------------------------
// Act_AdjAcct
// ---------------------------------------------------------------------------------------

// FUN_06ec7ec0.
CActAdjAcct::CActAdjAcct(CMissionScript* inMission)
    : CAct(inMission)
    , m_Amount(0)
{
}

// FUN_06ec9ac0 (shared with Act_SetOffer / Act_SetTitle).
void CActAdjAcct::Parse(INIReader& reader)
{
    m_Amount = reader.GetValueInt(0);
}

// FUN_06ec7ef0: FUN_06f49b00 gate, then FUN_06f48030.
bool CActAdjAcct::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) != nullptr)
    {
        unsigned int const playerID = m_Mission->m_PlayerState->m_PlayerID;
        pub::Player::AdjustCash(playerID, m_Amount);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_ForceLand
// ---------------------------------------------------------------------------------------

// FUN_06ec8a30.
CActForceLand::CActForceLand(CMissionScript* inMission)
    : CAct(inMission)
    , m_BaseID(0)
{
}

// LAB_06ec8a60.
void CActForceLand::Parse(INIReader& reader)
{
    FixedString<0x20> name;
    name.length = 0;
    name.data[0] = '\0';
    name = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, name.data);
}

// LAB_06ec8ae0.
bool CActForceLand::Execute()
{
    pub::Player::ForceLand(m_Mission->m_PlayerID, m_BaseID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GiveNNObjs
// ---------------------------------------------------------------------------------------

// FUN_06ecad60.
CActGiveNNObjs::CActGiveNNObjs(CMissionScript* inMission)
    : CAct(inMission)
{
}

// FUN_06ebf6f0.
void CActGiveNNObjs::Parse(INIReader& /*Reader*/)
{
}

// LAB_06ecad80: FUN_06f1b610.
bool CActGiveNNObjs::Execute()
{
    m_Mission->RenumberAllObjectives();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayNN / Act_PlaySoundEffect
// ---------------------------------------------------------------------------------------

// FUN_06ecd340.
CActPlayNN::CActPlayNN(CMissionScript* inMission)
    : CAct(inMission)
    , m_MessageID(0)
{
}

// FUN_06ecabc0.
void CActPlayNN::Parse(INIReader& reader)
{
    m_MessageID = pub::GetNicknameID(reader.GetValueString(0));
}

// LAB_06ecd370.
bool CActPlayNN::Execute()
{
    pub::Player::SendNNMessage(m_Mission->m_PlayerID, m_MessageID);
    return true;
}

// FUN_06ecd390.
CActPlaySoundEffect::CActPlaySoundEffect(CMissionScript* inMission)
    : CAct(inMission)
    , m_SoundID(0)
{
}

// FUN_06ecabc0.
void CActPlaySoundEffect::Parse(INIReader& reader)
{
    m_SoundID = pub::GetNicknameID(reader.GetValueString(0));
}

// LAB_06ecd3c0.
bool CActPlaySoundEffect::Execute()
{
    pub::Audio::PlaySoundEffect(m_Mission->m_PlayerID, m_SoundID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PobjIdle
// ---------------------------------------------------------------------------------------

// FUN_06ecd4f0.
CActPobjIdle::CActPobjIdle(CMissionScript* inMission)
    : CAct(inMission)
{
}

// FUN_06ebf6f0.
void CActPobjIdle::Parse(INIReader& /*Reader*/)
{
}

// LAB_06ecd510. The player ship is not null-checked.
bool CActPobjIdle::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    pub::AI::CDirectiveIdleOp op;
    pub::AI::SubmitDirective(m_Mission->m_PlayerState->m_ShipObject->m_SpaceObjID, &op);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetOffer / Act_SetTitle
// ---------------------------------------------------------------------------------------

// FUN_06ec9300.
CActSetOffer::CActSetOffer(CMissionScript* inMission)
    : CAct(inMission)
    , m_OfferID(0)
{
}

// FUN_06ec9ac0.
void CActSetOffer::Parse(INIReader& reader)
{
    m_OfferID = (unsigned int)reader.GetValueInt(0);
}

// FUN_06ec9330.
bool CActSetOffer::Execute()
{
    ResetMadLib(m_Mission->m_MissionOffer, m_OfferID);
    if (m_Mission->m_MissionOffer.m_MadLibID != 1 && m_Mission->m_MissionOffer.m_MadLibID != 0)
        pub::Player::DisplayMissionMessage(m_Mission->m_PlayerID, m_Mission->m_MissionOffer,
                                           MISSION_MSG_HISTORY, true);
    m_Mission->RenumberAllObjectives();
    return true;
}

// FUN_06ec9a90.
CActSetTitle::CActSetTitle(CMissionScript* inMission)
    : CAct(inMission)
    , m_TitleID(0)
{
}

// FUN_06ec9ac0.
void CActSetTitle::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
}

// FUN_06ec9ae0.
bool CActSetTitle::Execute()
{
    ResetMadLib(m_Mission->m_MissionTitle, m_TitleID);
    m_Mission->RenumberAllObjectives();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RevertCam
// ---------------------------------------------------------------------------------------

// FUN_06ece730.
CActRevertCam::CActRevertCam(CMissionScript* inMission)
    : CAct(inMission)
{
}

// FUN_06ebf6f0.
void CActRevertCam::Parse(INIReader& /*Reader*/)
{
}

// FUN_06ece750 (RevertStaticCam = FUN_06eb8d10).
bool CActRevertCam::Execute()
{
    if (pub::Player::RevertCamera(m_Mission->m_PlayerID) == 0)
        m_Mission->RevertStaticCam();
    return true;
}

namespace
{
    // FUN_06f481e0 (thiscall on the player state).
    unsigned int GetPlayerShipSpaceObjID(CContentPlayerState* player)
    {
        if (player->m_ShipObject == nullptr)
            return 0;
        return player->m_ShipObject->m_SpaceObjID;
    }

}

// ---------------------------------------------------------------------------------------
// Act_DebugMsg
// ---------------------------------------------------------------------------------------

// FUN_06ec7a80.
CActDebugMsg::CActDebugMsg(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Text.length = 0;
    m_Text.data[0] = '\0';
    m_Text = "";
}

// LAB_06ec7af0.
void CActDebugMsg::Parse(INIReader& reader)
{
    m_Text = reader.GetValueString(0);
}

// LAB_06ea1460: the text is never shown.
bool CActDebugMsg::Execute()
{
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableEnc / Act_EnableEnc
// ---------------------------------------------------------------------------------------

// FUN_06ec8370.
CActDisableEnc::CActDisableEnc(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Encounter.length = 0;
    m_Encounter.data[0] = '\0';
    m_Encounter = "";
}

// FUN_06ec83e0.
void CActDisableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// LAB_06ec8440: every matching [MsnRandEnc] of the mission (list +0x98); the whole list is
// walked.
bool CActDisableEnc::Execute()
{
    std::list<MissionRandEnc>::iterator it = m_Mission->m_RandEncs.begin();
    for (; it != m_Mission->m_RandEncs.end(); ++it)
    {
        if (strcmp(it->nickname.data, m_Encounter.data) == 0)
            it->enabled = 0;
    }
    return true;
}

// FUN_06ec85b0: same body as FUN_06ec8370.
CActEnableEnc::CActEnableEnc(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Encounter.length = 0;
    m_Encounter.data[0] = '\0';
    m_Encounter = "";
}

// FUN_06ec83e0.
void CActEnableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// LAB_06ec8620. Reset is Populator vtbl +0x14.
bool CActEnableEnc::Execute()
{
    std::list<MissionRandEnc>::iterator it = m_Mission->m_RandEncs.begin();
    for (; it != m_Mission->m_RandEncs.end(); ++it)
    {
        if (strcmp(it->nickname.data, m_Encounter.data) == 0)
        {
            it->populator->Reset(it->params);
            it->enabled = 1;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableTradelane / Act_DockRequest
// ---------------------------------------------------------------------------------------

// FUN_06ec84c0.
CActDisableTradelane::CActDisableTradelane(CMissionScript* inMission)
    : CAct(inMission)
    , m_RingID(0)
{
}

// FUN_06ecabc0.
void CActDisableTradelane::Parse(INIReader& reader)
{
    m_RingID = pub::GetNicknameID(reader.GetValueString(0));
}

// LAB_06ec84f0.
bool CActDisableTradelane::Execute()
{
    pub::SpaceObj::DrainShields(m_RingID);
    return true;
}

// FUN_06ec8500.
CActDockRequest::CActDockRequest(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetID(0)
    , Field_0x10{0}
{
}

// FUN_06ecabc0.
void CActDockRequest::Parse(INIReader& reader)
{
    m_TargetID = pub::GetNicknameID(reader.GetValueString(0));
}

// LAB_06ec8570: the first player state (FUN_06f49c30); the ship is not null-checked.
bool CActDockRequest::Execute()
{
    CContentPlayerState* const player = GetFirstContentPlayerState();
    if (player == nullptr)
        return false;
    unsigned int const shipID = player->m_ShipObject->m_SpaceObjID;
    pub::SpaceObj::DockRequest(shipID, m_TargetID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_EnableManeuver / Act_LockManeuvers
// ---------------------------------------------------------------------------------------

// FUN_06ec86a0.
CActEnableManeuver::CActEnableManeuver(CMissionScript* inMission)
    : CAct(inMission)
    , m_ManeuverID(-1)
    , m_Enable(1)
{
}

// LAB_06ec86d0.
void CActEnableManeuver::Parse(INIReader& reader)
{
    m_ManeuverID = BehaviorTypes::GetBehaviorID(reader.GetValueString(0));
    m_Enable = reader.GetValueBool(1) ? 1 : 0;
}

// LAB_06ec8710. The player state is not null-checked.
bool CActEnableManeuver::Execute()
{
    return pub::AI::EnableManeuver(GetPlayerShipSpaceObjID(m_Mission->m_PlayerState), m_ManeuverID,
                                    m_Enable != 0);
}

// FUN_06ec5f70.
CActLockManeuvers::CActLockManeuvers(CMissionScript* inMission)
    : CAct(inMission)
    , m_Lock(0)
{
}

// FUN_06ecdb30.
void CActLockManeuvers::Parse(INIReader& reader)
{
    m_Lock = ParseBoolSlot0(reader);
}

// LAB_06ec5fa0. The player state is not null-checked.
bool CActLockManeuvers::Execute()
{
    return pub::AI::LockManeuvers(GetPlayerShipSpaceObjID(m_Mission->m_PlayerState), m_Lock != 0);
}

// ---------------------------------------------------------------------------------------
// Act_HostileClamp / Act_NagClamp / Act_PlayerEnemyClamp
// ---------------------------------------------------------------------------------------

// FUN_06ecaf90.
CActHostileClamp::CActHostileClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(1)
{
}

// FUN_06ecafc0.
void CActHostileClamp::Parse(INIReader& reader)
{
    m_Clamp = reader.GetValueBool(0) ? 0 : 1;
}

// LAB_06ecafe0: FUN_06f5a7b0.
bool CActHostileClamp::Execute()
{
    SpacePopSetHostileClamp(m_Clamp);
    return true;
}

// FUN_06ecb3f0.
CActNagClamp::CActNagClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
    , Field_0x0d(1)
    , Field_0x0e(1)
{
}

// FUN_06ecdb30.
void CActNagClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// FUN_06ecb420 (SetCommMuted = FUN_06f33fd0).
bool CActNagClamp::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_Mission->m_NpcObjects.begin();
    for (; it != m_Mission->m_NpcObjects.end(); ++it)
        it->second->SetCommMuted(m_Clamp != 0);
    m_Mission->m_NagClamp = m_Clamp;
    return true;
}

// FUN_06eccb30.
CActPlayerEnemyClamp::CActPlayerEnemyClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_MinClamp(2)
    , m_MaxClamp(2)
{
}

// LAB_06eccb60.
void CActPlayerEnemyClamp::Parse(INIReader& reader)
{
    m_MinClamp = reader.GetValueInt(0);
    m_MaxClamp = reader.GetValueInt(1);
}

// FUN_06eccb90: FUN_06f49b00 gate.
bool CActPlayerEnemyClamp::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    if ((GetPlayerShipSpaceObjID(m_Mission->m_PlayerState) & ID_VALUE_MASK) == 0)
        return true;
    pub::AI::SetPlayerEnemyClamp(m_Mission->m_PlayerState->m_ShipObject->m_SpaceObjID, m_MinClamp,
                                    m_MaxClamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_MovePlayer / Act_RemoveRTC
// ---------------------------------------------------------------------------------------

// FUN_06ecb350 (the fields are left to Parse).
CActMovePlayer::CActMovePlayer(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_RadiusSq(0.0f)
{
}

// LAB_06ecb370: f3 is read twice.
void CActMovePlayer::Parse(INIReader& reader)
{
    m_Position.x = reader.GetValueFloat(0);
    m_Position.y = reader.GetValueFloat(1);
    m_Position.z = reader.GetValueFloat(2);
    float const radius = reader.GetValueFloat(3);
    m_RadiusSq = reader.GetValueFloat(3) * radius;
}

// LAB_06ecb3d0: FUN_06ebb540.
bool CActMovePlayer::Execute()
{
    m_Mission->MovePlayer(&m_Position, m_RadiusSq);
    return true;
}

// FUN_06ece170.
CActRemoveRTC::CActRemoveRTC(CMissionScript* inMission)
    : CAct(inMission)
{
    m_RTCFile.length = 0;
    m_RTCFile.data[0] = '\0';
    m_RTCFile = "";
}

// FUN_06ec1be0.
void CActRemoveRTC::Parse(INIReader& reader)
{
    m_RTCFile = reader.GetValueString(0);
}

// LAB_06ece1e0: FUN_06eba430.
bool CActRemoveRTC::Execute()
{
    m_Mission->RemoveRTC(&m_RTCFile);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetNNHidden / Act_SetNNObj / Act_SetNNState / Act_NNIds
// ---------------------------------------------------------------------------------------

// FUN_06ec8f20.
CActSetNNHidden::CActSetNNHidden(CMissionScript* inMission)
    : CAct(inMission)
    , m_Visible(0)
    , m_ObjectiveID(0)
{
    m_ObjectiveID = CreateID("");
}

// LAB_06ec8fa0.
void CActSetNNHidden::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    m_Visible = reader.GetValueBool(1) ? 0 : 1;
}

// FUN_06ec8fe0 ("all" = DAT_06fb5ca0). HideAllObjectives = FUN_06f1b480, m_NNPath.Reset =
// FUN_06f1c990 on mission +0x21c, SetObjectiveVisible = FUN_06f1b260.
bool CActSetNNHidden::Execute()
{
    if (m_ObjectiveID == CreateID("all"))
    {
        m_Mission->HideAllObjectives();
        return true;
    }
    m_Mission->m_NNPath.Reset();
    return m_Mission->SetObjectiveVisible(&m_ObjectiveID, m_Visible != 0);
}

// FUN_06ec9030.
CActSetNNObj::CActSetNNObj(CMissionScript* inMission)
    : CAct(inMission)
    , m_ObjectiveID(0)
    , m_State(0x3a)
{
    m_ObjectiveID = CreateID("");
}

// LAB_06ec90b0: three independent tests, not an else chain.
void CActSetNNObj::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "HISTORY") == 0)
        m_State = NN_OBJ_STATE_HISTORY;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE") == 0)
        m_State = NN_OBJ_STATE_OBJECTIVE;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE_HISTORY") == 0)
        m_State = NN_OBJ_STATE_OBJECTIVE_HISTORY;
}

// FUN_06ec9150 (SetObjectiveState = FUN_06f1b310, RenumberAllObjectives = FUN_06f1b610).
bool CActSetNNObj::Execute()
{
    m_Mission->m_NNPath.Reset();
    m_Mission->HideAllObjectives();
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
    m_Mission->SetObjectiveVisible(&m_ObjectiveID, true);
    m_Mission->RenumberAllObjectives();
    return true;
}

// FUN_06ec91a0.
CActSetNNState::CActSetNNState(CMissionScript* inMission)
    : CAct(inMission)
    , m_ObjectiveID(0)
    , m_State(NN_OBJECTIVE_INACTIVE)
{
    m_ObjectiveID = CreateID("");
}

// FUN_06ec9220. Slot 1 is not tested for presence.
void CActSetNNState::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    if (_stricmp("ACTIVE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_ACTIVE;
        return;
    }
    if (_stricmp("INACTIVE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_INACTIVE;
        return;
    }
    if (_stricmp("COMPLETE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_COMPLETE;
        return;
    }
    if (_stricmp("FAILED", reader.GetValueString(1)) == 0)
        m_State = NN_OBJECTIVE_FAILED;
}

// LAB_06ec92e0.
bool CActSetNNState::Execute()
{
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
    return true;
}

// FUN_06ecc720.
CActNNIDs::CActNNIDs(CMissionScript* inMission)
    : CAct(inMission)
    , m_TextID(1)
    , m_MessageType(MISSION_MSG_OBJECTIVE_HISTORY)
{
}

// FUN_06ecc750.
void CActNNIDs::Parse(INIReader& reader)
{
    m_TextID = reader.GetValueInt(0);
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE") == 0)
    {
        m_MessageType = MISSION_MSG_OBJECTIVE;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "HISTORY") == 0)
    {
        m_MessageType = MISSION_MSG_HISTORY;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE_HISTORY") == 0)
        m_MessageType = MISSION_MSG_OBJECTIVE_HISTORY;
}

// FUN_06ecc7f0.
bool CActNNIDs::Execute()
{
    FmtStr text;
    text.BeginMadLib((unsigned int)m_TextID);
    text.EndMadLib();
    pub::Player::DisplayMissionMessage(m_Mission->m_PlayerID, text,
                                       (MissionMessageType)m_MessageType, true);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayMusic
// ---------------------------------------------------------------------------------------

// FUN_06ecd120.
CActPlayMusic::CActPlayMusic(CMissionScript* inMission)
    : CAct(inMission)
    , m_Cancel(0)
{
    m_Music.spaceMusic = 0;
    m_Music.dangerMusic = 0;
    m_Music.battleMusic = 0;
    m_Music.overrideMusic = 0;
    m_Music.playOnce = 0;
    float const noFade = -1.0f;
    m_Music.fadeBits = BitCast<unsigned int>(noFade);
}

// LAB_06ecd160: slots 0..3 are the track ids, 4 the fade, 5 the bool at +0x1c.
void CActPlayMusic::Parse(INIReader& reader)
{
    if (reader.IsValueEmpty(0) || _stricmp(reader.GetValueString(0), "no_params") == 0)
    {
        m_Cancel = 1;
        return;
    }
    unsigned int* const ids[4] = {&m_Music.spaceMusic, &m_Music.dangerMusic, &m_Music.battleMusic, &m_Music.overrideMusic};
    for (unsigned int slot = 0; slot < 4; ++slot)
    {
        if (!reader.IsValueEmpty(slot) && _stricmp(reader.GetValueString(slot), "none") != 0)
            *ids[slot] = pub::GetNicknameID(reader.GetValueString(slot));
    }
    if (!reader.IsValueEmpty(4) && _stricmp(reader.GetValueString(4), "none") != 0)
    {
        float const fade = reader.GetValueFloat(4);
        m_Music.fadeBits = BitCast<unsigned int>(fade);
    }
    if (!reader.IsValueEmpty(5) && _stricmp(reader.GetValueString(5), "none") != 0)
        m_Music.playOnce = reader.GetValueBool(5) ? 1 : 0;
}

// LAB_06ecd310.
bool CActPlayMusic::Execute()
{
    if (m_Cancel != 0)
    {
        pub::Audio::CancelMusic(m_Mission->m_PlayerID);
        return true;
    }
    pub::Audio::SetMusic(m_Mission->m_PlayerID, m_Music);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayerCanDock / Act_PlayerCanTradelane
// ---------------------------------------------------------------------------------------

// FUN_06ecc8b0 (+0x0c left unset).
CActPlayerCanDock::CActPlayerCanDock(CMissionScript* inMission)
    : CAct(inMission)
    , m_CanDock(0)
{
}

// LAB_06ecc910.
void CActPlayerCanDock::Parse(INIReader& reader)
{
    m_CanDock = reader.GetValueBool(0) ? 1 : 0;
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); ++slot)
        m_Exceptions.push_back(pub::GetNicknameID(reader.GetValueString(slot)));
}

// FUN_06eccb00: FUN_06f49b00 gate, then FUN_06f47ba0.
bool CActPlayerCanDock::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) != nullptr)
        m_Mission->m_PlayerState->SetDockAccess(m_CanDock, &m_Exceptions);
    return true;
}

// FUN_06eccbe0.
CActPlayerCanTradelane::CActPlayerCanTradelane(CMissionScript* inMission)
    : CAct(inMission)
    , m_CanTradelane(1)
{
}

// LAB_06eccc50. Retail also calls is_value_empty(i + 1) and drops the result.
void CActPlayerCanTradelane::Parse(INIReader& reader)
{
    m_CanTradelane = reader.GetValueBool(0) ? 1 : 0;
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); slot += 2)
    {
        TlrException pair;
        pair.firstRingID = pub::GetNicknameID(reader.GetValueString(slot));
        pair.secondRingID = pub::GetNicknameID(reader.GetValueString(slot + 1));
        m_Exceptions.push_back(pair);
    }
}

// FUN_06ecce90: FUN_06f49b00 gate, then FUN_06f47d60.
bool CActPlayerCanTradelane::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) != nullptr)
        m_Mission->m_PlayerState->SetTradelaneAccess(m_CanTradelane, &m_Exceptions);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableFriendlyFire
// ---------------------------------------------------------------------------------------

// FUN_06ec8080.
CActDisableFriendlyFire::CActDisableFriendlyFire(CMissionScript* inMission)
    : CAct(inMission)
{
}

// LAB_06ec81a0.
void CActDisableFriendlyFire::Parse(INIReader& reader)
{
    for (unsigned int slot = 0; !reader.IsValueEmpty(slot); ++slot)
    {
        FixedString<0x30> label;
        label = reader.GetValueString(slot);
        m_Labels.push_back(label);
    }
}

// LAB_06ec8270 (mission +0x2fc).
bool CActDisableFriendlyFire::Execute()
{
    std::list<FixedString<0x30>>::iterator it = m_Labels.begin();
    for (; it != m_Labels.end(); ++it)
    {
        bool listed = false;
        std::list<FixedString<0x30>>::iterator known = m_Mission->m_FriendlyFireOffLabels.begin();
        for (; known != m_Mission->m_FriendlyFireOffLabels.end(); ++known)
        {
            if (strcmp(known->data, it->data) == 0)
            {
                listed = true;
                break;
            }
        }
        if (!listed)
            m_Mission->m_FriendlyFireOffLabels.push_back(*it);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetInitialPlayerPos
// ---------------------------------------------------------------------------------------

// FUN_06ecd990.
CActSetInitialPlayerPos::CActSetInitialPlayerPos(CMissionScript* inMission)
    : CAct(inMission)
    , m_Orientation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f)
    , m_Position{0.0f, 0.0f, 0.0f}
{
}

// LAB_06ecd9e0. The math engine is DAT_06fcf014 (created on first use, FUN_06fa8fa0);
// QuaternionToMatrix is vtbl +0x54.
void CActSetInitialPlayerPos::Parse(INIReader& reader)
{
    m_Position.z = reader.GetValueFloat(2);
    m_Position.y = reader.GetValueFloat(1);
    m_Position.x = reader.GetValueFloat(0);
    Quaternion rotation;
    rotation.z = reader.GetValueFloat(6);
    rotation.y = reader.GetValueFloat(5);
    rotation.x = reader.GetValueFloat(4);
    rotation.w = reader.GetValueFloat(3);
    Matrix result;
    ContentMathEngine()->QuaternionToMatrix(result, rotation);
    m_Orientation = result;
}

// FUN_06ecdad0.
bool CActSetInitialPlayerPos::Execute()
{
    if (pub::Player::SetInitialPos(m_Mission->m_PlayerID, m_Position) == 0)
        pub::Player::SetInitialOrnt(m_Mission->m_PlayerID, m_Orientation);
    return true;
}

// =======================================================================================
// Nag objects (mission +0x204) and Act_NagGreet / Act_NagDistLeaving / Act_NagDistTowards /
// Act_NagOff
// =======================================================================================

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
}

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
    line.length = 0;
    line.data[0] = '\0';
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

// FUN_06ecf310: the player's ship (parms+4) greeted by a speaker of the player's system.
bool CMissionNagGreet::HandleMessage(pub::Controller::Message /*MessageId*/, void const* messageParms)
{
    unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
    CSystemInfo* const system = FindSystemInfo(&m_SystemID);
    CContentPlayerState* const state = FindContentPlayerState(m_PlayerID);
    if ((m_SpeakerID & ID_VALUE_MASK) == 0 || system == nullptr || state == nullptr)
        return true;
    if (state->GetShipID() != parms[1])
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
}

// LAB_06ecf5d0. True on every path but message 0xb, which returns CountDown's result.
bool CMissionNagDist::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    using pub::Controller::Message;
    unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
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
        // The speaker's (or an anonymous) comm of the last line finished (parms +0x10 == 0)
        // spends a nag.
        if (m_SpeakerID != parms[2] && (parms[2] & ID_VALUE_MASK) != 0)
            return true;
        if (m_LineID != parms[3])
            return true;
        if (parms[4] != 0)
            return true;
        return CountDown();
    }
    if (messageID == Message::TIMER_EXPIRED)
    {
        // The nag timer. Nag when the player came less than Threshold closer since the last
        // check and is still farther than Distance (unordered disarms); otherwise disarm.
        if (m_Armed == 0)
            return true;
        if (parms[0] != m_TimerID)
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
        // The player's ship (parms+0) jumped through the gate target.
        unsigned int type = 0;
        if (pub::SpaceObj::GetType(m_TargetID, type) != 0)
            return true;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return true;
        if (m_TargetID != parms[1])
            return true;
        if (state->GetShipID() != parms[0])
            return true;
        m_Done = 1;
        return true;
    }
    if (messageID == Message::TRADELANE_ENTER)
    {
        // The player's ship entered the trade lane target.
        if (m_TargetID != parms[1])
            return true;
        if (state->GetShipID() != parms[0])
            return true;
        m_Done = 1;
        return true;
    }
    if (messageID != Message::Msg0x27)
        return true;

    // The player's ship docks with the target (a docking-ring base: its docking target is
    // parms+4; a base (0x20): the target is parms+8).
    unsigned int const docker = parms[0];
    if (docker != state->GetShipID())
        return true;
    if ((docker & ID_VALUE_MASK) == 0)
        return true;
    unsigned int type = 0;
    if (pub::SpaceObj::GetType(m_TargetID, type) != 0)
        return true;
    unsigned int dockTarget = 0;
    pub::SpaceObj::GetDockingTarget(m_TargetID, dockTarget);
    if ((type & OBJ_STATION) != 0 && (parms[1] & ID_VALUE_MASK) != 0 && dockTarget == parms[1])
    {
        m_Done = 1;
        return true;
    }
    if ((type & OBJ_DOCKING_RING) != 0 && m_TargetID == parms[2])
        m_Done = 1;
    return true;
}

// FUN_06ecef10.
void CMissionScript::DispatchNagMessage(pub::Controller::Message messageID,
                                        void const* messageParms)
{
    unsigned int const* parms = static_cast<unsigned int const*>(messageParms);
    std::map<unsigned int, CMissionNag*>& nags = this->m_Nags;
    // System enter moves the player's nags to the new system.
    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        std::map<unsigned int, CMissionNag*>::iterator it = nags.begin();
        for (; it != nags.end(); ++it)
        {
            if (it->second->m_PlayerID == parms[2])
                it->second->m_SystemID = parms[0];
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
    m_Speaker.length = 0;
    m_Speaker.data[0] = '\0';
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
    m_Speaker.length = 0;
    m_Speaker.data[0] = '\0';
    m_Target.length = 0;
    m_Target.data[0] = '\0';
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
    m_Speaker.length = 0;
    m_Speaker.data[0] = '\0';
    m_Target.length = 0;
    m_Target.data[0] = '\0';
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

// =======================================================================================
// Objects, formations and scripts
// =======================================================================================

namespace
{
    // The inline TString construction of the Act ctors that assign DAT_06fb572c (""): {0, ""}.
    template <unsigned n>
    void ClearTString(FixedString<n>& text)
    {
        text.length = 0;
        text.data[0] = '\0';
    }
}

// ---------------------------------------------------------------------------------------
// Act_AdjHealth
// ---------------------------------------------------------------------------------------

// FUN_06ec4e50.
CActAdjHealth::CActAdjHealth(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Delta(0.0f)
{
}

// LAB_06ec4ec0.
void CActAdjHealth::Parse(INIReader& reader)
{
    m_FormationID = CreateID(reader.GetValueString(0));
    m_Delta = reader.GetValueFloat(1);
}

// FUN_06ec4f00: the upper bound is re-read each pass; the clamp lets NaN through. Retail also
// calls FUN_06f15c70 (the member's mission name) into a local nothing reads; it has no side
// effect, so the port omits it.
bool CActAdjHealth::Execute()
{
    std::map<unsigned int, float> healths;
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->m_LabelObjects.upper_bound(m_FormationID))
    {
        float health = 0.0f;
        pub::SpaceObj::GetRelativeHealth(member->second, health);
        health = health + m_Delta;
        if (health < 0.0f)
            health = 0.0f;
        else if (health > 1.0f)
            health = 1.0f;
        healths.insert(std::map<unsigned int, float>::value_type(member->second, health));
        ++member;
    }
    std::map<unsigned int, float>::iterator it = healths.begin();
    for (; it != healths.end(); ++it)
        pub::SpaceObj::SetRelativeHealth(it->first, it->second);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_CallThorn
// ---------------------------------------------------------------------------------------

// FUN_06ec51f0.
CActCallThorn::CActCallThorn(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Mode(0)
{
    ClearTString(m_Target);
    m_Target = "";
    ClearTString(m_Script);
    m_Script = "";
}

// LAB_06ec52e0. The position is read as integers, in the order 3, 2, 1.
void CActCallThorn::Parse(INIReader& reader)
{
    m_Script = reader.GetValueString(0);
    if (reader.IsValueEmpty(2))
    {
        if (reader.IsValueEmpty(1))
            m_Target = "Player";
        else
            m_Target = reader.GetValueString(1);
        m_Mode = 1;
        return;
    }
    m_Target = "Player";
    float const z = (float)reader.GetValueInt(3);
    float const y = (float)reader.GetValueInt(2);
    float const x = (float)reader.GetValueInt(1);
    m_Position = {x, y, z};
    m_Mode = 2;
}

// LAB_06ec54b0: with a live player the cutscene also makes the ship invincible and mutes the
// nags, the NPCs and GCS.
bool CActCallThorn::Execute()
{
    unsigned int const targetID = m_Mission->GetLabelObjectID(&m_Target);
    if ((targetID & ID_VALUE_MASK) == 0)
        return false;
    int const scriptMode = m_Mode;
    pub::SpaceObj::RequestSpaceScript(targetID, m_Position, scriptMode, m_Mission->m_PlayerID,
                                      m_Script.data);
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    m_Mission->m_CutsceneActive = 1;
    unsigned int const shipID = m_Mission->m_PlayerState->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0)
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->m_NagClamp = 1;
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_Mission->m_NpcObjects.begin();
    for (; it != m_Mission->m_NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(1);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Cloak
// ---------------------------------------------------------------------------------------

// FUN_06ec5660.
CActCloak::CActCloak(CMissionScript* inMission)
    : CAct(inMission)
    , m_Cloak(0)
{
    ClearTString(m_Formation);
}

// FUN_06ec5690.
void CActCloak::Parse(INIReader& reader)
{
    m_Formation = reader.GetValueString(0);
    m_Cloak = reader.GetValueBool(1) ? 1 : 0;
}

// LAB_06ec5700: the member's mission name (FUN_06f15c70) is tracked in the mission's +0x158
// list (first match wins).
bool CActCloak::Execute()
{
    unsigned int const key = CreateID(m_Formation.data);
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(key);
    while (member != m_Mission->m_LabelObjects.upper_bound(key))
    {
        FixedString<0x30> const name = m_Mission->GetMissionObjectName(&member->second);
        std::list<FixedString<0x30>>::iterator listed = m_Mission->m_DecloakedNames.begin();
        bool listedFlag = false;
        while (listed != m_Mission->m_DecloakedNames.end())
        {
            if (strcmp(listed->data, name.data) == 0)
            {
                listedFlag = true;
                break;
            }
            ++listed;
        }
        if (m_Cloak != 0)
        {
            if (listedFlag)
                m_Mission->m_DecloakedNames.erase(listed);
        }
        else if (!listedFlag)
        {
            m_Mission->m_DecloakedNames.push_back(name);
        }

        pub::SpaceObj::EQInfo info;
        memset(&info, 0, sizeof(info));
        info.type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        info.equipID = m_Cloak;
        pub::SpaceObj::ActivateEquipment(member->second, &info);
        ++member;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_LockDock
// ---------------------------------------------------------------------------------------

// FUN_06ec5cb0. Retail does not write +0x74 (see the header).
CActLockDock::CActLockDock(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(-1)
{
    ClearTString(m_Target);
    ClearTString(m_Gate);
    m_Target = "";
    m_Gate = "";
}

// LAB_06ec5d60.
void CActLockDock::Parse(INIReader& reader)
{
    m_Target = reader.GetValueString(0);
    m_Gate = reader.GetValueString(1);
    if (_stricmp(reader.GetValueString(2), "lock") == 0)
    {
        m_Mode = LOCK_DOCK_LOCK;
        return;
    }
    if (_stricmp(reader.GetValueString(2), "unlock") == 0)
        m_Mode = LOCK_DOCK_UNLOCK;
}

// LAB_06ec5e60. Register = FUN_06f6d400, Unregister = FUN_06f6d5d0, NPC lock / unlock =
// FUN_06f6d1c0 / FUN_06f6d220. Even "Everyone" locks for the mission player only.
bool CActLockDock::Execute()
{
    unsigned int const gateID = pub::GetNicknameID(m_Gate.data);
    unsigned int const noPlayer = 0; // DAT_06fb4654
    if (strcmp(m_Target.data, "Player") == 0)
    {
        unsigned int const playerID = m_Mission->m_PlayerID;
        if (m_Mode == LOCK_DOCK_LOCK)
        {
            RegisterContentGateLock(playerID, gateID);
            return true;
        }
        if (m_Mode == LOCK_DOCK_UNLOCK)
        {
            UnregisterContentGateLock(&playerID, &gateID);
            UnregisterContentGateLock(&noPlayer, &gateID);
        }
        return true;
    }
    if (strcmp(m_Target.data, "Everyone") != 0)
        return true;

    unsigned int const playerID = m_Mission->m_PlayerID;
    if (m_Mode == LOCK_DOCK_LOCK)
    {
        RegisterContentGateLock(playerID, gateID);
        RegisterContentNpcGateLock(&gateID);
        return true;
    }
    if (m_Mode == LOCK_DOCK_UNLOCK)
    {
        RemoveContentNpcGateLock(&gateID);
        UnregisterContentGateLock(&playerID, &gateID);
        UnregisterContentGateLock(&noPlayer, &gateID);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Destroy
// ---------------------------------------------------------------------------------------

// FUN_06ec7f20.
CActDestroy::CActDestroy(CMissionScript* inMission)
    : CAct(inMission)
    , m_DestroyMode(DESTROY_FUSE)
{
    ClearTString(m_Label);
    m_Label = "";
}

// LAB_06ec7f90.
void CActDestroy::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "EXPLODE") == 0)
    {
        m_DestroyMode = DESTROY_FUSE;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "SILENT") == 0)
        m_DestroyMode = DESTROY_VANISH;
}

// FUN_06ec8050 (GetLabelObjectID = FUN_06f15b90).
bool CActDestroy::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) != 0)
        pub::SpaceObj::Destroy(objectID, (DestroyType)m_DestroyMode);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_LightFuse
// ---------------------------------------------------------------------------------------

// FUN_06ec58a0.
CActLightFuse::CActLightFuse(CMissionScript* inMission)
    : CAct(inMission)
    , m_Delay(0.0f)
{
    ClearTString(m_Label);
    m_Label = "";
    ClearTString(m_Fuse);
    m_Fuse = "";
}

// FUN_06ec5960.
void CActLightFuse::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Fuse = reader.GetValueString(1);
    if (!reader.IsValueEmpty(2))
        m_Delay = reader.GetValueFloat(2);
}

// LAB_06ec5a40.
bool CActLightFuse::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    pub::SpaceObj::LightFuse(objectID, m_Fuse.data, m_Delay);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_AddAmbient / Act_RemoveAmbient
// ---------------------------------------------------------------------------------------

// FUN_06ec7b50.
CActAddAmbient::CActAddAmbient(CMissionScript* inMission)
    : CAct(inMission)
    , m_Handle(-1)
    , m_RoomID(0)
    , m_BaseID(0)
{
    ClearTString(m_Path);
}

// LAB_06ec7b90.
void CActAddAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, reader.GetValueString(2));
    m_RoomID = pub::GF::FindLocation(m_BaseID, reader.GetValueString(1));
}

// LAB_06ec7c30: the 0x90 bytes at +0x0c are appended to mission +0x310.
bool CActAddAmbient::Execute()
{
    AmbientScriptDescription desc;
    desc.roomID = m_RoomID;
    desc.scriptID = 1;
    desc.flags = 0;
    desc.name = m_Path.data;
    desc.filter = m_Mission->m_PlayerID;
    m_Handle = (int)pub::GF::AmbientScriptCreate(desc);
    MissionAmbientScene scene;
    scene.path = m_Path;
    scene.handle = m_Handle;
    scene.roomID = m_RoomID;
    scene.baseID = m_BaseID;
    m_Mission->m_AmbientScenes.push_back(scene);
    return true;
}

// FUN_06ece1f0.
CActRemoveAmbient::CActRemoveAmbient(CMissionScript* inMission)
    : CAct(inMission)
{
    ClearTString(m_Path);
}

// FUN_06ec1be0 (shared with Cnd_RTCDone / Act_RemoveRTC).
void CActRemoveAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
}

// FUN_06ece220: only the first matching scene of +0x310.
bool CActRemoveAmbient::Execute()
{
    std::list<MissionAmbientScene>::iterator it = m_Mission->m_AmbientScenes.begin();
    for (; it != m_Mission->m_AmbientScenes.end(); ++it)
    {
        if (_stricmp(it->path.data, m_Path.data) != 0)
            continue;
        unsigned long sceneHandle = (unsigned long)it->handle;
        pub::GF::AmbientScriptDestroy(&sceneHandle);
        m_Mission->m_AmbientScenes.erase(it);
        return true;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_AddRTC
// ---------------------------------------------------------------------------------------

// FUN_06ec7cd0.
CActAddRTC::CActAddRTC(CMissionScript* inMission)
    : CAct(inMission)
    , m_Repeatable(0)
{
    ClearTString(m_Path);
    m_Path = "";
}

// LAB_06ec7d40.
void CActAddRTC::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1) && _stricmp(reader.GetValueString(1), "repeatable") == 0)
        m_Repeatable = 1;
}

// LAB_06ec7de0: FUN_06eb8a20 starts the record, which is then appended to mission +0x2f0.
bool CActAddRTC::Execute()
{
    MissionRTC record;
    record.pathLength = m_Path.length;
    memcpy(record.path, m_Path.data, m_Path.length + 1);
    record.repeatable = m_Repeatable;
    m_Mission->StartRTCScript(&record);
    m_Mission->m_RTCScripts.push_back(record);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PilotParams
// ---------------------------------------------------------------------------------------

namespace
{
    // DAT_06fce300: 10 {name, value} pairs (0x50 bytes), null names skipped.
    struct FleeModeName
    {
        char const* name;
        int value;
    };
    FleeModeName const g_FleeModeNames[10] = {
        {"no_flee", 0}, {"normal_flee", 1}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0},
        {nullptr, 0}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0},
    };
}

// FUN_06ecd3e0 (+0x0c not set).
CActPilotParams::CActPilotParams(CMissionScript* inMission)
    : CAct(inMission)
    , m_FleeMode(0)
{
    ClearTString(m_Label);
}

// FUN_06ecd410: a miss leaves +0x0c.
void CActPilotParams::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    char const* const mode = reader.GetValueString(1);
    for (int index = 0; index < 10; ++index)
    {
        if (g_FleeModeNames[index].name == nullptr)
            continue;
        if (_stricmp(mode, g_FleeModeNames[index].name) == 0)
        {
            m_FleeMode = g_FleeModeNames[index].value;
            return;
        }
    }
}

// FUN_06ecd4c0 (FindNpcByName = FUN_06f15710, SubmitNpcPersonality = FUN_06ebb620).
bool CActPilotParams::Execute()
{
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Label);
    if (npc != nullptr)
        CMissionScript::SubmitNpcPersonality(npc, m_FleeMode);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PopUpDialog
// ---------------------------------------------------------------------------------------

// FUN_06ecd560.
CActPopUpDialog::CActPopUpDialog(CMissionScript* inMission)
    : CAct(inMission)
    , m_TitleID(1)
    , m_TextID(1)
    , m_Buttons(0)
{
}

// LAB_06ecd5a0.
void CActPopUpDialog::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
    m_TextID = (unsigned int)reader.GetValueInt(1);
    if (reader.IsValueEmpty(2))
        return;
    FixedString<0x40> kind;
    ClearTString(kind);
    kind = reader.GetValueString(2);
    if (_stricmp(kind.data, "YES_NO") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO;
        return;
    }
    if (_stricmp(kind.data, "YES_NO_LATER") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO | POP_UP_BUTTON_LATER;
        return;
    }
    if (_stricmp(kind.data, "CLOSE") == 0)
        m_Buttons = POP_UP_BUTTON_CLOSE;
}

// FUN_06ecd6a0.
bool CActPopUpDialog::Execute()
{
    FmtStr title;
    title.BeginMadLib(m_TitleID);
    title.EndMadLib();
    FmtStr text;
    text.BeginMadLib(m_TextID);
    text.EndMadLib();
    pub::Player::PopUpDialog(m_Mission->m_PlayerID, title, text, m_Buttons);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetPriority
// ---------------------------------------------------------------------------------------

// FUN_06ecd7d0.
CActSetPriority::CActSetPriority(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Priority(SCRIPT_PRIORITY_ALWAYS_EXECUTE)
{
}

// FUN_06ecd840.
void CActSetPriority::Parse(INIReader& reader)
{
    m_FormationID = CreateID(reader.GetValueString(0));
    if (_stricmp(reader.GetValueString(1), "NORMAL") == 0)
    {
        m_Priority = SCRIPT_PRIORITY_NORMAL;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "ALWAYS_EXECUTE") == 0)
        m_Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE;
}

// LAB_06ecd8b0: the upper bound is re-walked each pass (FindNpcByID = FUN_06f156b0,
// SetPriority = FUN_06f57c90).
bool CActSetPriority::Execute()
{
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->m_LabelObjects.upper_bound(m_FormationID))
    {
        CContentNpcShip* const npc = m_Mission->FindNpcByID(&member->second);
        if (npc != nullptr)
        {
            int const newPriority = m_Priority;
            npc->SetPriority(&newPriority);
        }
        ++member;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetFlee
// ---------------------------------------------------------------------------------------

// FUN_06ec8b50.
CActSetFlee::CActSetFlee(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(SET_FLEE_CLEAR)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Distance(0.0f)
    , m_Flag(0)
{
    ClearTString(m_Npc);
    ClearTString(m_Target);
}

// LAB_06ec8b90. SET_POS reads the position in the order 4, 3, 2.
void CActSetFlee::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "CLEAR") == 0)
        m_Mode = SET_FLEE_CLEAR;
    else if (_stricmp(reader.GetValueString(0), "SET_POS") == 0)
        m_Mode = SET_FLEE_POSITION;
    else if (_stricmp(reader.GetValueString(0), "SET_OBJ") == 0)
        m_Mode = SET_FLEE_OBJECT;
    m_Npc = reader.GetValueString(1);
    if (m_Mode == SET_FLEE_POSITION)
    {
        float const z = reader.GetValueFloat(4);
        float const y = reader.GetValueFloat(3);
        float const x = reader.GetValueFloat(2);
        m_Position = {x, y, z};
        m_Distance = reader.GetValueFloat(5);
        m_Flag = reader.GetValueBool(6) ? 1 : 0;
        return;
    }
    if (m_Mode == SET_FLEE_OBJECT)
    {
        m_Target = reader.GetValueString(2);
        m_Distance = reader.GetValueFloat(3);
        m_Flag = reader.GetValueBool(4) ? 1 : 0;
    }
}

// LAB_06ec8d40: FUN_06f33ea0 / FUN_06f33ee0 / FUN_06f33f40.
bool CActSetFlee::Execute()
{
    CContentNpcShip* const ship = m_Mission->FindNpcByName(&m_Npc);
    if (ship == nullptr)
        return true;
    if (m_Mode == SET_FLEE_POSITION)
    {
        ship->SetFleePosition(&m_Position, &m_Distance);
        return true;
    }
    if (m_Mode == SET_FLEE_OBJECT)
    {
        unsigned int const targetID = m_Mission->GetLabelObjectID(&m_Target);
        if ((targetID & ID_VALUE_MASK) != 0)
            ship->SetFleeObject(&targetID, &m_Distance, m_Flag != 0);
        return true;
    }
    if (m_Mode == SET_FLEE_CLEAR)
        ship->ClearFlee();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetLifeTime
// ---------------------------------------------------------------------------------------

// FUN_06ec8dd0.
CActSetLifeTime::CActSetLifeTime(CMissionScript* inMission)
    : CAct(inMission)
    , m_LifeTime(1.0f)
{
    ClearTString(m_Label);
}

// FUN_06ec8e00.
void CActSetLifeTime::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_LifeTime = reader.GetValueFloat(1);
}

// LAB_06ec8e70: the named NPC, else every NPC of +0xa4 carrying the label (+0x17c list).
// Longevity / m_LifeTime are NPC +0x1bc / +0x1c8.
bool CActSetLifeTime::Execute()
{
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Label);
    if (named != nullptr)
    {
        named->m_Longevity = m_LifeTime;
        named->m_LifeTime = m_LifeTime;
        return true;
    }
    unsigned int const labelID = CreateID(m_Label.data);
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_Mission->m_NpcObjects.begin();
    for (; it != m_Mission->m_NpcObjects.end(); ++it)
    {
        CContentNpcShip* const ship = it->second;
        std::list<unsigned int>::iterator labelIt = ship->m_LabelIDs.begin();
        for (; labelIt != ship->m_LabelIDs.end(); ++labelIt)
        {
            if (*labelIt == labelID)
            {
                ship->m_Longevity = m_LifeTime;
                ship->m_LifeTime = m_LifeTime;
                break;
            }
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GiveMB / Act_GiveObjList
// ---------------------------------------------------------------------------------------

// FUN_06ecac70.
CActGiveMb::CActGiveMb(CMissionScript* inMission)
    : CAct(inMission)
    , m_ListID(0)
{
    ClearTString(m_Npc);
}

// FUN_06ecae40.
void CActGiveMb::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// LAB_06ecace0 (the mission's +0x114 [MetaBehavior] map). On an empty list retail still
// writes +0x0c through the head node's (unset) value slot; the port skips both writes.
bool CActGiveMb::Execute()
{
    CContentNpcShip* const ship = m_Mission->FindNpcByName(&m_Npc);
    if (ship == nullptr)
        return true;
    std::map<unsigned int, MissionMetaBehaviorList>::iterator meta =
        m_Mission->m_MetaBehaviors.find(m_ListID);
    if (meta == m_Mission->m_MetaBehaviors.end())
        return true;
    ship->CancelDirectives();                                            // FUN_06f57740
    std::list<CMetaBehavior*>& items = meta->second.items;
    if (items.empty())
        return true;
    CMetaBehavior* const first = items.front();
    first->m_Ship = ship;
    ship->SetGuideFromDesc(first, true);                                 // FUN_06f34af0
    first->m_Ship = nullptr;
    return true;
}

// FUN_06ecad90.
CActGiveObjList::CActGiveObjList(CMissionScript* inMission)
    : CAct(inMission)
    , m_ListID(0)
{
    ClearTString(m_Npc);
    m_Npc = "";
}

// FUN_06ecae40.
void CActGiveObjList::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// LAB_06ecaec0 (the mission's +0x100 [m_ObjList] map). SetGuide = FUN_06f34b70, SetDirectives =
// FUN_06f57840.
bool CActGiveObjList::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Npc);
    CContentShipBase* ship = named;
    if (ship == nullptr)
    {
        if (_stricmp("Player", m_Npc.data) != 0)
            return true;
        ship = m_Mission->m_PlayerState->m_ShipObject;
        if (ship == nullptr)
            return true;
    }
    std::map<unsigned int, MissionDirectiveList>::iterator it = m_Mission->m_ObjLists.find(m_ListID);
    if (it == m_Mission->m_ObjLists.end())
        return true;
    // Only an NPC (the player's own ship id matches) reaches the guide call.
    if (ship->m_SpaceObjID != m_Mission->m_PlayerState->GetShipID())
        static_cast<CContentNpcShip*>(ship)->SetGuide(nullptr, true, false);
    ship->SetDirectives(&it->second.m_Items, 0);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Invulnerable
// ---------------------------------------------------------------------------------------

namespace
{
    // DAT_06fcefcc (static initializer LAB_06eb7580).
    unsigned int const PLAYER_LABEL_ID = CreateID("Player");
}

// FUN_06ecb000.
CActInvulnerable::CActInvulnerable(CMissionScript* inMission)
    : CAct(inMission)
    , m_Invulnerable(0)
    , m_PlayerCanDamage(0)
    , m_MaxHPLoss(0.0f)
{
    ClearTString(m_Label);
}

// FUN_06ecb030.
void CActInvulnerable::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Invulnerable = reader.GetValueBool(1) ? 1 : 0;
    if (!reader.IsValueEmpty(2))
        m_PlayerCanDamage = reader.GetValueBool(2) ? 1 : 0;
    if (!reader.IsValueEmpty(3))
        m_MaxHPLoss = reader.GetValueFloat(3);
}

// LAB_06ecb0d0. Formation members are tracked in the [Invulnerables] list +0x14c by mission
// name (FUN_06f15c70, first hit); the upper bound is re-taken each pass. An empty range falls
// back to a system object of that name (FUN_06f73ac0).
bool CActInvulnerable::Execute()
{
    unsigned int const key = CreateID(m_Label.data);
    if (key == PLAYER_LABEL_ID)
    {
        if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
            return true;
        pub::SpaceObj::SetInvincible(m_Mission->m_PlayerState->GetShipID(), m_Invulnerable != 0,
                                     m_PlayerCanDamage != 0, m_MaxHPLoss);
        return true;
    }

    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(key);
    if (member == m_Mission->m_LabelObjects.upper_bound(key))
    {
        if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
            return true;
        CSystemInfo* const system = m_Mission->m_PlayerState->GetSystemRecord();
        if (system == nullptr)
            return true;
        unsigned int const objectID = system->FindObjectIDByName(&m_Label, m_Mission->m_ControllerID);
        if ((objectID & ID_VALUE_MASK) != 0)
            pub::SpaceObj::SetInvincible(objectID, m_Invulnerable != 0, m_PlayerCanDamage != 0, m_MaxHPLoss);
        return true;
    }

    do
    {
        int const result = pub::SpaceObj::SetInvincible(member->second, m_Invulnerable != 0,
                                                        m_PlayerCanDamage != 0, m_MaxHPLoss);
        FixedString<0x30> const name = m_Mission->GetMissionObjectName(&member->second);
        bool listedFlag = false;
        std::list<MissionInvulnerable>::iterator listed = m_Mission->m_Invulnerables.begin();
        for (; listed != m_Mission->m_Invulnerables.end(); ++listed)
        {
            if (strcmp(listed->nickname.data, name.data) == 0)
            {
                listedFlag = true;
                break;
            }
        }
        if (m_Invulnerable != 0)
        {
            if (!listedFlag)
            {
                MissionInvulnerable record;
                record.nickname = name;
                record.maxHPLoss = m_MaxHPLoss;
                record.playerCanDamage = m_PlayerCanDamage;
                m_Mission->m_Invulnerables.push_back(record);
            }
        }
        else if (listedFlag)
        {
            m_Mission->m_Invulnerables.erase(listed);
        }
        // Retail makes the lookup (FUN_06f156b0) and drops the result.
        if (result != 0)
            (void)m_Mission->FindNpcByID(&member->second);
        ++member;
    } while (member != m_Mission->m_LabelObjects.upper_bound(key));
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_MarkObj
// ---------------------------------------------------------------------------------------

// FUN_06ec5fc0.
CActMarkObj::CActMarkObj(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(0)
{
    ClearTString(m_Label);
    m_Label = "";
}

// FUN_06ec6050.
void CActMarkObj::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Mode = reader.GetValueInt(1);
}

// LAB_06ec60c0 (MarkMissionObject = FUN_06f199f0).
// Lower bound == end: retail guards the call by testing the end iterator's mapped word, the
// multimap head node's uninitialised value (a retail bug: heap garbage); on zero it returns
// false without the call. The port takes the nonzero case, which puts the name on the
// [MarkObj] list so a later-spawned NPC is marked on creation (FUN_06f0f150).
// Otherwise each member's name comes from the NPC, solar or loot lookup; an unset member id
// makes the result false.
bool CActMarkObj::Execute()
{
    bool result = true;
    unsigned int const key = CreateID(m_Label.data);
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(key);
    if (member == m_Mission->m_LabelObjects.end())
    {
        unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
        m_Mission->MarkMissionObject(objectID, m_Mode, m_Label);
        return true;
    }
    if (member == m_Mission->m_LabelObjects.upper_bound(key))
        return true;

    do
    {
        FixedString<0x30> name;
        ClearTString(name);
        CContentNpcShip* const npc = m_Mission->FindNpcByID(&member->second);
        if (npc != nullptr)
        {
            name = npc->m_Nickname.data;
        }
        else
        {
            MissionSolar* const solar = m_Mission->FindSolarByID(&member->second);
            if (solar != nullptr)
            {
                name = solar->m_Nickname.data;
            }
            else
            {
                MissionLoot* const loot = m_Mission->FindLootByID(&member->second);
                if (loot != nullptr)
                    name = loot->m_Nickname.data;
            }
        }
        if ((member->second & ID_VALUE_MASK) != 0)
            m_Mission->MarkMissionObject(member->second, m_Mode, name);
        else
            result = false;
        ++member;
    } while (member != m_Mission->m_LabelObjects.upper_bound(key));
    return result;
}

// ---------------------------------------------------------------------------------------
// Act_Jumper
// ---------------------------------------------------------------------------------------

// FUN_06ec5a90.
CActJumper::CActJumper(CMissionScript* inMission)
    : CAct(inMission)
    , m_LabelID(0)
    , m_Jumper(0)
{
}

// LAB_06ec5b00.
void CActJumper::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    m_Jumper = reader.GetValueBool(1) ? 1 : 0;
}

// LAB_06ec5b40: every labelled NPC with a [MsnShip] slot (slot +0x48); jumpers are tracked in
// mission +0x1c (FindJumperNpc = FUN_06f14980, RemoveJumperNpc = FUN_06f14e30).
bool CActJumper::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_Mission->m_NpcObjects.begin();
    for (; it != m_Mission->m_NpcObjects.end(); ++it)
    {
        CContentNpcShip* const npc = it->second;
        std::list<unsigned int>::iterator labelIt = npc->m_LabelIDs.begin();
        while (labelIt != npc->m_LabelIDs.end() && *labelIt != m_LabelID)
            ++labelIt;
        if (labelIt == npc->m_LabelIDs.end())
            continue;
        CMissionShip* const ship = m_Mission->FindMissionShip(&npc->m_Nickname);
        if (ship == nullptr)
            continue;
        ship->m_Jumper = m_Jumper;
        if (m_Jumper != 0)
        {
            FixedString<0x30> name;
            ClearTString(name);
            name = npc->m_Nickname.data;
            if (m_Mission->FindJumperNpc(&name) == nullptr)
            {
                MissionJumper jumper;
                jumper.npc = npc;
                jumper.state = JUMPER_IN_SYSTEM;
                m_Mission->m_Jumpers.push_back(jumper);
            }
        }
        else
        {
            unsigned int const objectID = npc->m_SpaceObjID;
            m_Mission->RemoveJumperNpc(&objectID);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SendComm
// ---------------------------------------------------------------------------------------

// FUN_06ec4910. Retail does not write the costume's accessory slots; the port zeroes them.
CActSendComm::CActSendComm(CMissionScript* inMission)
    : CAct(inMission)
    , m_TextID(0)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_Duration(-1)
{
    ClearTString(m_Sender);
    m_Sender = "";
    ClearTString(m_Receiver);
    m_Receiver = "";
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// LAB_06ec49f0. The accessory count is bounded at 8 (retail has no bound). A "Player" receiver adds the
// costume, or without slot 6 the sender's (FUN_06f155f0), to mission +0x31c.
void CActSendComm::Parse(INIReader& reader)
{
    m_Sender = reader.GetValueString(0);
    m_Receiver = reader.GetValueString(1);
    m_TextID = pub::GetNicknameID(reader.GetValueString(2));
    if (!reader.IsValueEmpty(3))
    {
        int const value = reader.GetValueInt(3);
        m_Duration = value;
        if (value < -1 || value == 0 || value > 10)
            m_Duration = -1;
    }
    if (!reader.IsValueEmpty(4))
    {
        (void)reader.IsValueEmpty(7);
        pub::GetVoiceID(m_VoiceID, reader.GetValueString(4));
        if (!reader.IsValueEmpty(5))
            m_CaptionIDs = (unsigned int)reader.GetValueInt(5);
        if (!reader.IsValueEmpty(6))
        {
            if (_stricmp(reader.GetValueString(6), "NO_HEAD") != 0)
                m_SpeakerCostume.m_PartIDs[0] =
                    (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), 1);
            else
                m_SpeakerCostume.m_PartIDs[0] = 0;
            m_SpeakerCostume.m_PartIDs[1] =
                (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(7), 0);
            int index = 8;
            // Retail (06ec4b60) stores every further value, so a ninth accessory overwrites
            // AccessoryCount and the next ones land past the costume; the port stops at the
            // eight m_AccessoryIDs.
            while (!reader.IsValueEmpty(index) && m_SpeakerCostume.m_AccessoryCount < 8)
            {
                m_SpeakerCostume.m_AccessoryIDs[m_SpeakerCostume.m_AccessoryCount] =
                    (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
                ++m_SpeakerCostume.m_AccessoryCount;
                ++index;
            }
            if (_stricmp(m_Receiver.data, "Player") == 0)
                m_Mission->AddDialogCostume(&m_SpeakerCostume);
        }
    }
    if (reader.IsValueEmpty(6) && _stricmp(m_Receiver.data, "Player") == 0)
    {
        Costume* const npcCostume = m_Mission->GetMissionCostume(&m_Sender);
        if (npcCostume != nullptr)
            m_Mission->AddDialogCostume(npcCostume);
    }
}

// LAB_06ec4cf0 (SendComm = FUN_06f72930). Retail's 1.0f duration needs the receiver to be the
// player's ship with a masked id of 0, which is kept as is.
bool CActSendComm::Execute()
{
    bool result = true;
    unsigned int const senderID = m_Mission->GetLabelObjectID(&m_Sender);
    bool anyone = false;
    if (_stricmp(m_Receiver.data, "anyone") == 0)
        anyone = true;
    unsigned int const receiverID = m_Mission->GetLabelObjectID(&m_Receiver);
    unsigned int const senderMasked = senderID & ID_VALUE_MASK;
    if (senderMasked == 0)
        result = false;
    unsigned int const receiverMasked = receiverID & ID_VALUE_MASK;
    if (receiverMasked == 0 && !anyone)
        result = false;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return result;
    if (senderMasked == 0)
        return result;
    if (receiverMasked == 0 && !anyone)
        return result;
    CSystemInfo* const system = m_Mission->m_PlayerState->GetSystemRecord();
    if (system == nullptr)
        return result;

    float commDuration = 0.5f;
    if (m_Duration != -1)
        commDuration = (float)m_Duration;
    else if (receiverID == m_Mission->m_PlayerState->GetShipID() && receiverMasked == 0)
        commDuration = 1.0f;

    if (m_SpeakerCostume.m_PartIDs[0] != 0)
        system->SendComm(senderID, receiverID, m_TextID, m_VoiceID, m_CaptionIDs, &m_SpeakerCostume,
                         commDuration);
    else
        system->SendComm(senderID, receiverID, m_TextID, 0, 0, nullptr, commDuration);
    return result;
}

// ---------------------------------------------------------------------------------------
// Act_EtherComm
// ---------------------------------------------------------------------------------------

// FUN_06ec8730. Retail does not write the costume's accessory slots; the port zeroes them.
CActEtherComm::CActEtherComm(CMissionScript* inMission)
    : CAct(inMission)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_TextID(0)
    , m_Duration(-1)
{
    ClearTString(m_Receiver);
    m_Receiver = "";
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// LAB_06ec87c0. The accessory count is bounded at 8 (retail has no bound). CMissionScript::AddDialogCostume: FUN_06eb8ef0
// scan, FUN_06ed23d0 insert into mission +0x31c.
void CActEtherComm::Parse(INIReader& reader)
{
    pub::GetVoiceID(m_VoiceID, reader.GetValueString(0));
    m_CaptionIDs = (unsigned int)reader.GetValueInt(1);
    m_Receiver = reader.GetValueString(2);
    m_TextID = pub::GetNicknameID(reader.GetValueString(3));
    int const value = reader.GetValueInt(4);
    m_Duration = value;
    if (value < -1 || value == 0 || value > 10)
        m_Duration = -1;
    if (_stricmp(reader.GetValueString(5), "NO_HEAD") != 0)
        m_SpeakerCostume.m_PartIDs[0] =
            (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(5), 1);
    else
        m_SpeakerCostume.m_PartIDs[0] = 0;
    m_SpeakerCostume.m_PartIDs[1] =
        (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), 0);
    int index = 7;
    // Retail (06ec88e4) stores every further value, so a ninth accessory overwrites
    // AccessoryCount and the next ones land past the costume; the port stops at the eight
    // m_AccessoryIDs.
    while (!reader.IsValueEmpty(index) && m_SpeakerCostume.m_AccessoryCount < 8)
    {
        m_SpeakerCostume.m_AccessoryIDs[m_SpeakerCostume.m_AccessoryCount] =
            (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
        ++m_SpeakerCostume.m_AccessoryCount;
        ++index;
    }
    m_Mission->AddDialogCostume(&m_SpeakerCostume);
}

// LAB_06ec8990 (GetLabelShipID = FUN_06f15940).
bool CActEtherComm::Execute()
{
    unsigned int const receiverID = m_Mission->GetLabelShipID(&m_Receiver);
    float commDuration = 0.5f;
    if (m_Duration != -1)
    {
        commDuration = (float)m_Duration;
    }
    else if (FindContentPlayerState(m_Mission->m_PlayerID) != nullptr &&
             receiverID == m_Mission->m_PlayerState->GetShipID() && (receiverID & ID_VALUE_MASK) == 0)
    {
        commDuration = 1.0f;
    }
    pub::SpaceObj::SendComm(0, receiverID, m_VoiceID, &m_SpeakerCostume, m_CaptionIDs, &m_TextID, 1, 0,
                            commDuration, true);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetOrient
// ---------------------------------------------------------------------------------------

// FUN_06ec93a0. Retail leaves +0x40..+0x4c unset; the port zeroes them.
CActSetOrient::CActSetOrient(CMissionScript* inMission)
    : CAct(inMission)
{
    ClearTString(m_Label);
    m_Orientation.w = 0.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// FUN_06ec93d0.
void CActSetOrient::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Orientation.w = reader.GetValueFloat(1);
    m_Orientation.x = reader.GetValueFloat(2);
    m_Orientation.y = reader.GetValueFloat(3);
    m_Orientation.z = reader.GetValueFloat(4);
}

// LAB_06ec9470 (RelocateShip = FUN_06f67740).
bool CActSetOrient::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    Vector position;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(objectID, position, currentOrientation);
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    CSystemInfo* const system = m_Mission->m_PlayerState->GetSystemRecord();
    if (system == nullptr)
        return true;
    Matrix rotation;
    ContentMathEngine()->QuaternionToMatrix(rotation, m_Orientation);
    Matrix newOrientation;
    newOrientation = rotation;
    unsigned int const systemID = system->m_SystemID;
    RelocateShip(&objectID, &systemID, &position, &newOrientation);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RelocateForm / Act_RelocateShip
// ---------------------------------------------------------------------------------------

namespace
{
    // The unit quaternion of FUN_06ecdd30 / FUN_06ece9b0: 1.0f (DAT_06fb5810) over the root of
    // the sum of squares (x87: W*W + X*X + Y*Y + Z*Z in that order), each part times it.
    Quaternion NormalizeQuaternion(float w, float x, float y, float z)
    {
        double const scale = 1.0 / std::sqrt((double)w * w +
                                              (double)x * x +
                                              (double)y * y +
                                              (double)z * z);
        Quaternion result;
        result.w = (float)(scale * w);
        result.x = (float)(scale * x);
        result.y = (float)(scale * y);
        result.z = (float)(scale * z);
        return result;
    }

    // FUN_06ecdd30 (shared Parse of Act_RelocateForm / Act_RelocateShip). Values are read from
    // the highest slot down.
    void ParseRelocation(INIReader& reader, FixedString<0x30>* label, Transform* placement)
    {
        *label = reader.GetValueString(0);
        float const z = reader.GetValueFloat(3);
        float const y = reader.GetValueFloat(2);
        placement->translation.x = reader.GetValueFloat(1);
        placement->translation.z = z;
        placement->translation.y = y;
        if (reader.IsValueEmpty(4))
            return;
        float const quatZ = reader.GetValueFloat(7);
        float const quatY = reader.GetValueFloat(6);
        float const quatX = reader.GetValueFloat(5);
        float const quatW = reader.GetValueFloat(4);
        Quaternion const rotation = NormalizeQuaternion(quatW, quatX, quatY, quatZ);
        Matrix result;
        ContentMathEngine()->QuaternionToMatrix(result, rotation);
        placement->rotation = result;
    }
}

// FUN_06ecdce0.
CActRelocateForm::CActRelocateForm(CMissionScript* inMission)
    : CAct(inMission)
{
    ClearTString(m_Label);
    TransformSetIdentity(m_Placement);
}

// FUN_06ecdd30.
void CActRelocateForm::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// FUN_06ecdea0 (CollectFormationMembers = FUN_06f66220, GetSlotTransform = FUN_06efcbe0).
// GetSlotTransform's result is not tested; the port's outputs start at zero where retail's
// are indeterminate.
bool CActRelocateForm::Execute()
{
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Label);
    if (npc == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return false;
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, npc->m_FormationID);
    Formation const* const formation = npc->m_Formation;
    std::vector<CContentShipBase*>::iterator it = members.begin();
    for (; it != members.end(); ++it)
    {
        CContentShipBase* const member = *it;
        Vector slotPosition;
        slotPosition = {0.0f, 0.0f, 0.0f};
        Matrix slotOrientation;
        memset(&slotOrientation, 0, sizeof(slotOrientation));
        formation->GetSlotTransform(member->m_FormationSlot, &slotPosition, &slotOrientation);
        Vector worldPosition;
        ContentMathEngine()->TransformXform(worldPosition, m_Placement, slotPosition);
        Matrix worldRotation;
        ContentMathEngine()->MulMatrix(worldRotation, m_Placement.rotation, slotOrientation);
        Vector position;
        position = worldPosition;
        Matrix orientation;
        orientation = worldRotation;
        unsigned int const systemID = m_Mission->m_PlayerState->GetSystemRecord()->m_SystemID;
        unsigned int const shipID = member->m_SpaceObjID;
        RelocateShip(&shipID, &systemID, &position, &orientation);
    }
    return true;
}

// FUN_06ece060.
CActRelocateShip::CActRelocateShip(CMissionScript* inMission)
    : CAct(inMission)
{
    TransformSetIdentity(m_Placement);
    ClearTString(m_Label);
    m_Label = "";
}

// FUN_06ecdd30.
void CActRelocateShip::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// LAB_06ece100. The player's system record is not tested.
bool CActRelocateShip::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    unsigned int const systemID = m_Mission->m_PlayerState->GetSystemRecord()->m_SystemID;
    Vector position;
    position = m_Placement.translation;
    Matrix orientation;
    orientation = m_Placement.rotation;
    RelocateShip(&objectID, &systemID, &position, &orientation);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RemoveCargo
// ---------------------------------------------------------------------------------------

namespace
{
    // The pub::CargoEnumerator of LAB_06ece350 (slot 0 LAB_06ece400): the first matching item.
    struct CCargoGoodFinder : public pub::CCargoEnumerator
    {
        void NotifyCargo(unsigned int const& inGoodID, int count, unsigned short id) override
        {
            (void)count;
            if (m_GoodID != inGoodID || m_Found != 0)
                return;
            m_SubObjID = id;
            m_Found = 1;
        }

        unsigned int m_GoodID = 0;          // +0x04
        unsigned char m_Found = 0;         // +0x08
        unsigned short m_SubObjID = 0;      // +0x0a (SUBOBJ_ID_NONE)
    };
}

// FUN_06ece2a0.
CActRemoveCargo::CActRemoveCargo(CMissionScript* inMission)
    : CAct(inMission)
    , m_Count(1)
{
    ClearTString(m_Loot);
}

// FUN_06ece2d0.
void CActRemoveCargo::Parse(INIReader& reader)
{
    m_Loot = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1))
        m_Count = reader.GetValueInt(1);
}

// LAB_06ece350 (GetLootID = FUN_06f15b10, FindLootByID = FUN_06f15ae0).
bool CActRemoveCargo::Execute()
{
    unsigned int lootID = m_Mission->GetLootID(&m_Loot);
    MissionLoot* const record = m_Mission->FindLootByID(&lootID);
    if (record == nullptr)
        return true;
    unsigned int goodID = 0;
    pub::TranslateArchToGood(record->m_Info.equipArchID, goodID);
    CCargoGoodFinder finder;
    finder.m_GoodID = goodID;
    finder.m_Found = 0;
    finder.m_SubObjID = SUBOBJ_ID_NONE;
    pub::Player::EnumerateCargo(m_Mission->m_PlayerID, finder);
    if ((finder.m_SubObjID & ID_VALUE_MASK) == 0)
        return true;
    pub::Player::RemoveCargo(m_Mission->m_PlayerID, finder.m_SubObjID,
                             (unsigned int)m_Count);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RepChangeRequest
// ---------------------------------------------------------------------------------------

// FUN_06ece430.
CActRepChangeRequest::CActRepChangeRequest(CMissionScript* inMission)
    : CAct(inMission)
    , m_Shown(0)
    , m_Armed(0)
    , m_SystemID(0)
{
}

// LAB_06ece4c0: at most 49 groups.
void CActRepChangeRequest::Parse(INIReader& reader)
{
    pub::GetSystemID(m_SystemID, reader.GetValueString(0));
    int index = 1;
    if (!reader.IsValueEmpty(index))
    {
        while (index < 0x32)
        {
            unsigned int group = (unsigned int)(-1);
            pub::Reputation::GetReputationGroup(group, reader.GetValueString(index));
            std::vector<unsigned int>::iterator it = m_Groups.begin();
            while (it != m_Groups.end() && *it != group)
                ++it;
            if (it == m_Groups.end())
                m_Groups.push_back(group);
            ++index;
            if (reader.IsValueEmpty(index))
                break;
        }
    }
    m_Armed = 1;
}

// LAB_06ece590 (mission +0x2cc..+0x2d4).
bool CActRepChangeRequest::Execute()
{
    m_Mission->m_RepPopUpShown = m_Shown;
    m_Mission->m_RepPopUpArmed = m_Armed;
    m_Mission->m_RepPopUpSystemID = m_SystemID;
    m_Mission->m_RepPopUpGroups = m_Groups;
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_StaticCam
// ---------------------------------------------------------------------------------------

// FUN_06ece960.
CActStaticCam::CActStaticCam(CMissionScript* inMission)
    : CAct(inMission)
    , m_Fov(0.0f)
    , m_Aspect(0.0f)
{
    TransformSetIdentity(m_Camera);
}

// FUN_06ece9b0. The quaternion is read from slot 6 down.
void CActStaticCam::Parse(INIReader& reader)
{
    m_Camera.translation.x = reader.GetValueFloat(0);
    m_Camera.translation.y = reader.GetValueFloat(1);
    m_Camera.translation.z = reader.GetValueFloat(2);
    float const quatZ = reader.GetValueFloat(6);
    float const quatY = reader.GetValueFloat(5);
    float const quatX = reader.GetValueFloat(4);
    float const quatW = reader.GetValueFloat(3);
    Quaternion const rotation = NormalizeQuaternion(quatW, quatX, quatY, quatZ);
    Matrix result;
    ContentMathEngine()->QuaternionToMatrix(result, rotation);
    m_Camera.rotation = result;
    if (!reader.IsValueEmpty(7))
        m_Fov = reader.GetValueFloat(7);
    if (!reader.IsValueEmpty(8))
        m_Aspect = reader.GetValueFloat(8);
}

// FUN_06eceae0: the same cutscene clamps as Act_CallThorn.
bool CActStaticCam::Execute()
{
    if (pub::Player::SetCamera(m_Mission->m_PlayerID, m_Camera, m_Fov, m_Aspect) != 0)
        return true;
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    m_Mission->m_CutsceneActive = 1;
    unsigned int const shipID = m_Mission->m_PlayerState->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0)
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->m_NagClamp = 1;
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_Mission->m_NpcObjects.begin();
    for (; it != m_Mission->m_NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(1);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_NNPath
// ---------------------------------------------------------------------------------------

namespace
{
    // The pub::System::SysObjEnumerator of LAB_06ecc420 (slot 0 FUN_06ecc5c0).
    struct CNNPathObjectFinder : public pub::System::CSysObjEnumerator
    {
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (m_Found != 0)
                return true;
            if (_stricmp(object->nickname, m_Label.data) != 0)
                return true;
            m_Position = object->pos;
            m_Found = 1;
            return false;
        }

        FixedString<0x30> m_Label;              // +0x04
        Vector m_Position;                  // +0x38
        unsigned char m_Found = 0;         // +0x44
    };
}

// FUN_06ecc3f0. Retail leaves +0x0c and +0x50/+0x54 unset; the port zeroes them.
CActNNPath::CActNNPath(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_SystemID(0)
    , m_TravelIDs(0)
    , m_TargetIDs(0)
{
    ClearTString(m_Label);
}

// LAB_06ecc420: a position form (slots 2..5) or a label form (s2, system s3).
void CActNNPath::Parse(INIReader& reader)
{
    m_TravelIDs = reader.GetValueInt(0);
    m_TargetIDs = reader.GetValueInt(1);
    if (!reader.IsValueEmpty(4))
    {
        m_Position.x = reader.GetValueFloat(2);
        m_Position.y = reader.GetValueFloat(3);
        m_Position.z = reader.GetValueFloat(4);
        if (!reader.IsValueEmpty(5))
            pub::GetSystemID(m_SystemID, reader.GetValueString(5));
        return;
    }
    if (reader.IsValueEmpty(2))
        return;
    m_Label = reader.GetValueString(2);
    if (reader.IsValueEmpty(3))
        return;
    pub::GetSystemID(m_SystemID, reader.GetValueString(3));
    CNNPathObjectFinder finder;
    finder.m_Label = m_Label;
    finder.m_Found = 0;
    if (pub::System::EnumerateObjects(m_SystemID, finder) != 0)
        return;
    if (finder.m_Found != 0)
    {
        m_Position = finder.m_Position;
        return;
    }
    m_Position = {0.0f, 0.0f, 0.0f};
}

// LAB_06ecc610 (the mission's NN path +0x21c; Reset = FUN_06f1c990).
bool CActNNPath::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return false;
    CSystemInfo* const system = m_Mission->m_PlayerState->GetSystemRecord();
    if (system == nullptr)
        return false;
    MissionNNPath& path = m_Mission->m_NNPath;
    path.Reset();
    path.m_Position = m_Position;
    path.m_Mission = m_Mission;
    path.m_TravelIDs = m_TravelIDs;
    path.m_TargetIDs = m_TargetIDs;
    path.m_SystemID = (m_SystemID & ID_VALUE_MASK) != 0 ? m_SystemID : system->m_SystemID;
    if (m_Label.length != 0)
        path.m_Label = m_Label.data;
    path.m_State = 1;
    path.m_Active = 1;
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayerForm
// ---------------------------------------------------------------------------------------

// FUN_06eccec0. Retail leaves +0x40 unset; the port starts it null.
CActPlayerForm::CActPlayerForm(CMissionScript* inMission)
    : CAct(inMission)
    , m_Formation(nullptr)
{
    ClearTString(m_Npc);
    m_Npc = "";
}

// FUN_06eccf30 (FindFormation = FUN_06efd1a0).
void CActPlayerForm::Parse(INIReader& reader)
{
    unsigned int const formationID = CreateID(reader.GetValueString(0));
    m_Formation = FindFormation(&formationID);
    m_Npc = reader.GetValueString(1);
}

// LAB_06eccfc0 (FormFormation = FUN_06f66ec0). Both ships are appended null or not.
bool CActPlayerForm::Execute()
{
    if (FindContentPlayerState(m_Mission->m_PlayerID) == nullptr)
        return true;
    std::list<CContentShipBase*> ships;
    ships.push_back(m_Mission->m_PlayerState->m_ShipObject);
    ships.push_back(m_Mission->FindNpcByName(&m_Npc));
    FormFormation(&ships, m_Formation, false);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetRep / Act_SetShipAndLoadout
// ---------------------------------------------------------------------------------------

// FUN_06ec9620.
CActSetRep::CActSetRep(CMissionScript* inMission)
    : CAct(inMission)
    , m_GroupID(0)
    , m_Value(0.0f)
{
    ClearTString(m_Label);
    ClearTString(m_Faction);
    m_Faction = "";
}

// FUN_06ec96a0: a number, else a REP_* name (FUN_06ec9530).
void CActSetRep::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Faction = reader.GetValueString(1);
    pub::Reputation::GetReputationGroup(m_GroupID, reader.GetValueString(1));
    if (reader.IsNumber(reader.GetValueString(2)))
    {
        m_Value = reader.GetValueFloat(2);
        return;
    }
    FixedString<0x40> name;
    ClearTString(name);
    name = reader.GetIndexedValue(2);
    m_Value = GetRepValueFromName(m_Mission, name);
}

// LAB_06ec97e0. "Player" is compared exactly (case-sensitive). Retail calls FUN_06f15710 after
// SpaceObj::GetRep and drops the result.
bool CActSetRep::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    bool const player = strcmp(m_Label.data, "Player") == 0;
    if ((objectID & ID_VALUE_MASK) == 0 && !player)
        return false;
    if ((m_GroupID & ID_VALUE_MASK) == 0)
        return false;
    int rep = 0;
    int result;
    if (player && FindContentPlayerState(m_Mission->m_PlayerID) != nullptr)
    {
        result = pub::Player::GetRep(m_Mission->m_PlayerID, rep);
    }
    else
    {
        result = pub::SpaceObj::GetRep(objectID, rep);
        (void)m_Mission->FindNpcByName(&m_Label);
    }
    if (result == 0)
        pub::Reputation::SetReputation(rep, m_GroupID, m_Value);
    return true;
}

// FUN_06ec98b0.
CActSetShipAndLoadout::CActSetShipAndLoadout(CMissionScript* inMission)
    : CAct(inMission)
    , m_ShipArchID(0)
{
    ClearTString(m_LoadoutName);
    ClearTString(m_ShipName);
}

// FUN_06ec9940. m_LoadoutName takes value 0 again, as retail.
void CActSetShipAndLoadout::Parse(INIReader& reader)
{
    if (!reader.IsValueEmpty(0))
    {
        m_ShipName = reader.GetValueString(0);
        if (_stricmp(reader.GetValueString(0), "none") != 0)
            pub::GetShipID(m_ShipArchID, reader.GetValueString(0));
    }
    unsigned int loadoutID = 0;
    if (reader.IsValueEmpty(1))
        return;
    m_LoadoutName = reader.GetValueString(0);
    if (_stricmp(reader.GetValueString(1), "none") == 0)
        return;
    if (pub::GetLoadoutID(loadoutID, reader.GetValueString(1)) != 0)
        return;
    pub::GetLoadout(m_Loadout, loadoutID);
}

// LAB_06ec9a70.
bool CActSetShipAndLoadout::Execute()
{
    pub::Player::SetShipAndLoadout(m_Mission->m_PlayerID, m_ShipArchID, m_Loadout);
    return true;
}

// ---------------------------------------------------------------------------------------
// Mission vibes: FUN_06ec9b30 and Act_SetVibe / SetVibeLbl / SetVibeLblToShip /
// SetVibeShipToLbl
// ---------------------------------------------------------------------------------------

namespace
{
    // The tail of FUN_06ec9b30 for one object: a non-mission solar's rep is appended to mission
    // +0x174 unless listed. GetType's result is not tested.
    void RecordVibeSolar(CMissionScript* script, unsigned int objID)
    {
        if ((objID & ID_VALUE_MASK) == 0)
            return;
        unsigned int type = 0;
        pub::SpaceObj::GetType(objID, type);
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return;
        if (script->FindSolarByID(&objID) != nullptr)
            return;
        int rep = -1;
        pub::SpaceObj::GetSolarRep(objID, rep);
        std::vector<int>::iterator it = script->m_SolarReps.begin();
        while (it != script->m_SolarReps.end() && *it != rep)
            ++it;
        if (it == script->m_SolarReps.end())
            script->m_SolarReps.push_back(rep);
    }

    // The value parse shared by the four vibe Acts (IsNumberText = FUN_06f1d430).
    float ParseVibeValue(INIReader& reader, CMissionScript* script, int index)
    {
        if (IsNumberText(reader.GetValueString(index)))
            return reader.GetValueFloat(index);
        FixedString<0x40> name;
        ClearTString(name);
        name = reader.GetIndexedValue(index);
        return GetRepValueFromName(script, name);
    }

    // Values 2 and 3 of the four vibe Acts.
    void ParseVibeRange(INIReader& reader, CMissionScript* script, float* lo, float* hi)
    {
        float const first = ParseVibeValue(reader, script, 2);
        *lo = first;
        *hi = first;
        if (reader.IsValueEmpty(3))
            return;
        *hi = ParseVibeValue(reader, script, 3);
    }

    // The +0x17c label list of an NPC holds LabelId (the inline walks with FUN_06f68e30).
    bool NpcHasLabel(CContentNpcShip const* npc, unsigned int labelID)
    {
        std::list<unsigned int>::const_iterator it = npc->m_LabelIDs.begin();
        for (; it != npc->m_LabelIDs.end(); ++it)
        {
            if (*it == labelID)
                return true;
        }
        return false;
    }
}

// FUN_06ec9b30 (SetObjectAttitude = FUN_06f682c0): a formation leader (slot 0) or a lone NPC
// passes the result to every ship of its formation.
float CMissionScript::SetObjectVibe(unsigned int objA, unsigned int objB, float lo, float hi)
{
    float const result = SetObjectAttitude(objA, objB, lo, hi);
    CContentNpcShip* const npc = FindNpcByID(&objA);
    if (npc != nullptr &&
        (npc->m_FormationSlot == 0 || npc->m_FormationID == (unsigned int)(-1)))
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, npc->m_FormationID);
        std::vector<CContentShipBase*>::iterator it = members.begin();
        for (; it != members.end(); ++it)
            SetObjectAttitude((*it)->m_SpaceObjID, objB, result, result);
    }
    RecordVibeSolar(this, objA);
    RecordVibeSolar(this, objB);
    return result;
}

// FUN_06ec9df0.
CActSetVibe::CActSetVibe(CMissionScript* inMission)
    : CAct(inMission)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    ClearTString(m_LabelA);
    m_LabelA = "";
    ClearTString(m_LabelB);
    m_LabelB = "";
}

// FUN_06ec9ea0.
void CActSetVibe::Parse(INIReader& reader)
{
    m_LabelA = reader.GetValueString(0);
    m_LabelB = reader.GetValueString(1);
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// LAB_06eca050.
bool CActSetVibe::Execute()
{
    unsigned int const objA = m_Mission->GetLabelObjectID(&m_LabelA);
    unsigned int const objB = m_Mission->GetLabelObjectID(&m_LabelB);
    if ((objA & ID_VALUE_MASK) != 0 && (objB & ID_VALUE_MASK) != 0)
        m_Mission->SetObjectVibe(objA, objB, m_Lo, m_Hi);
    return true;
}

// FUN_06eca0a0.
CActSetVibeLbl::CActSetVibeLbl(CMissionScript* inMission)
    : CAct(inMission)
    , m_LabelA(0)
    , m_LabelB(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_LabelA = CreateID(nullptr);
    m_LabelB = CreateID(nullptr);
}

// FUN_06eca130.
void CActSetVibeLbl::Parse(INIReader& reader)
{
    m_LabelA = CreateID(reader.GetValueString(0));
    m_LabelB = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// FUN_06eca2b0 (MissionSolar::HasLabel = FUN_06f19c70). The solar-to-NPC pass does not
// null-test NPC B, unlike the NPC-to-NPC pass.
bool CActSetVibeLbl::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::iterator aIt = m_Mission->m_NpcObjects.begin();
    for (; aIt != m_Mission->m_NpcObjects.end(); ++aIt)
    {
        CContentNpcShip* const npcA = aIt->second;
        if (!NpcHasLabel(npcA, m_LabelA))
            continue;
        std::map<unsigned int, CContentNpcShip*>::iterator bIt = m_Mission->m_NpcObjects.begin();
        for (; bIt != m_Mission->m_NpcObjects.end(); ++bIt)
        {
            CContentNpcShip* const npcB = bIt->second;
            if (npcB == nullptr || !NpcHasLabel(npcB, m_LabelB))
                continue;
            if ((npcA->m_SpaceObjID & ID_VALUE_MASK) != 0 && (npcB->m_SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(npcA->m_SpaceObjID, npcB->m_SpaceObjID, m_Lo, m_Hi);
        }
        std::list<MissionSolar>::iterator sIt = m_Mission->m_MissionSolars.begin();
        for (; sIt != m_Mission->m_MissionSolars.end(); ++sIt)
        {
            if (!sIt->HasLabel(&m_LabelB))
                continue;
            if ((npcA->m_SpaceObjID & ID_VALUE_MASK) != 0 && (sIt->m_SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(npcA->m_SpaceObjID, sIt->m_SpaceObjID, m_Lo, m_Hi);
        }
    }
    std::list<MissionSolar>::iterator sIt = m_Mission->m_MissionSolars.begin();
    for (; sIt != m_Mission->m_MissionSolars.end(); ++sIt)
    {
        if (!sIt->HasLabel(&m_LabelA))
            continue;
        std::map<unsigned int, CContentNpcShip*>::iterator bIt = m_Mission->m_NpcObjects.begin();
        for (; bIt != m_Mission->m_NpcObjects.end(); ++bIt)
        {
            CContentNpcShip* const npcB = bIt->second;
            if (!NpcHasLabel(npcB, m_LabelB))
                continue;
            if ((sIt->m_SpaceObjID & ID_VALUE_MASK) != 0 && (npcB->m_SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(sIt->m_SpaceObjID, npcB->m_SpaceObjID, m_Lo, m_Hi);
        }
    }
    return true;
}

// FUN_06eca550. Retail leaves +0x44/+0x48 unset; the port zeroes them.
CActSetVibeLblToShip::CActSetVibeLblToShip(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_FormationID = CreateID(nullptr);
    ClearTString(m_Ship);
    m_Ship = "";
}

// FUN_06eca610.
void CActSetVibeLblToShip::Parse(INIReader& reader)
{
    m_FormationID = CreateID(reader.GetValueString(0));
    m_Ship = reader.GetValueString(1);
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// FUN_06eca7a0: the upper bound is re-taken each pass.
bool CActSetVibeLblToShip::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->m_LabelObjects.upper_bound(m_FormationID))
    {
        if ((member->second & ID_VALUE_MASK) != 0 && (shipID & ID_VALUE_MASK) != 0)
            m_Mission->SetObjectVibe(member->second, shipID, m_Lo, m_Hi);
        ++member;
    }
    return true;
}

// FUN_06eca860. Retail leaves +0x44/+0x48 unset; the port zeroes them.
CActSetVibeShipToLbl::CActSetVibeShipToLbl(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    ClearTString(m_Ship);
    m_Ship = "";
    m_FormationID = CreateID(nullptr);
}

// FUN_06eca920.
void CActSetVibeShipToLbl::Parse(INIReader& reader)
{
    m_Ship = reader.GetValueString(0);
    m_FormationID = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// FUN_06ecaab0.
bool CActSetVibeShipToLbl::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::iterator member =
        m_Mission->m_LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->m_LabelObjects.upper_bound(m_FormationID))
    {
        if ((shipID & ID_VALUE_MASK) != 0 && (member->second & ID_VALUE_MASK) != 0)
            m_Mission->SetObjectVibe(shipID, member->second, m_Lo, m_Hi);
        ++member;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SpawnShip / Act_SpawnShipRel / Act_SpawnSolar / Act_SpawnFormation / Act_SpawnLoot
// ---------------------------------------------------------------------------------------

namespace
{
    // The quaternion tail of the spawn Parses: W, X, Y, Z read last to first, normalized.
    void ParseSpawnRotation(INIReader& reader, int first, Matrix* out)
    {
        float const z = reader.GetValueFloat(first + 3);
        float const y = reader.GetValueFloat(first + 2);
        float const x = reader.GetValueFloat(first + 1);
        float const w = reader.GetValueFloat(first);
        Quaternion const rotation = NormalizeQuaternion(w, x, y, z);
        Matrix result;
        ContentMathEngine()->QuaternionToMatrix(result, rotation);
        *out = result;
    }

    // The first +0xb8 record whose nickname equals Name (strcmp), or end.
    std::list<MissionShipGroup>::iterator FindShipGroup(CMissionScript* script,
                                                         FixedString<0x30> const* name)
    {
        std::list<MissionShipGroup>::iterator it = script->m_MissionShips.begin();
        for (; it != script->m_MissionShips.end(); ++it)
        {
            if (strcmp(name->data, it->nickname.data) == 0)
                break;
        }
        return it;
    }

    // FUN_06ecebc0 (cdecl): the placement of Act_SpawnShipRel relative to *RelObjId. Retail's
    // fifth argument is the record's +0x38 (orientation, then position at +0x5c); the port
    // passes the two members. GetLocation's result is not tested; the port's outputs start at
    // zero where retail's are indeterminate. A negative or NaN heading means none. POINT places
    // the ship 2500 (DAT_06fb6054) from the object, away from the offset point, using retail's
    // 0x5f3759df inverse-root step; any other mode leaves the position.
    void ComputeSpawnPlacement(int const* mode, unsigned int const* relObjID,
                               Transform const* offset, float heading, Matrix* outOrientation,
                               Vector* outPosition)
    {
        Vector objectPosition = {0.0f, 0.0f, 0.0f};
        Matrix objectOrientation;
        memset(&objectOrientation, 0, sizeof(objectOrientation));
        pub::SpaceObj::GetLocation(*relObjID, objectPosition, objectOrientation);
        Matrix objectRotation;
        objectRotation = objectOrientation;

        Matrix heading3;
        memset(&heading3, 0, sizeof(heading3));
        heading3.e[0][0] = 1.0f;
        heading3.e[1][1] = 1.0f;
        heading3.e[2][2] = 1.0f;
        if (!(heading < 0.0f) && !std::isnan(heading))
        {
            float const angle = heading * 0.0174532924f; // DAT_06fb6060 (0x3c8efa35)
            double const cosValue = std::cos((double)angle);
            double const sinValue = std::sin((double)angle);
            heading3.e[0][0] = (float)cosValue;
            heading3.e[0][2] = (float)sinValue;
            heading3.e[2][0] = (float)(-sinValue);
            heading3.e[2][2] = (float)cosValue;
        }
        Matrix rotation;
        ContentMathEngine()->MulMatrix(rotation, heading3, objectRotation);

        int const placementMode = *mode;
        if (placementMode == SPAWN_REL_RELATIVE)
        {
            Vector turned;
            ContentMathEngine()->TransformMatrix(turned, objectRotation, offset->translation);
            outPosition->x = turned.x + objectPosition.x;
            outPosition->y = turned.y + objectPosition.y;
            outPosition->z = turned.z + objectPosition.z;
        }
        else if (placementMode == SPAWN_REL_DIRECTIONAL)
        {
            outPosition->x = objectPosition.x + offset->translation.x;
            outPosition->y = objectPosition.y + offset->translation.y;
            outPosition->z = objectPosition.z + offset->translation.z;
        }
        else if (placementMode == SPAWN_REL_POINT)
        {
            float const DX = objectPosition.x - offset->translation.x;
            float const DY = objectPosition.y - offset->translation.y;
            float const DZ = objectPosition.z - offset->translation.z;
            float const lengthSq = (float)((double)DX * DX +
                                                      (double)DY * DY +
                                                      (double)DZ * DZ);
            int const bits = 0x5f3759df - (BitCast<int>(lengthSq) >> 1);
            float const guess = BitCast<float>(bits);
            double const inverse = (1.5 - (double)guess * guess * lengthSq * 0.5) *
                                   guess;
            double const NX = DX * inverse;
            double const NY = DY * inverse;
            double const NZ = DZ * inverse;
            float const scale =
                (float)std::sqrt(6250000.0 / (NZ * NZ + NY * NY + NX * NX));
            float const offsetX = (float)(NX * scale);
            float const offsetY = (float)(NY * scale);
            float const offsetZ = (float)(NZ * scale);
            outPosition->x = objectPosition.x - offsetX;
            outPosition->y = objectPosition.y - offsetY;
            outPosition->z = objectPosition.z - offsetZ;
        }
        *outOrientation = rotation;
    }
}

// FUN_06ec62b0.
CActSpawnShip::CActSpawnShip(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
    , m_Rename(0)
    , m_ObjList(0)
{
    ClearTString(m_Name);
    m_Name = "";
    ClearTString(m_NewNickname);
    m_NewNickname = "";
    TransformSetIdentity(m_Placement);
}

// FUN_06ec63f0. The position is read from slot 4 down.
void CActSpawnShip::Parse(INIReader& reader)
{
    m_Name = reader.GetValueString(0);
    if (reader.IsValueEmpty(1))
        return;
    m_ObjList = CreateID(reader.GetValueString(1));
    if (reader.IsValueEmpty(2))
        return;
    m_Position = 1;
    float const z = reader.GetValueFloat(4);
    float const y = reader.GetValueFloat(3);
    m_Placement.translation.x = reader.GetValueFloat(2);
    m_Placement.translation.y = y;
    m_Placement.translation.z = z;
    if (reader.IsValueEmpty(5))
        return;
    m_Orientation = 1;
    ParseSpawnRotation(reader, 5, &m_Placement.rotation);
}

// FUN_06ec6580: a copy of the first +0xb8 record of that name (FUN_06ed01c0) is spawned by
// FUN_06f15e20; "no_ol" keeps the record's objectives.
bool CActSpawnShip::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->m_MissionShips.end())
        return true;
    MissionShipGroup group = *it;
    std::vector<CMissionShip>::iterator slot = group.ships.begin();
    for (; slot != group.ships.end(); ++slot)
        slot->m_HitPoints = slot->m_OriginalHitPoints;
    if (m_ObjList != 0)
    {
        if (m_ObjList != CreateID("no_ol"))
            group.ships.front().m_InitObjectives.m_ID = m_ObjList;
        if (m_Position != 0)
        {
            group.relPos = 0;
            group.position = m_Placement.translation;
        }
        if (m_Orientation != 0)
            group.orientation = m_Placement.rotation;
        if (m_Rename != 0)
            group.ships.front().m_Nickname = m_NewNickname.data;
    }
    m_Mission->SpawnMissionShipGroup(&group);
    return true;
}

// FUN_06ec69c0. Retail does not write +0xd8 (see the header).
CActSpawnShipRel::CActSpawnShipRel(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(-1)
    , Field_0xdc(0)
    , m_Rename(0)
    , m_ObjList(0)
    , m_Heading(-1.0f)
{
    ClearTString(m_Name);
    ClearTString(m_RelObj);
    ClearTString(m_NewNickname);
    TransformSetIdentity(m_Offset);
}

// FUN_06ec6aa0. The offset is read from slot 6 down.
void CActSpawnShipRel::Parse(INIReader& reader)
{
    m_Name = reader.GetValueString(0);
    m_ObjList = CreateID(reader.GetValueString(1));
    m_RelObj = reader.GetValueString(2);
    if (_stricmp(reader.GetValueString(3), "DIRECTIONAL") == 0)
        m_Mode = SPAWN_REL_DIRECTIONAL;
    else if (_stricmp(reader.GetValueString(3), "POINT") == 0)
        m_Mode = SPAWN_REL_POINT;
    else if (_stricmp(reader.GetValueString(3), "RELATIVE") == 0)
        m_Mode = SPAWN_REL_RELATIVE;
    float const z = reader.GetValueFloat(6);
    float const y = reader.GetValueFloat(5);
    m_Offset.translation.x = reader.GetValueFloat(4);
    m_Offset.translation.y = y;
    m_Offset.translation.z = z;
    if (reader.IsValueEmpty(7))
        return;
    m_Heading = reader.GetValueFloat(7);
    if (reader.IsValueEmpty(8))
        return;
    m_Rename = 1;
    m_NewNickname = reader.GetValueString(8);
}

// FUN_06ec6c40: every +0xb8 record that matches (a slot's nickname, or the record's, tested
// per slot) spawns a copy holding only that slot; the walk goes on after a match.
bool CActSpawnShipRel::Execute()
{
    std::list<MissionShipGroup>::iterator it = m_Mission->m_MissionShips.begin();
    for (; it != m_Mission->m_MissionShips.end(); ++it)
    {
        std::vector<CMissionShip>::iterator slot = it->ships.begin();
        for (; slot != it->ships.end(); ++slot)
        {
            if (strcmp(m_Name.data, slot->m_Nickname.data) == 0)
                break;
            if (strcmp(m_Name.data, it->nickname.data) == 0)
                break;
        }
        if (slot == it->ships.end())
            continue;
        MissionShipGroup group = *it;
        group.ships.clear();
        group.ships.push_back(*slot);
        if (m_ObjList != 0)
        {
            if (m_ObjList != CreateID("no_ol"))
                group.ships.front().m_InitObjectives.m_ID = m_ObjList;
            unsigned int const relObjID = m_Mission->GetLabelObjectID(&m_RelObj);
            ComputeSpawnPlacement(&m_Mode, &relObjID, &m_Offset, m_Heading, &group.orientation,
                                  &group.position);
            if (m_Rename != 0)
                group.ships.front().m_Nickname = m_NewNickname.data;
        }
        m_Mission->SpawnMissionShipGroup(&group);
    }
    return true;
}

namespace
{
    // FUN_06ec7450 (the Parse of Act_SpawnSolar / SpawnFormation / SpawnLoot). The position
    // is read from slot 3 down.
    void ParseSpawnRecord(INIReader& reader, FixedString<0x30>* name, Transform* placement,
                          unsigned char* position, unsigned char* orientation)
    {
        *name = reader.GetValueString(0);
        if (reader.IsValueEmpty(1))
            return;
        *position = 1;
        float const z = reader.GetValueFloat(3);
        float const y = reader.GetValueFloat(2);
        placement->translation.x = reader.GetValueFloat(1);
        placement->translation.z = z;
        placement->translation.y = y;
        if (reader.IsValueEmpty(4))
            return;
        *orientation = 1;
        ParseSpawnRotation(reader, 4, &placement->rotation);
    }
}

// FUN_06ec6fc0.
CActSpawnSolar::CActSpawnSolar(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    TransformSetIdentity(m_Placement);
    ClearTString(m_Name);
    m_Name = "";
}

// FUN_06ec7450.
void CActSpawnSolar::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// FUN_06ec7060 (the +0xc4 list; SpawnMissionSolar = FUN_06f171e0). Without an orientation the
// record's (+0x41c) is copied into the action's own placement and stays there.
bool CActSpawnSolar::Execute()
{
    std::list<MissionSolar>::iterator it = m_Mission->m_MissionSolars.begin();
    for (; it != m_Mission->m_MissionSolars.end(); ++it)
    {
        if (strcmp(it->m_Nickname.data, m_Name.data) == 0)
            break;
    }
    if (it == m_Mission->m_MissionSolars.end())
        return true;
    if (m_Position != 0)
    {
        if (m_Orientation == 0)
            m_Placement.rotation = it->m_Orientation;
        m_Mission->SpawnMissionSolar(&m_Name, &m_Placement);
        return true;
    }
    m_Mission->SpawnMissionSolar(&m_Name, nullptr);
    return true;
}

// FUN_06ec7130.
CActSpawnFormation::CActSpawnFormation(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    TransformSetIdentity(m_Placement);
    ClearTString(m_Name);
    m_Name = "";
}

// FUN_06ec7450.
void CActSpawnFormation::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// FUN_06ec71d0. Unlike Act_SpawnShip, the hit points are reset on the record itself.
bool CActSpawnFormation::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->m_MissionShips.end())
        return true;
    std::vector<CMissionShip>::iterator slot = it->ships.begin();
    for (; slot != it->ships.end(); ++slot)
        slot->m_HitPoints = slot->m_OriginalHitPoints;
    if (m_Position == 0)
    {
        m_Mission->SpawnMissionShipGroup(&*it);
        return true;
    }
    MissionShipGroup group = *it;
    group.position = m_Placement.translation;
    if (m_Orientation != 0)
        group.orientation = m_Placement.rotation;
    m_Mission->SpawnMissionShipGroup(&group);
    return true;
}

// FUN_06ec73f0.
CActSpawnLoot::CActSpawnLoot(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    ClearTString(m_Name);
    TransformSetIdentity(m_Placement);
}

// FUN_06ec7450.
void CActSpawnLoot::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// FUN_06ec75d0 (the +0xd0 list; SpawnMissionLoot = FUN_06f16fa0).
bool CActSpawnLoot::Execute()
{
    std::list<MissionLoot>::iterator it = m_Mission->m_MissionLoots.begin();
    for (; it != m_Mission->m_MissionLoots.end(); ++it)
    {
        if (strcmp(m_Name.data, it->m_Nickname.data) == 0)
            break;
    }
    if (it == m_Mission->m_MissionLoots.end())
        return true;
    if (m_Position == 0)
    {
        m_Mission->SpawnMissionLoot(&*it);
        return true;
    }
    MissionLoot loot = *it;
    loot.m_Info.position = m_Placement.translation;
    if (m_Orientation != 0)
        loot.m_Info.orientation = m_Placement.rotation;
    m_Mission->SpawnMissionLoot(&loot);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_StartDialog
// ---------------------------------------------------------------------------------------

// FUN_06ece7f0.
CActStartDialog::CActStartDialog(CMissionScript* inMission)
    : CAct(inMission)
    , m_DialogID(0)
    , m_DelaySeconds(-1)
    , m_DelayPending(0)
{
}

// FUN_06ece860. An explicit -1 passes all three tests and arms the delay.
void CActStartDialog::Parse(INIReader& reader)
{
    m_DialogID = CreateID(reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    m_DelaySeconds = reader.GetValueInt(1);
    if (m_DelaySeconds < -1 || m_DelaySeconds == 0 || m_DelaySeconds > 10)
    {
        m_DelaySeconds = -1;
        return;
    }
    m_DelayPending = 1;
}

// FUN_06ece8c0 (StartMissionDialog = FUN_06ef2a10). A delay re-arms itself for the next run.
bool CActStartDialog::Execute()
{
    if (m_DelayPending != 0)
    {
        MissionTimer timer;
        timer.remaining = (float)m_DelaySeconds;
        timer.action = this;
        m_Mission->m_Timers.push_back(timer);
        m_DelayPending = 0;
        return true;
    }
    bool const result = StartMissionDialog(&m_DialogID, &m_Mission->m_PlayerID);
    if (m_DelaySeconds != -1)
        m_DelayPending = 1;
    return result;
}
