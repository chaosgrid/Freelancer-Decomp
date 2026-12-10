// Parse and Execute of the mission trigger actions (Act_*) declared in MissionAct.h; the nag
// actions and the nag objects are in MissionNag.cpp.
//
// The file has no static-id set of its own; its static ids belong to MissionScript.cpp's set.
//
// Retail: Content.dll.

#include "MissionAct.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/Formations.h"
#include "Guides/Guides.h"
#include "NPCs/ContentNpcShip.h"
#include "MissionDialogs.h"
#include "MissionScript.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Port/BitCast.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The mission message Act_Save shows before it saves.
    constexpr unsigned int SAVE_MESSAGE_STRID = 0x762;

    // The source name of the error lines.
    char const MISSION_ACT_SOURCE[] = "MissionAct.cpp";

    // The Parse shared by Act_GCSClamp, Act_LockManeuvers, Act_NagClamp, Act_RandomPop,
    // Act_RpopAttClamp and Act_RpopTLAttacksEnabled.
    unsigned char ParseBoolSlot0(INIReader& reader)
    {
        return reader.GetValueBool(0) ? 1 : 0;
    }
} // namespace

// Retail: 0x06ec9530
float GetRepValueFromName(CMissionScript* /*Script*/, FixedString<0x40> name)
{
    if (_stricmp(name.Data, "REP_HOSTILE_MAXIMUM") == 0)
        return -1.0f;
    if (_stricmp(name.Data, "REP_HOSTILE_THRESHOLD") == 0)
        return -0.6f;
    if (_stricmp(name.Data, "REP_NEUTRAL_HOSTILE") == 0)
        return -0.2f;
    if (_stricmp(name.Data, "REP_NEUTRAL") == 0)
        return 0.0f;
    if (_stricmp(name.Data, "REP_NEUTRAL_FRIENDLY") == 0)
        return 0.2f;
    if (_stricmp(name.Data, "REP_FRIEND_THRESHOLD") == 0)
        return 0.6f;
    if (_stricmp(name.Data, "REP_FRIEND_MAXIMUM") == 0)
        return 1.0f;
    return -2.0f;
}

// The original has no function of its own for this; each Act_* constructor sets the fields.
CAct::CAct(CMissionScript* inMission)
    : m_Mission(inMission)
    , m_TriggerID(0)
{
}

// Retail: 0x06ec47c0
CAct::~CAct()
{
}

// Retail: 0x06ebf700
void CAct::SetTriggerID(unsigned int id)
{
    m_TriggerID = id;
}

// ---------------------------------------------------------------------------------------
// Act_ActTrig
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec7880
CActActTrig::CActActTrig(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// Retail: 0x06ec7900
void CActActTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// The pending activations are a unique-key map (no insert when the key exists); the mission
// drains it after the event pass.
// Retail: 0x06ec7920
bool CActActTrig::Execute()
{
    if (m_Mission != nullptr)
    {
        m_Mission->AddPendingActivation(m_TargetTriggerID, m_TriggerID);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_ChangeState
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec55c0
CActChangeState::CActChangeState(CMissionScript* inMission)
    : CAct(inMission)
    , m_State(-1)
    , m_MadLibID(1)
{
}

// Retail: 0x06ec55f0
void CActChangeState::Parse(INIReader& reader)
{
    m_State = m_Mission->MissionStateFromName(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_MadLibID = (unsigned int)reader.GetValueInt(1);
}

// Retail: 0x06ec5640
bool CActChangeState::Execute()
{
    m_Mission->SetDesiredMissionState(m_State, m_MadLibID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DeactTrig
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec79e0
CActDeactTrig::CActDeactTrig(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// Retail: 0x06ec7900
void CActDeactTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// Retail: 0x06ec7a60
bool CActDeactTrig::Execute()
{
    if (m_Mission != nullptr)
        m_Mission->DeactivateTrigger(&m_TargetTriggerID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GCSClamp
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8b00
CActGcsClamp::CActGcsClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
{
}

// Retail: 0x06ecdb30
void CActGcsClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// Retail: 0x06ec8b30
bool CActGcsClamp::Execute()
{
    SpacePopSetGcsClampEnabled(m_Clamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RandomPop
// ---------------------------------------------------------------------------------------

// The original constructor leaves m_Enabled to Parse; here it starts at zero.
// Retail: 0x06ecdb10
CActRandomPop::CActRandomPop(CMissionScript* inMission)
    : CAct(inMission)
    , m_Enabled(0)
{
}

// Retail: 0x06ecdb30
void CActRandomPop::Parse(INIReader& reader)
{
    m_Enabled = ParseBoolSlot0(reader);
}

// Retail: 0x06ecdb50
bool CActRandomPop::Execute()
{
    SpacePopSetPopulationEnabled(m_Enabled);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RandomPopSphere
// ---------------------------------------------------------------------------------------

// The original constructor leaves the fields to Parse; here they start at zero.
// Retail: 0x06ecdb70
CActRandomPopSphere::CActRandomPopSphere(CMissionScript* inMission)
    : CAct(inMission)
    , m_CenterX(0.0f)
    , m_CenterY(0.0f)
    , m_CenterZ(0.0f)
    , m_Radius(0.0f)
    , m_Mode(RANDOM_POP_SPHERE_ON)
{
}

// Any other mode name leaves m_Mode.
// Retail: 0x06ecdb90
void CActRandomPopSphere::Parse(INIReader& reader)
{
    m_CenterX = reader.GetValueFloat(0);
    m_CenterY = reader.GetValueFloat(1);
    m_CenterZ = reader.GetValueFloat(2);
    m_Radius = reader.GetValueFloat(3);
    FixedString<0x40> modeName;
    modeName.Clear();
    modeName = reader.GetValueString(4);
    if (_stricmp(modeName.Data, "on") == 0)
    {
        m_Mode = RANDOM_POP_SPHERE_ON;
        return;
    }
    if (_stricmp(modeName.Data, "off") == 0)
        m_Mode = RANDOM_POP_SPHERE_OFF;
}

// Retail: 0x06ecdc80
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

// Retail: 0x06ece780
CActRpopAttClamp::CActRpopAttClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
{
}

// Retail: 0x06ecdb30
void CActRpopAttClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// Retail: 0x06ece7a0
bool CActRpopAttClamp::Execute()
{
    SpacePopSetAttackClamp(m_Clamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RpopTLAttacksEnabled
// ---------------------------------------------------------------------------------------

// Retail: 0x06ece7b0
CActRpopTlAttacksEnabled::CActRpopTlAttacksEnabled(CMissionScript* inMission)
    : CAct(inMission)
    , m_Enabled(0)
{
}

// Retail: 0x06ecdb30
void CActRpopTlAttacksEnabled::Parse(INIReader& reader)
{
    m_Enabled = ParseBoolSlot0(reader);
}

// Retail: 0x06ece7d0
bool CActRpopTlAttacksEnabled::Execute()
{
    SpacePopSetEncounterEnabled(m_Enabled);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Save
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec4750
CActSave::CActSave(CMissionScript* inMission)
    : CAct(inMission)
    , m_SaveTriggerID(0)
    , m_SaveType(1)
{
}

// Retail: 0x06ec47e0
void CActSave::Parse(INIReader& reader)
{
    m_SaveTriggerID = CreateID(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_SaveType = (unsigned int)reader.GetValueInt(1);
}

// Retail: 0x06ec4820
bool CActSave::Execute()
{
    m_Mission->TriggerSavePending = 1;
    m_Mission->SetSaveTriggerID(m_SaveTriggerID);
    // Retail does this lookup and discards the result.
    (void)m_Mission->GetTriggerMap().lower_bound(m_SaveTriggerID);
    FmtStr text;
    text.BeginMadLib(SAVE_MESSAGE_STRID);
    text.EndMadLib();
    pub::Player::DisplayMissionMessage(m_Mission->PlayerID, text,
                                       MISSION_MSG_OBJECTIVE, true);
    pub::Save(m_Mission->PlayerID, m_SaveType);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetVibeOfferBaseHack
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecab80
CActSetVibeOfferBaseHack::CActSetVibeOfferBaseHack(CMissionScript* inMission)
    : CAct(inMission)
    , m_BaseID(0)
{
}

// Retail: 0x06ecabc0
void CActSetVibeOfferBaseHack::Parse(INIReader& reader)
{
    m_BaseID = pub::GetNicknameID(reader.GetValueString(0));
}

// The player's reputation towards the base becomes 1.0 (SetAttitude of the
// base's vibe to the player's).
// Retail: 0x06ecabe0
bool CActSetVibeOfferBaseHack::Execute()
{
    if (m_Mission->PlayerState == nullptr)
        return true;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return true;
    int baseRep = -1;
    int playerRep = -1;
    if (pub::SpaceObj::GetSolarRep(m_BaseID, baseRep) != 0)
        return true;
    if (pub::Player::GetRep(m_Mission->PlayerID, playerRep) != 0)
        return true;
    pub::Reputation::SetAttitude(baseRep, playerRep, 1.0f);
    return true;
}

// Helpers local to this file.
namespace
{
    // Shared by Act_SetTitle and Act_SetOffer: reset, then the new mad lib.
    void ResetMadLib(FmtStr& text, unsigned int madLibID)
    {
        text.Reset();
        text.BeginMadLib(madLibID);
        text.EndMadLib();
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Act_AdjAcct
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec7ec0
CActAdjAcct::CActAdjAcct(CMissionScript* inMission)
    : CAct(inMission)
    , m_Amount(0)
{
}

// Retail: 0x06ec9ac0
void CActAdjAcct::Parse(INIReader& reader)
{
    m_Amount = reader.GetValueInt(0);
}

// Retail: 0x06ec7ef0
bool CActAdjAcct::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
    {
        unsigned int const playerID = m_Mission->PlayerState->GetPlayerID();
        pub::Player::AdjustCash(playerID, m_Amount);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_ForceLand
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8a30
CActForceLand::CActForceLand(CMissionScript* inMission)
    : CAct(inMission)
    , m_BaseID(0)
{
}

// Retail: 0x06ec8a60
void CActForceLand::Parse(INIReader& reader)
{
    FixedString<0x20> name;
    name.Clear();
    name = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, name.Data);
}

// Retail: 0x06ec8ae0
bool CActForceLand::Execute()
{
    pub::Player::ForceLand(m_Mission->PlayerID, m_BaseID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GiveNNObjs
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecad60
CActGiveNNObjs::CActGiveNNObjs(CMissionScript* inMission)
    : CAct(inMission)
{
}

// Retail: 0x06ebf6f0
void CActGiveNNObjs::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ecad80
bool CActGiveNNObjs::Execute()
{
    m_Mission->RenumberAllObjectives();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayNN / Act_PlaySoundEffect
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecd340
CActPlayNN::CActPlayNN(CMissionScript* inMission)
    : CAct(inMission)
    , m_MessageID(0)
{
}

// Retail: 0x06ecabc0
void CActPlayNN::Parse(INIReader& reader)
{
    m_MessageID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ecd370
bool CActPlayNN::Execute()
{
    pub::Player::SendNNMessage(m_Mission->PlayerID, m_MessageID);
    return true;
}

// Retail: 0x06ecd390
CActPlaySoundEffect::CActPlaySoundEffect(CMissionScript* inMission)
    : CAct(inMission)
    , m_SoundID(0)
{
}

// Retail: 0x06ecabc0
void CActPlaySoundEffect::Parse(INIReader& reader)
{
    m_SoundID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ecd3c0
bool CActPlaySoundEffect::Execute()
{
    pub::Audio::PlaySoundEffect(m_Mission->PlayerID, m_SoundID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PobjIdle
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecd4f0
CActPobjIdle::CActPobjIdle(CMissionScript* inMission)
    : CAct(inMission)
{
}

// Retail: 0x06ebf6f0
void CActPobjIdle::Parse(INIReader& /*Reader*/)
{
}

// A player who has no ship in space (docked, or dead) is not given the order.
// Retail: 0x06ecd510
bool CActPobjIdle::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    CContentPlayerShip* const ship = m_Mission->PlayerState->GetShipObject();
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_PobjIdle: player %u has no ship in space; the act "
                "does nothing\n",
                MISSION_ACT_SOURCE, __LINE__, m_Mission->PlayerID);
        return true;
    }
    pub::AI::CDirectiveIdleOp op;
    pub::AI::SubmitDirective(ship->SpaceObjID, &op);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetOffer / Act_SetTitle
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec9300
CActSetOffer::CActSetOffer(CMissionScript* inMission)
    : CAct(inMission)
    , m_OfferID(0)
{
}

// Retail: 0x06ec9ac0
void CActSetOffer::Parse(INIReader& reader)
{
    m_OfferID = (unsigned int)reader.GetValueInt(0);
}

// Retail: 0x06ec9330
bool CActSetOffer::Execute()
{
    ResetMadLib(m_Mission->MissionOffer, m_OfferID);
    if (m_Mission->MissionOffer.GetMadLibID() != 1 && m_Mission->MissionOffer.GetMadLibID() != 0)
        pub::Player::DisplayMissionMessage(m_Mission->PlayerID, m_Mission->MissionOffer,
                                           MISSION_MSG_HISTORY, true);
    m_Mission->RenumberAllObjectives();
    return true;
}

// Retail: 0x06ec9a90
CActSetTitle::CActSetTitle(CMissionScript* inMission)
    : CAct(inMission)
    , m_TitleID(0)
{
}

// Retail: 0x06ec9ac0
void CActSetTitle::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
}

// Retail: 0x06ec9ae0
bool CActSetTitle::Execute()
{
    ResetMadLib(m_Mission->MissionTitle, m_TitleID);
    m_Mission->RenumberAllObjectives();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RevertCam
// ---------------------------------------------------------------------------------------

// Retail: 0x06ece730
CActRevertCam::CActRevertCam(CMissionScript* inMission)
    : CAct(inMission)
{
}

// Retail: 0x06ebf6f0
void CActRevertCam::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ece750
bool CActRevertCam::Execute()
{
    if (pub::Player::RevertCamera(m_Mission->PlayerID) == 0)
        m_Mission->RevertStaticCam();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DebugMsg
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec7a80
CActDebugMsg::CActDebugMsg(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Text.Clear();
    m_Text = "";
}

// Retail: 0x06ec7af0
void CActDebugMsg::Parse(INIReader& reader)
{
    m_Text = reader.GetValueString(0);
}

// The text is never shown.
// Retail: 0x06ea1460
bool CActDebugMsg::Execute()
{
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableEnc / Act_EnableEnc
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8370
CActDisableEnc::CActDisableEnc(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Encounter.Clear();
    m_Encounter = "";
}

// Retail: 0x06ec83e0
void CActDisableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// Every matching [MsnRandEnc] of the mission's RandEncs; the whole list is walked.
// Retail: 0x06ec8440
bool CActDisableEnc::Execute()
{
    std::list<MissionRandEnc>::iterator it = m_Mission->RandEncs.begin();
    for (; it != m_Mission->RandEncs.end(); ++it)
    {
        if (strcmp(it->Nickname.Data, m_Encounter.Data) == 0)
            it->Enabled = 0;
    }
    return true;
}

// Retail: 0x06ec85b0
CActEnableEnc::CActEnableEnc(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Encounter.Clear();
    m_Encounter = "";
}

// Retail: 0x06ec83e0
void CActEnableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// Retail: 0x06ec8620
bool CActEnableEnc::Execute()
{
    std::list<MissionRandEnc>::iterator it = m_Mission->RandEncs.begin();
    for (; it != m_Mission->RandEncs.end(); ++it)
    {
        if (strcmp(it->Nickname.Data, m_Encounter.Data) == 0)
        {
            it->Populator->Reset(it->Params);
            it->Enabled = 1;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableTradelane / Act_DockRequest
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec84c0
CActDisableTradelane::CActDisableTradelane(CMissionScript* inMission)
    : CAct(inMission)
    , m_RingID(0)
{
}

// Retail: 0x06ecabc0
void CActDisableTradelane::Parse(INIReader& reader)
{
    m_RingID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ec84f0
bool CActDisableTradelane::Execute()
{
    pub::SpaceObj::DrainShields(m_RingID);
    return true;
}

// Retail: 0x06ec8500
CActDockRequest::CActDockRequest(CMissionScript* inMission)
    : CAct(inMission)
    , m_TargetID(0)
{
}

// Retail: 0x06ecabc0
void CActDockRequest::Parse(INIReader& reader)
{
    m_TargetID = pub::GetNicknameID(reader.GetValueString(0));
}

// Uses the first player state. A player who has no ship in space (docked, or dead) makes no
// request.
// Retail: 0x06ec8570
bool CActDockRequest::Execute()
{
    CContentPlayerState* const player = GetFirstContentPlayerState();
    if (player == nullptr)
        return false;
    CContentPlayerShip* const ship = player->GetShipObject();
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_DockRequest: player %u has no ship in space; the act "
                "does nothing\n",
                MISSION_ACT_SOURCE, __LINE__, player->GetPlayerID());
        return true;
    }
    unsigned int const shipID = ship->SpaceObjID;
    pub::SpaceObj::DockRequest(shipID, m_TargetID);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_EnableManeuver / Act_LockManeuvers
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec86a0
CActEnableManeuver::CActEnableManeuver(CMissionScript* inMission)
    : CAct(inMission)
    , m_ManeuverID(-1)
    , m_Enable(1)
{
}

// Retail: 0x06ec86d0
void CActEnableManeuver::Parse(INIReader& reader)
{
    m_ManeuverID = BehaviorTypes::GetBehaviorID(reader.GetValueString(0));
    m_Enable = reader.GetValueBool(1) ? 1 : 0;
}

// The player state is not null-checked.
// Retail: 0x06ec8710
bool CActEnableManeuver::Execute()
{
    return pub::AI::EnableManeuver(m_Mission->PlayerState->GetShipID(), m_ManeuverID,
                                    m_Enable != 0);
}

// Retail: 0x06ec5f70
CActLockManeuvers::CActLockManeuvers(CMissionScript* inMission)
    : CAct(inMission)
    , m_Lock(0)
{
}

// Retail: 0x06ecdb30
void CActLockManeuvers::Parse(INIReader& reader)
{
    m_Lock = ParseBoolSlot0(reader);
}

// The player state is not null-checked.
// Retail: 0x06ec5fa0
bool CActLockManeuvers::Execute()
{
    return pub::AI::LockManeuvers(m_Mission->PlayerState->GetShipID(), m_Lock != 0);
}

// ---------------------------------------------------------------------------------------
// Act_HostileClamp / Act_NagClamp / Act_PlayerEnemyClamp
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecaf90
CActHostileClamp::CActHostileClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(1)
{
}

// Retail: 0x06ecafc0
void CActHostileClamp::Parse(INIReader& reader)
{
    m_Clamp = reader.GetValueBool(0) ? 0 : 1;
}

// Retail: 0x06ecafe0
bool CActHostileClamp::Execute()
{
    SpacePopSetHostileClamp(m_Clamp);
    return true;
}

// Retail: 0x06ecb3f0
CActNagClamp::CActNagClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_Clamp(0)
{
}

// Retail: 0x06ecdb30
void CActNagClamp::Parse(INIReader& reader)
{
    m_Clamp = ParseBoolSlot0(reader);
}

// Retail: 0x06ecb420
bool CActNagClamp::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = m_Mission->NpcObjects.begin();
    for (; it != m_Mission->NpcObjects.end(); ++it)
        it->second->SetCommMuted(m_Clamp != 0);
    m_Mission->SetNagClamp(m_Clamp);
    return true;
}

// Retail: 0x06eccb30
CActPlayerEnemyClamp::CActPlayerEnemyClamp(CMissionScript* inMission)
    : CAct(inMission)
    , m_MinClamp(2)
    , m_MaxClamp(2)
{
}

// Retail: 0x06eccb60
void CActPlayerEnemyClamp::Parse(INIReader& reader)
{
    m_MinClamp = reader.GetValueInt(0);
    m_MaxClamp = reader.GetValueInt(1);
}

// Retail: 0x06eccb90
bool CActPlayerEnemyClamp::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    if ((m_Mission->PlayerState->GetShipID() & ID_VALUE_MASK) == 0)
        return true;
    pub::AI::SetPlayerEnemyClamp(m_Mission->PlayerState->GetShipObject()->SpaceObjID, m_MinClamp,
                                    m_MaxClamp);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_MovePlayer / Act_RemoveRTC
// ---------------------------------------------------------------------------------------

// The original constructor leaves the fields to Parse; here they start at zero.
// Retail: 0x06ecb350
CActMovePlayer::CActMovePlayer(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_RadiusSq(0.0f)
{
}

// f3 is read twice.
// Retail: 0x06ecb370
void CActMovePlayer::Parse(INIReader& reader)
{
    m_Position.x = reader.GetValueFloat(0);
    m_Position.y = reader.GetValueFloat(1);
    m_Position.z = reader.GetValueFloat(2);
    float const radius = reader.GetValueFloat(3);
    m_RadiusSq = reader.GetValueFloat(3) * radius;
}

// Retail: 0x06ecb3d0
bool CActMovePlayer::Execute()
{
    m_Mission->MovePlayer(&m_Position, m_RadiusSq);
    return true;
}

// Retail: 0x06ece170
CActRemoveRTC::CActRemoveRTC(CMissionScript* inMission)
    : CAct(inMission)
{
    m_RTCFile.Clear();
    m_RTCFile = "";
}

// Retail: 0x06ec1be0
void CActRemoveRTC::Parse(INIReader& reader)
{
    m_RTCFile = reader.GetValueString(0);
}

// Retail: 0x06ece1e0
bool CActRemoveRTC::Execute()
{
    m_Mission->RemoveRTC(&m_RTCFile);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetNNHidden / Act_SetNNObj / Act_SetNNState / Act_NNIds
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8f20
CActSetNNHidden::CActSetNNHidden(CMissionScript* inMission)
    : CAct(inMission)
    , m_Visible(0)
    , m_ObjectiveID(0)
{
    m_ObjectiveID = CreateID("");
}

// Retail: 0x06ec8fa0
void CActSetNNHidden::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    m_Visible = reader.GetValueBool(1) ? 0 : 1;
}

// Retail: 0x06ec8fe0
bool CActSetNNHidden::Execute()
{
    if (m_ObjectiveID == CreateID("all"))
    {
        m_Mission->HideAllObjectives();
        return true;
    }
    m_Mission->GetNNPath().Reset();
    return m_Mission->SetObjectiveVisible(&m_ObjectiveID, m_Visible != 0);
}

// Retail: 0x06ec9030
CActSetNNObj::CActSetNNObj(CMissionScript* inMission)
    : CAct(inMission)
    , m_ObjectiveID(0)
    , m_State(OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED)
{
    m_ObjectiveID = CreateID("");
}

// Three independent tests, not an else chain.
// Retail: 0x06ec90b0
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

// Retail: 0x06ec9150
bool CActSetNNObj::Execute()
{
    m_Mission->GetNNPath().Reset();
    m_Mission->HideAllObjectives();
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
    m_Mission->SetObjectiveVisible(&m_ObjectiveID, true);
    m_Mission->RenumberAllObjectives();
    return true;
}

// Retail: 0x06ec91a0
CActSetNNState::CActSetNNState(CMissionScript* inMission)
    : CAct(inMission)
    , m_ObjectiveID(0)
    , m_State(NN_OBJECTIVE_INACTIVE)
{
    m_ObjectiveID = CreateID("");
}

// Slot 1 is not tested for presence.
// Retail: 0x06ec9220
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

// Retail: 0x06ec92e0
bool CActSetNNState::Execute()
{
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
    return true;
}

// Retail: 0x06ecc720
CActNNIDs::CActNNIDs(CMissionScript* inMission)
    : CAct(inMission)
    , m_TextID(1)
    , m_MessageType(MISSION_MSG_OBJECTIVE_HISTORY)
{
}

// Retail: 0x06ecc750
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

// Retail: 0x06ecc7f0
bool CActNNIDs::Execute()
{
    FmtStr text;
    text.BeginMadLib((unsigned int)m_TextID);
    text.EndMadLib();
    pub::Player::DisplayMissionMessage(m_Mission->PlayerID, text,
                                       (MissionMessageType)m_MessageType, true);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayMusic
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecd120
CActPlayMusic::CActPlayMusic(CMissionScript* inMission)
    : CAct(inMission)
    , m_Cancel(0)
{
    m_Music.SpaceMusic = 0;
    m_Music.DangerMusic = 0;
    m_Music.BattleMusic = 0;
    m_Music.OverrideMusic = 0;
    m_Music.PlayOnce = 0;
    float const noFade = -1.0f;
    m_Music.FadeBits = BitCast<unsigned int>(noFade);
}

// Slots 0..3 are the track ids, 4 the fade, 5 PlayOnce.
// Retail: 0x06ecd160
void CActPlayMusic::Parse(INIReader& reader)
{
    if (reader.IsValueEmpty(0) || _stricmp(reader.GetValueString(0), "no_params") == 0)
    {
        m_Cancel = 1;
        return;
    }
    unsigned int* const ids[4] = {&m_Music.SpaceMusic, &m_Music.DangerMusic, &m_Music.BattleMusic, &m_Music.OverrideMusic};
    for (unsigned int slot = 0; slot < 4; ++slot)
    {
        if (!reader.IsValueEmpty(slot) && _stricmp(reader.GetValueString(slot), "none") != 0)
            *ids[slot] = pub::GetNicknameID(reader.GetValueString(slot));
    }
    if (!reader.IsValueEmpty(4) && _stricmp(reader.GetValueString(4), "none") != 0)
    {
        float const fade = reader.GetValueFloat(4);
        m_Music.FadeBits = BitCast<unsigned int>(fade);
    }
    if (!reader.IsValueEmpty(5) && _stricmp(reader.GetValueString(5), "none") != 0)
        m_Music.PlayOnce = reader.GetValueBool(5) ? 1 : 0;
}

// Retail: 0x06ecd310
bool CActPlayMusic::Execute()
{
    if (m_Cancel != 0)
    {
        pub::Audio::CancelMusic(m_Mission->PlayerID);
        return true;
    }
    pub::Audio::SetMusic(m_Mission->PlayerID, m_Music);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayerCanDock / Act_PlayerCanTradelane
// ---------------------------------------------------------------------------------------

// The original constructor leaves m_CanDock unset; here it starts at zero.
// Retail: 0x06ecc8b0
CActPlayerCanDock::CActPlayerCanDock(CMissionScript* inMission)
    : CAct(inMission)
    , m_CanDock(0)
{
}

// Retail: 0x06ecc910
void CActPlayerCanDock::Parse(INIReader& reader)
{
    m_CanDock = reader.GetValueBool(0) ? 1 : 0;
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); ++slot)
        m_Exceptions.push_back(pub::GetNicknameID(reader.GetValueString(slot)));
}

// Retail: 0x06eccb00
bool CActPlayerCanDock::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
        m_Mission->PlayerState->SetDockAccess(m_CanDock, &m_Exceptions);
    return true;
}

// Retail: 0x06eccbe0
CActPlayerCanTradelane::CActPlayerCanTradelane(CMissionScript* inMission)
    : CAct(inMission)
    , m_CanTradelane(1)
{
}

// Retail also calls IsValueEmpty(slot + 1) and drops the result.
// Retail: 0x06eccc50
void CActPlayerCanTradelane::Parse(INIReader& reader)
{
    m_CanTradelane = reader.GetValueBool(0) ? 1 : 0;
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); slot += 2)
    {
        TlrException pair;
        pair.FirstRingID = pub::GetNicknameID(reader.GetValueString(slot));
        pair.SecondRingID = pub::GetNicknameID(reader.GetValueString(slot + 1));
        m_Exceptions.push_back(pair);
    }
}

// Retail: 0x06ecce90
bool CActPlayerCanTradelane::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
        m_Mission->PlayerState->SetTradelaneAccess(m_CanTradelane, &m_Exceptions);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_DisableFriendlyFire
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8080
CActDisableFriendlyFire::CActDisableFriendlyFire(CMissionScript* inMission)
    : CAct(inMission)
{
}

// Retail: 0x06ec81a0
void CActDisableFriendlyFire::Parse(INIReader& reader)
{
    for (unsigned int slot = 0; !reader.IsValueEmpty(slot); ++slot)
    {
        FixedString<0x30> label;
        label = reader.GetValueString(slot);
        m_Labels.push_back(label);
    }
}

// Retail: 0x06ec8270
bool CActDisableFriendlyFire::Execute()
{
    std::list<FixedString<0x30>>::iterator it = m_Labels.begin();
    for (; it != m_Labels.end(); ++it)
    {
        bool listed = false;
        std::list<FixedString<0x30>>::const_iterator known = m_Mission->GetFriendlyFireOffLabels().begin();
        for (; known != m_Mission->GetFriendlyFireOffLabels().end(); ++known)
        {
            if (strcmp(known->Data, it->Data) == 0)
            {
                listed = true;
                break;
            }
        }
        if (!listed)
            m_Mission->AddFriendlyFireOffLabel(*it);
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetInitialPlayerPos
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecd990
CActSetInitialPlayerPos::CActSetInitialPlayerPos(CMissionScript* inMission)
    : CAct(inMission)
    , m_Orientation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f)
    , m_Position{0.0f, 0.0f, 0.0f}
{
}

// Retail: 0x06ecd9e0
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

// Retail: 0x06ecdad0
bool CActSetInitialPlayerPos::Execute()
{
    if (pub::Player::SetInitialPos(m_Mission->PlayerID, m_Position) == 0)
        pub::Player::SetInitialOrnt(m_Mission->PlayerID, m_Orientation);
    return true;
}

// =======================================================================================
// Objects, formations and scripts
// =======================================================================================

// ---------------------------------------------------------------------------------------
// Act_AdjHealth
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec4e50
CActAdjHealth::CActAdjHealth(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Delta(0.0f)
{
}

// Retail: 0x06ec4ec0
void CActAdjHealth::Parse(INIReader& reader)
{
    m_FormationID = CreateID(reader.GetValueString(0));
    m_Delta = reader.GetValueFloat(1);
}

// The upper bound is re-read each pass; the clamp lets NaN through. Retail also looks up the
// member's mission name into a local nothing reads; it has no side effect, so the port omits it.
// Retail: 0x06ec4f00
bool CActAdjHealth::Execute()
{
    std::map<unsigned int, float> healths;
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->LabelObjects.upper_bound(m_FormationID))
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

// Retail: 0x06ec51f0
CActCallThorn::CActCallThorn(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Mode(0)
{
    m_Target.Clear();
    m_Target = "";
    m_Script.Clear();
    m_Script = "";
}

// The position is read as integers, in the order 3, 2, 1.
// Retail: 0x06ec52e0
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

// With a live player the cutscene also makes the ship invincible and mutes the
// nags, the NPCs and GCS.
// Retail: 0x06ec54b0
bool CActCallThorn::Execute()
{
    unsigned int const targetID = m_Mission->GetLabelObjectID(&m_Target);
    if ((targetID & ID_VALUE_MASK) == 0)
        return false;
    int const scriptMode = m_Mode;
    pub::SpaceObj::RequestSpaceScript(targetID, m_Position, scriptMode, m_Mission->PlayerID,
                                      m_Script.Data);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    m_Mission->SetCutsceneActive(1);
    unsigned int const shipID = m_Mission->PlayerState->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0)
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->SetNagClamp(1);
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = m_Mission->NpcObjects.begin();
    for (; it != m_Mission->NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(1);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Cloak
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec5660
CActCloak::CActCloak(CMissionScript* inMission)
    : CAct(inMission)
    , m_Cloak(0)
{
    m_Formation.Clear();
}

// Retail: 0x06ec5690
void CActCloak::Parse(INIReader& reader)
{
    m_Formation = reader.GetValueString(0);
    m_Cloak = reader.GetValueBool(1) ? 1 : 0;
}

// The member's mission name is tracked in the mission's DecloakedNames (first match wins).
// Retail: 0x06ec5700
bool CActCloak::Execute()
{
    unsigned int const key = CreateID(m_Formation.Data);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    while (member != m_Mission->LabelObjects.upper_bound(key))
    {
        FixedString<0x30> const name = m_Mission->GetMissionObjectName(&member->second);
        std::list<FixedString<0x30>>::iterator listed = m_Mission->DecloakedNames.begin();
        bool listedFlag = false;
        while (listed != m_Mission->DecloakedNames.end())
        {
            if (strcmp(listed->Data, name.Data) == 0)
            {
                listedFlag = true;
                break;
            }
            ++listed;
        }
        if (m_Cloak != 0)
        {
            if (listedFlag)
                m_Mission->DecloakedNames.erase(listed);
        }
        else if (!listedFlag)
        {
            m_Mission->DecloakedNames.push_back(name);
        }

        pub::SpaceObj::EQInfo info;
        memset(&info, 0, sizeof(info));
        info.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        info.EquipID = m_Cloak;
        pub::SpaceObj::ActivateEquipment(member->second, &info);
        ++member;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_LockDock
// ---------------------------------------------------------------------------------------

// The original constructor leaves m_Mode unset (see the header).
// Retail: 0x06ec5cb0
CActLockDock::CActLockDock(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(-1)
{
    m_Target.Clear();
    m_Gate.Clear();
    m_Target = "";
    m_Gate = "";
}

// Retail: 0x06ec5d60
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

// Even "Everyone" locks for the mission player only.
// Retail: 0x06ec5e60
bool CActLockDock::Execute()
{
    unsigned int const gateID = pub::GetNicknameID(m_Gate.Data);
    unsigned int const noPlayer = 0;
    if (strcmp(m_Target.Data, "Player") == 0)
    {
        unsigned int const playerID = m_Mission->PlayerID;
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
    if (strcmp(m_Target.Data, "Everyone") != 0)
        return true;

    unsigned int const playerID = m_Mission->PlayerID;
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

// Retail: 0x06ec7f20
CActDestroy::CActDestroy(CMissionScript* inMission)
    : CAct(inMission)
    , m_DestroyMode(DESTROY_FUSE)
{
    m_Label.Clear();
    m_Label = "";
}

// Retail: 0x06ec7f90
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

// Retail: 0x06ec8050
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

// Retail: 0x06ec58a0
CActLightFuse::CActLightFuse(CMissionScript* inMission)
    : CAct(inMission)
    , m_Delay(0.0f)
{
    m_Label.Clear();
    m_Label = "";
    m_Fuse.Clear();
    m_Fuse = "";
}

// Retail: 0x06ec5960
void CActLightFuse::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Fuse = reader.GetValueString(1);
    if (!reader.IsValueEmpty(2))
        m_Delay = reader.GetValueFloat(2);
}

// Retail: 0x06ec5a40
bool CActLightFuse::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    pub::SpaceObj::LightFuse(objectID, m_Fuse.Data, m_Delay);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_AddAmbient / Act_RemoveAmbient
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec7b50
CActAddAmbient::CActAddAmbient(CMissionScript* inMission)
    : CAct(inMission)
    , m_Handle(-1)
    , m_RoomID(0)
    , m_BaseID(0)
{
    m_Path.Clear();
}

// Retail: 0x06ec7b90
void CActAddAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, reader.GetValueString(2));
    m_RoomID = pub::GF::FindLocation(m_BaseID, reader.GetValueString(1));
}

// The scene is appended to the mission's AmbientScenes.
// Retail: 0x06ec7c30
bool CActAddAmbient::Execute()
{
    AmbientScriptDescription desc;
    desc.RoomID = m_RoomID;
    desc.ScriptID = 1;
    desc.Flags = 0;
    desc.Name = m_Path.Data;
    desc.Filter = m_Mission->PlayerID;
    m_Handle = (int)pub::GF::AmbientScriptCreate(desc);
    MissionAmbientScene scene;
    scene.Path = m_Path;
    scene.Handle = m_Handle;
    scene.RoomID = m_RoomID;
    scene.BaseID = m_BaseID;
    m_Mission->AmbientScenes.push_back(scene);
    return true;
}

// Retail: 0x06ece1f0
CActRemoveAmbient::CActRemoveAmbient(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Path.Clear();
}

// Retail: 0x06ec1be0
void CActRemoveAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
}

// Only the first matching scene of AmbientScenes.
// Retail: 0x06ece220
bool CActRemoveAmbient::Execute()
{
    std::list<MissionAmbientScene>::iterator it = m_Mission->AmbientScenes.begin();
    for (; it != m_Mission->AmbientScenes.end(); ++it)
    {
        if (_stricmp(it->Path.Data, m_Path.Data) != 0)
            continue;
        unsigned long sceneHandle = (unsigned long)it->Handle;
        pub::GF::AmbientScriptDestroy(&sceneHandle);
        m_Mission->AmbientScenes.erase(it);
        return true;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_AddRTC
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec7cd0
CActAddRTC::CActAddRTC(CMissionScript* inMission)
    : CAct(inMission)
    , m_Repeatable(0)
{
    m_Path.Clear();
    m_Path = "";
}

// Retail: 0x06ec7d40
void CActAddRTC::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1) && _stricmp(reader.GetValueString(1), "repeatable") == 0)
        m_Repeatable = 1;
}

// StartRTCScript starts the record, which is then added to the mission's RTC list.
// Retail: 0x06ec7de0
bool CActAddRTC::Execute()
{
    MissionRTC record;
    record.Path = m_Path;
    record.Repeatable = m_Repeatable;
    m_Mission->StartRTCScript(&record);
    m_Mission->AddRTCScript(record);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PilotParams
// ---------------------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // The flee mode names of Act_PilotParams: 10 {name, value} pairs, null names skipped.
    struct FleeModeName
    {
        char const* Name;
        int Value;
    };
    FleeModeName const g_FleeModeNames[10] = {
        {"no_flee", 0}, {"normal_flee", 1}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0},
        {nullptr, 0}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0},
    };
} // namespace

// The original constructor leaves m_FleeMode unset; here it starts at zero.
// Retail: 0x06ecd3e0
CActPilotParams::CActPilotParams(CMissionScript* inMission)
    : CAct(inMission)
    , m_FleeMode(0)
{
    m_Label.Clear();
}

// A miss leaves m_FleeMode.
// Retail: 0x06ecd410
void CActPilotParams::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    char const* const mode = reader.GetValueString(1);
    for (int index = 0; index < 10; ++index)
    {
        if (g_FleeModeNames[index].Name == nullptr)
            continue;
        if (_stricmp(mode, g_FleeModeNames[index].Name) == 0)
        {
            m_FleeMode = g_FleeModeNames[index].Value;
            return;
        }
    }
}

// Retail: 0x06ecd4c0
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

// Retail: 0x06ecd560
CActPopUpDialog::CActPopUpDialog(CMissionScript* inMission)
    : CAct(inMission)
    , m_TitleID(1)
    , m_TextID(1)
    , m_Buttons(0)
{
}

// Retail: 0x06ecd5a0
void CActPopUpDialog::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
    m_TextID = (unsigned int)reader.GetValueInt(1);
    if (reader.IsValueEmpty(2))
        return;
    FixedString<0x40> kind;
    kind.Clear();
    kind = reader.GetValueString(2);
    if (_stricmp(kind.Data, "YES_NO") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO;
        return;
    }
    if (_stricmp(kind.Data, "YES_NO_LATER") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO | POP_UP_BUTTON_LATER;
        return;
    }
    if (_stricmp(kind.Data, "CLOSE") == 0)
        m_Buttons = POP_UP_BUTTON_CLOSE;
}

// Retail: 0x06ecd6a0
bool CActPopUpDialog::Execute()
{
    FmtStr title;
    title.BeginMadLib(m_TitleID);
    title.EndMadLib();
    FmtStr text;
    text.BeginMadLib(m_TextID);
    text.EndMadLib();
    pub::Player::PopUpDialog(m_Mission->PlayerID, title, text, m_Buttons);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetPriority
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecd7d0
CActSetPriority::CActSetPriority(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Priority(SCRIPT_PRIORITY_ALWAYS_EXECUTE)
{
}

// Retail: 0x06ecd840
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

// The upper bound is re-walked each pass.
// Retail: 0x06ecd8b0
bool CActSetPriority::Execute()
{
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->LabelObjects.upper_bound(m_FormationID))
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

// Retail: 0x06ec8b50
CActSetFlee::CActSetFlee(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(SET_FLEE_CLEAR)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Distance(0.0f)
    , m_Dock(0)
{
    m_Npc.Clear();
    m_Target.Clear();
}

// SET_POS reads the position in the order 4, 3, 2.
// Retail: 0x06ec8b90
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
        m_Dock = reader.GetValueBool(6) ? 1 : 0;
        return;
    }
    if (m_Mode == SET_FLEE_OBJECT)
    {
        m_Target = reader.GetValueString(2);
        m_Distance = reader.GetValueFloat(3);
        m_Dock = reader.GetValueBool(4) ? 1 : 0;
    }
}

// Retail: 0x06ec8d40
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
            ship->SetFleeObject(&targetID, &m_Distance, m_Dock != 0);
        return true;
    }
    if (m_Mode == SET_FLEE_CLEAR)
        ship->ClearFlee();
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetLifeTime
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec8dd0
CActSetLifeTime::CActSetLifeTime(CMissionScript* inMission)
    : CAct(inMission)
    , m_LifeTime(1.0f)
{
    m_Label.Clear();
}

// Retail: 0x06ec8e00
void CActSetLifeTime::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_LifeTime = reader.GetValueFloat(1);
}

// The named NPC, else every NPC of NpcObjects carrying the label.
// Retail: 0x06ec8e70
bool CActSetLifeTime::Execute()
{
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Label);
    if (named != nullptr)
    {
        named->Longevity = m_LifeTime;
        named->LifeTime = m_LifeTime;
        return true;
    }
    unsigned int const labelID = CreateID(m_Label.Data);
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = m_Mission->NpcObjects.begin();
    for (; it != m_Mission->NpcObjects.end(); ++it)
    {
        CContentNpcShip* const ship = it->second;
        if (ship->HasLabel(labelID))
        {
            ship->Longevity = m_LifeTime;
            ship->LifeTime = m_LifeTime;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_GiveMB / Act_GiveObjList
// ---------------------------------------------------------------------------------------

// Retail: 0x06ecac70
CActGiveMb::CActGiveMb(CMissionScript* inMission)
    : CAct(inMission)
    , m_ListID(0)
{
    m_Npc.Clear();
}

// Retail: 0x06ecae40
void CActGiveMb::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// On an empty list retail still writes the Ship field through the list head's unset value;
// the port skips both writes.
// Retail: 0x06ecace0
bool CActGiveMb::Execute()
{
    CContentNpcShip* const ship = m_Mission->FindNpcByName(&m_Npc);
    if (ship == nullptr)
        return true;
    std::map<unsigned int, MissionMetaBehaviorList>::const_iterator meta =
        m_Mission->MetaBehaviors.find(m_ListID);
    if (meta == m_Mission->MetaBehaviors.end())
        return true;
    ship->CancelDirectives();
    std::list<CMetaBehavior*> const& items = meta->second.Items;
    if (items.empty())
        return true;
    CMetaBehavior* const first = items.front();
    first->Ship = ship;
    ship->SetGuideFromDesc(first, true);
    first->Ship = nullptr;
    return true;
}

// Retail: 0x06ecad90
CActGiveObjList::CActGiveObjList(CMissionScript* inMission)
    : CAct(inMission)
    , m_ListID(0)
{
    m_Npc.Clear();
    m_Npc = "";
}

// Retail: 0x06ecae40
void CActGiveObjList::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// Retail: 0x06ecaec0
bool CActGiveObjList::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Npc);
    CContentShipBase* ship = named;
    if (ship == nullptr)
    {
        if (_stricmp("Player", m_Npc.Data) != 0)
            return true;
        ship = m_Mission->PlayerState->GetShipObject();
        if (ship == nullptr)
            return true;
    }
    std::map<unsigned int, MissionDirectiveList>::const_iterator it = m_Mission->ObjLists.find(m_ListID);
    if (it == m_Mission->ObjLists.end())
        return true;
    // Only an NPC (the player's own ship id matches) reaches the guide call.
    if (ship->SpaceObjID != m_Mission->PlayerState->GetShipID())
        static_cast<CContentNpcShip*>(ship)->SetGuide(nullptr, true, false);
    ship->SetDirectives(&it->second.Items, 0);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_Invulnerable
// ---------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    unsigned int const PLAYER_LABEL_ID = CreateID("Player");
} // namespace

// Retail: 0x06ecb000
CActInvulnerable::CActInvulnerable(CMissionScript* inMission)
    : CAct(inMission)
    , m_Invulnerable(0)
    , m_PlayerCanDamage(0)
    , m_MaxHPLoss(0.0f)
{
    m_Label.Clear();
}

// Retail: 0x06ecb030
void CActInvulnerable::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Invulnerable = reader.GetValueBool(1) ? 1 : 0;
    if (!reader.IsValueEmpty(2))
        m_PlayerCanDamage = reader.GetValueBool(2) ? 1 : 0;
    if (!reader.IsValueEmpty(3))
        m_MaxHPLoss = reader.GetValueFloat(3);
}

// Formation members are tracked in the mission's Invulnerables by mission name (first hit);
// the upper bound is re-taken each pass. An empty range falls back to a system object of that
// name.
// Retail: 0x06ecb0d0
bool CActInvulnerable::Execute()
{
    unsigned int const key = CreateID(m_Label.Data);
    if (key == PLAYER_LABEL_ID)
    {
        if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
            return true;
        pub::SpaceObj::SetInvincible(m_Mission->PlayerState->GetShipID(), m_Invulnerable != 0,
                                     m_PlayerCanDamage != 0, m_MaxHPLoss);
        return true;
    }

    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    if (member == m_Mission->LabelObjects.upper_bound(key))
    {
        if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
            return true;
        CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
        if (system == nullptr)
            return true;
        unsigned int const objectID = system->FindObjectIDByName(&m_Label, m_Mission->ControllerID);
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
        std::list<MissionInvulnerable>::iterator listed = m_Mission->Invulnerables.begin();
        for (; listed != m_Mission->Invulnerables.end(); ++listed)
        {
            if (strcmp(listed->Nickname.Data, name.Data) == 0)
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
                record.Nickname = name;
                record.MaxHPLoss = m_MaxHPLoss;
                record.PlayerCanDamage = m_PlayerCanDamage;
                m_Mission->Invulnerables.push_back(record);
            }
        }
        else if (listedFlag)
        {
            m_Mission->Invulnerables.erase(listed);
        }
        // Retail makes the lookup and drops the result.
        if (result != 0)
            (void)m_Mission->FindNpcByID(&member->second);
        ++member;
    } while (member != m_Mission->LabelObjects.upper_bound(key));
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_MarkObj
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec5fc0
CActMarkObj::CActMarkObj(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(0)
{
    m_Label.Clear();
    m_Label = "";
}

// Retail: 0x06ec6050
void CActMarkObj::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Mode = reader.GetValueInt(1);
}

// Lower bound == end: retail guards the call by testing the end iterator's mapped word, the
// multimap head node's uninitialised value (a retail bug: heap garbage); on zero it returns
// false without the call. The port takes the nonzero case, which puts the name on the
// [MarkObj] list so a later-spawned NPC is marked on creation.
// Otherwise each member's name comes from the NPC, solar or loot lookup; an unset member id
// makes the result false.
// Retail: 0x06ec60c0
bool CActMarkObj::Execute()
{
    bool result = true;
    unsigned int const key = CreateID(m_Label.Data);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    if (member == m_Mission->LabelObjects.end())
    {
        unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
        m_Mission->MarkMissionObject(objectID, m_Mode, m_Label);
        return true;
    }
    if (member == m_Mission->LabelObjects.upper_bound(key))
        return true;

    do
    {
        FixedString<0x30> name;
        name.Clear();
        CContentNpcShip* const npc = m_Mission->FindNpcByID(&member->second);
        if (npc != nullptr)
        {
            name = npc->Nickname.Data;
        }
        else
        {
            MissionSolar* const solar = m_Mission->FindSolarByID(&member->second);
            if (solar != nullptr)
            {
                name = solar->Nickname.Data;
            }
            else
            {
                MissionLoot* const loot = m_Mission->FindLootByID(&member->second);
                if (loot != nullptr)
                    name = loot->Nickname.Data;
            }
        }
        if ((member->second & ID_VALUE_MASK) != 0)
            m_Mission->MarkMissionObject(member->second, m_Mode, name);
        else
            result = false;
        ++member;
    } while (member != m_Mission->LabelObjects.upper_bound(key));
    return result;
}

// ---------------------------------------------------------------------------------------
// Act_Jumper
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec5a90
CActJumper::CActJumper(CMissionScript* inMission)
    : CAct(inMission)
    , m_LabelID(0)
    , m_Jumper(0)
{
}

// Retail: 0x06ec5b00
void CActJumper::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    m_Jumper = reader.GetValueBool(1) ? 1 : 0;
}

// Every labelled NPC with a [MsnShip] slot; jumpers are tracked in the mission's Jumpers.
// Retail: 0x06ec5b40
bool CActJumper::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = m_Mission->NpcObjects.begin();
    for (; it != m_Mission->NpcObjects.end(); ++it)
    {
        CContentNpcShip* const npc = it->second;
        if (!npc->HasLabel(m_LabelID))
            continue;
        CMissionShip* const ship = m_Mission->FindMissionShip(&npc->Nickname);
        if (ship == nullptr)
            continue;
        ship->Jumper = m_Jumper;
        if (m_Jumper != 0)
        {
            FixedString<0x30> name;
            name.Clear();
            name = npc->Nickname.Data;
            if (m_Mission->FindJumperNpc(&name) == nullptr)
            {
                MissionJumper jumper;
                jumper.Npc = npc;
                jumper.State = JUMPER_IN_SYSTEM;
                m_Mission->Jumpers.push_back(jumper);
            }
        }
        else
        {
            unsigned int const objectID = npc->SpaceObjID;
            m_Mission->RemoveJumperNpc(&objectID);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SendComm
// ---------------------------------------------------------------------------------------

// Retail does not write the costume's accessory slots; the port zeroes them.
// Retail: 0x06ec4910
CActSendComm::CActSendComm(CMissionScript* inMission)
    : CAct(inMission)
    , m_TextID(0)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_Duration(-1)
{
    m_Sender.Clear();
    m_Sender = "";
    m_Receiver.Clear();
    m_Receiver = "";
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// The accessory count is bounded at 8 (retail has no bound). A "Player" receiver adds the
// costume, or without slot 6 the sender's, to the mission's dialog costumes.
// Retail: 0x06ec49f0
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
                m_SpeakerCostume.PartIDs[0] =
                    (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), 1);
            else
                m_SpeakerCostume.PartIDs[0] = 0;
            m_SpeakerCostume.PartIDs[1] =
                (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(7), 0);
            int index = 8;
            // Retail stores every further value, so a ninth accessory overwrites
            // AccessoryCount and the next ones land past the costume; the port stops at the
            // eight AccessoryIDs.
            while (!reader.IsValueEmpty(index) && m_SpeakerCostume.AccessoryCount < 8)
            {
                m_SpeakerCostume.AccessoryIDs[m_SpeakerCostume.AccessoryCount] =
                    (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
                ++m_SpeakerCostume.AccessoryCount;
                ++index;
            }
            if (_stricmp(m_Receiver.Data, "Player") == 0)
                m_Mission->AddDialogCostume(&m_SpeakerCostume);
        }
    }
    if (reader.IsValueEmpty(6) && _stricmp(m_Receiver.Data, "Player") == 0)
    {
        Costume* const npcCostume = m_Mission->GetMissionCostume(&m_Sender);
        if (npcCostume != nullptr)
            m_Mission->AddDialogCostume(npcCostume);
    }
}

// Retail's 1.0f duration needs the receiver to be the player's ship with a masked id of 0,
// which is kept as is.
// Retail: 0x06ec4cf0
bool CActSendComm::Execute()
{
    bool result = true;
    unsigned int const senderID = m_Mission->GetLabelObjectID(&m_Sender);
    bool anyone = false;
    if (_stricmp(m_Receiver.Data, "anyone") == 0)
        anyone = true;
    unsigned int const receiverID = m_Mission->GetLabelObjectID(&m_Receiver);
    unsigned int const senderMasked = senderID & ID_VALUE_MASK;
    if (senderMasked == 0)
        result = false;
    unsigned int const receiverMasked = receiverID & ID_VALUE_MASK;
    if (receiverMasked == 0 && !anyone)
        result = false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return result;
    if (senderMasked == 0)
        return result;
    if (receiverMasked == 0 && !anyone)
        return result;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return result;

    float commDuration = 0.5f;
    if (m_Duration != -1)
        commDuration = (float)m_Duration;
    else if (receiverID == m_Mission->PlayerState->GetShipID() && receiverMasked == 0)
        commDuration = 1.0f;

    if (m_SpeakerCostume.PartIDs[0] != 0)
        system->SendComm(senderID, receiverID, m_TextID, m_VoiceID, m_CaptionIDs, &m_SpeakerCostume,
                         commDuration);
    else
        system->SendComm(senderID, receiverID, m_TextID, 0, 0, nullptr, commDuration);
    return result;
}

// ---------------------------------------------------------------------------------------
// Act_EtherComm
// ---------------------------------------------------------------------------------------

// Retail does not write the costume's accessory slots; the port zeroes them.
// Retail: 0x06ec8730
CActEtherComm::CActEtherComm(CMissionScript* inMission)
    : CAct(inMission)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_TextID(0)
    , m_Duration(-1)
{
    m_Receiver.Clear();
    m_Receiver = "";
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// The accessory count is bounded at 8 (retail has no bound). AddDialogCostume adds the
// costume to the mission's dialog costumes.
// Retail: 0x06ec87c0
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
        m_SpeakerCostume.PartIDs[0] =
            (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(5), 1);
    else
        m_SpeakerCostume.PartIDs[0] = 0;
    m_SpeakerCostume.PartIDs[1] =
        (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), 0);
    int index = 7;
    // Retail stores every further value, so a ninth accessory overwrites
    // AccessoryCount and the next ones land past the costume; the port stops at the eight
    // AccessoryIDs.
    while (!reader.IsValueEmpty(index) && m_SpeakerCostume.AccessoryCount < 8)
    {
        m_SpeakerCostume.AccessoryIDs[m_SpeakerCostume.AccessoryCount] =
            (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
        ++m_SpeakerCostume.AccessoryCount;
        ++index;
    }
    m_Mission->AddDialogCostume(&m_SpeakerCostume);
}

// Retail: 0x06ec8990
bool CActEtherComm::Execute()
{
    unsigned int const receiverID = m_Mission->GetLabelShipID(&m_Receiver);
    float commDuration = 0.5f;
    if (m_Duration != -1)
    {
        commDuration = (float)m_Duration;
    }
    else if (FindContentPlayerState(m_Mission->PlayerID) != nullptr &&
             receiverID == m_Mission->PlayerState->GetShipID() && (receiverID & ID_VALUE_MASK) == 0)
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

// Retail leaves m_Orientation unset; the port zeroes it.
// Retail: 0x06ec93a0
CActSetOrient::CActSetOrient(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Label.Clear();
    m_Orientation.w = 0.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// Retail: 0x06ec93d0
void CActSetOrient::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Orientation.w = reader.GetValueFloat(1);
    m_Orientation.x = reader.GetValueFloat(2);
    m_Orientation.y = reader.GetValueFloat(3);
    m_Orientation.z = reader.GetValueFloat(4);
}

// Retail: 0x06ec9470
bool CActSetOrient::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    Vector position;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(objectID, position, currentOrientation);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return true;
    Matrix rotation;
    ContentMathEngine()->QuaternionToMatrix(rotation, m_Orientation);
    Matrix newOrientation;
    newOrientation = rotation;
    unsigned int const systemID = system->GetSystemID();
    RelocateShip(&objectID, &systemID, &position, &newOrientation);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RelocateForm / Act_RelocateShip
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The unit quaternion of the relocation, static camera and spawn Parses: 1.0 over the root
    // of the sum of squares (x87, in double: W*W + X*X + Y*Y + Z*Z in that order), each part
    // times it.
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

    // The Parse shared by Act_RelocateForm / Act_RelocateShip. Values are read from the
    // highest slot down.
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
} // namespace

// Retail: 0x06ecdce0
CActRelocateForm::CActRelocateForm(CMissionScript* inMission)
    : CAct(inMission)
{
    m_Label.Clear();
    TransformSetIdentity(m_Placement);
}

// Retail: 0x06ecdd30
void CActRelocateForm::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// GetSlotTransform's result is not tested; the port's outputs start at zero where retail's
// are indeterminate.
// Retail: 0x06ecdea0
bool CActRelocateForm::Execute()
{
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Label);
    if (npc == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, npc->GetFormationID());
    Formation const* const formation = npc->GetFormation();
    std::vector<CContentShipBase*>::iterator it = members.begin();
    for (; it != members.end(); ++it)
    {
        CContentShipBase* const member = *it;
        Vector slotPosition;
        slotPosition = {0.0f, 0.0f, 0.0f};
        Matrix slotOrientation;
        memset(&slotOrientation, 0, sizeof(slotOrientation));
        formation->GetSlotTransform(member->GetFormationSlot(), &slotPosition, &slotOrientation);
        Vector worldPosition;
        ContentMathEngine()->TransformXform(worldPosition, m_Placement, slotPosition);
        Matrix worldRotation;
        ContentMathEngine()->MulMatrix(worldRotation, m_Placement.rotation, slotOrientation);
        Vector position;
        position = worldPosition;
        Matrix orientation;
        orientation = worldRotation;
        unsigned int const systemID = m_Mission->PlayerState->GetSystemRecord()->GetSystemID();
        unsigned int const shipID = member->SpaceObjID;
        RelocateShip(&shipID, &systemID, &position, &orientation);
    }
    return true;
}

// Retail: 0x06ece060
CActRelocateShip::CActRelocateShip(CMissionScript* inMission)
    : CAct(inMission)
{
    TransformSetIdentity(m_Placement);
    m_Label.Clear();
    m_Label = "";
}

// Retail: 0x06ecdd30
void CActRelocateShip::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// The player's system record is not tested.
// Retail: 0x06ece100
bool CActRelocateShip::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    unsigned int const systemID = m_Mission->PlayerState->GetSystemRecord()->GetSystemID();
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

// Types and helpers local to this file.
namespace
{
    // The pub::CCargoEnumerator of Act_RemoveCargo: the first matching item.
    struct CCargoGoodFinder : public pub::CCargoEnumerator
    {
        void NotifyCargo(unsigned int const& inGoodID, int count, unsigned short id) override
        {
            (void)count;
            if (GoodID != inGoodID || Found != 0)
                return;
            SubObjID = id;
            Found = 1;
        }

        unsigned int GoodID = 0;
        unsigned char Found = 0;
        unsigned short SubObjID = 0;      // Execute starts it at SUBOBJ_ID_NONE
    };
} // namespace

// Retail: 0x06ece2a0
CActRemoveCargo::CActRemoveCargo(CMissionScript* inMission)
    : CAct(inMission)
    , m_Count(1)
{
    m_Loot.Clear();
}

// Retail: 0x06ece2d0
void CActRemoveCargo::Parse(INIReader& reader)
{
    m_Loot = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1))
        m_Count = reader.GetValueInt(1);
}

// Retail: 0x06ece350
bool CActRemoveCargo::Execute()
{
    unsigned int lootID = m_Mission->GetLootID(&m_Loot);
    MissionLoot* const record = m_Mission->FindLootByID(&lootID);
    if (record == nullptr)
        return true;
    unsigned int goodID = 0;
    pub::TranslateArchToGood(record->Info.EquipArchID, goodID);
    CCargoGoodFinder finder;
    finder.GoodID = goodID;
    finder.Found = 0;
    finder.SubObjID = SUBOBJ_ID_NONE;
    pub::Player::EnumerateCargo(m_Mission->PlayerID, finder);
    if ((finder.SubObjID & ID_VALUE_MASK) == 0)
        return true;
    pub::Player::RemoveCargo(m_Mission->PlayerID, finder.SubObjID,
                             (unsigned int)m_Count);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_RepChangeRequest
// ---------------------------------------------------------------------------------------

// Retail: 0x06ece430
CActRepChangeRequest::CActRepChangeRequest(CMissionScript* inMission)
    : CAct(inMission)
    , m_Shown(0)
    , m_Armed(0)
    , m_SystemID(0)
{
}

// The value index the group list of Act_RepChangeRequest stops before (value 0 is the system,
// so at most 49 groups).
constexpr int REP_CHANGE_VALUE_LIMIT = 50;

// At most 49 groups.
// Retail: 0x06ece4c0
void CActRepChangeRequest::Parse(INIReader& reader)
{
    pub::GetSystemID(m_SystemID, reader.GetValueString(0));
    int index = 1;
    if (!reader.IsValueEmpty(index))
    {
        while (index < REP_CHANGE_VALUE_LIMIT)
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

// Retail: 0x06ece590
bool CActRepChangeRequest::Execute()
{
    m_Mission->SetRepPopUp(m_Shown, m_Armed, m_SystemID, m_Groups);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_StaticCam
// ---------------------------------------------------------------------------------------

// Retail: 0x06ece960
CActStaticCam::CActStaticCam(CMissionScript* inMission)
    : CAct(inMission)
    , m_Fov(0.0f)
    , m_Aspect(0.0f)
{
    TransformSetIdentity(m_Camera);
}

// The quaternion is read from slot 6 down.
// Retail: 0x06ece9b0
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

// The same cutscene clamps as Act_CallThorn.
// Retail: 0x06eceae0
bool CActStaticCam::Execute()
{
    if (pub::Player::SetCamera(m_Mission->PlayerID, m_Camera, m_Fov, m_Aspect) != 0)
        return true;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    m_Mission->SetCutsceneActive(1);
    unsigned int const shipID = m_Mission->PlayerState->GetShipID();
    if ((shipID & ID_VALUE_MASK) != 0)
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->SetNagClamp(1);
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = m_Mission->NpcObjects.begin();
    for (; it != m_Mission->NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(1);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_NNPath
// ---------------------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // The pub::System::CSysObjEnumerator of Act_NNPath: the position of the first system
    // object with the label.
    struct CNNPathObjectFinder : public pub::System::CSysObjEnumerator
    {
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (m_Found != 0)
                return true;
            if (_stricmp(object->Nickname, m_Label.Data) != 0)
                return true;
            m_Position = object->Pos;
            m_Found = 1;
            return false;
        }

        void SetLabel(FixedString<0x30> const& value) { m_Label = value; }
        Vector const& GetPosition() const { return m_Position; }
        bool IsFound() const { return m_Found != 0; }
        void SetFound(unsigned char value) { m_Found = value; }

    private:
        FixedString<0x30> m_Label;
        Vector m_Position;
        unsigned char m_Found = 0;
    };
} // namespace

// Retail leaves m_Position, m_TravelIDs and m_TargetIDs unset; the port zeroes them.
// Retail: 0x06ecc3f0
CActNNPath::CActNNPath(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_SystemID(0)
    , m_TravelIDs(0)
    , m_TargetIDs(0)
{
    m_Label.Clear();
}

// A position form (slots 2..5) or a label form (s2, system s3).
// Retail: 0x06ecc420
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
    finder.SetLabel(m_Label);
    finder.SetFound(0);
    if (pub::System::EnumerateObjects(m_SystemID, finder) != 0)
        return;
    if (finder.IsFound())
    {
        m_Position = finder.GetPosition();
        return;
    }
    m_Position = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06ecc610
bool CActNNPath::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return false;
    MissionNNPath& path = m_Mission->GetNNPath();
    path.Reset();
    path.m_Position = m_Position;
    path.m_Mission = m_Mission;
    path.m_TravelIDs = m_TravelIDs;
    path.m_TargetIDs = m_TargetIDs;
    path.m_SystemID = (m_SystemID & ID_VALUE_MASK) != 0 ? m_SystemID : system->GetSystemID();
    if (m_Label.Length != 0)
        path.m_Label = m_Label.Data;
    path.m_State = 1;
    path.m_Active = 1;
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_PlayerForm
// ---------------------------------------------------------------------------------------

// Retail leaves m_Formation unset; the port starts it null.
// Retail: 0x06eccec0
CActPlayerForm::CActPlayerForm(CMissionScript* inMission)
    : CAct(inMission)
    , m_Formation(nullptr)
{
    m_Npc.Clear();
    m_Npc = "";
}

// Retail: 0x06eccf30
void CActPlayerForm::Parse(INIReader& reader)
{
    unsigned int const formationID = CreateID(reader.GetValueString(0));
    m_Formation = FindFormation(&formationID);
    m_Npc = reader.GetValueString(1);
}

// The player's ship and the named NPC form the formation. A player with no ship in space
// (docked, or dead), or an NPC the mission has not created or that is gone, forms none.
// Retail: 0x06eccfc0
bool CActPlayerForm::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return true;
    CContentPlayerShip* const playerShip = m_Mission->PlayerState->GetShipObject();
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Npc);
    if (playerShip == nullptr || npc == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_PlayerForm with %s: %s has no ship in space; the act "
                "does nothing\n",
                MISSION_ACT_SOURCE, __LINE__, m_Npc.Data,
                playerShip == nullptr ? "the player" : "the NPC");
        return true;
    }
    std::list<CContentShipBase*> ships;
    ships.push_back(playerShip);
    ships.push_back(npc);
    FormFormation(&ships, m_Formation, false);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_SetRep / Act_SetShipAndLoadout
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec9620
CActSetRep::CActSetRep(CMissionScript* inMission)
    : CAct(inMission)
    , m_GroupID(0)
    , m_Value(0.0f)
{
    m_Label.Clear();
    m_Faction.Clear();
    m_Faction = "";
}

// A number, else a REP_* name (GetRepValueFromName).
// Retail: 0x06ec96a0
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
    name.Clear();
    name = reader.GetIndexedValue(2);
    m_Value = GetRepValueFromName(m_Mission, name);
}

// "Player" is compared exactly (case-sensitive). Retail calls FindNpcByName after
// SpaceObj::GetRep and drops the result.
// Retail: 0x06ec97e0
bool CActSetRep::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    bool const player = strcmp(m_Label.Data, "Player") == 0;
    if ((objectID & ID_VALUE_MASK) == 0 && !player)
        return false;
    if ((m_GroupID & ID_VALUE_MASK) == 0)
        return false;
    int rep = 0;
    int result;
    if (player && FindContentPlayerState(m_Mission->PlayerID) != nullptr)
    {
        result = pub::Player::GetRep(m_Mission->PlayerID, rep);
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

// Retail: 0x06ec98b0
CActSetShipAndLoadout::CActSetShipAndLoadout(CMissionScript* inMission)
    : CAct(inMission)
    , m_ShipArchID(0)
{
    m_LoadoutName.Clear();
    m_ShipName.Clear();
}

// m_LoadoutName takes value 0 again, as retail.
// Retail: 0x06ec9940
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

// Retail: 0x06ec9a70
bool CActSetShipAndLoadout::Execute()
{
    pub::Player::SetShipAndLoadout(m_Mission->PlayerID, m_ShipArchID, m_Loadout);
    return true;
}

// ---------------------------------------------------------------------------------------
// Mission vibes: CMissionScript::SetObjectVibe and Act_SetVibe / SetVibeLbl /
// SetVibeLblToShip / SetVibeShipToLbl
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The tail of SetObjectVibe for one object: a non-mission solar's rep is appended to the
    // mission's SolarReps unless listed. GetType's result is not tested.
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
        std::vector<int>::iterator it = script->SolarReps.begin();
        while (it != script->SolarReps.end() && *it != rep)
            ++it;
        if (it == script->SolarReps.end())
            script->SolarReps.push_back(rep);
    }

    // The value parse shared by the four vibe Acts.
    float ParseVibeValue(INIReader& reader, CMissionScript* script, int index)
    {
        if (IsNumberText(reader.GetValueString(index)))
            return reader.GetValueFloat(index);
        FixedString<0x40> name;
        name.Clear();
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
} // namespace

// A formation leader (slot 0) or a lone NPC passes the result to every ship of its formation.
// Retail: 0x06ec9b30
float CMissionScript::SetObjectVibe(unsigned int objA, unsigned int objB, float lo, float hi)
{
    float const result = SetObjectAttitude(objA, objB, lo, hi);
    CContentNpcShip* const npc = FindNpcByID(&objA);
    if (npc != nullptr &&
        (npc->GetFormationSlot() == 0 || npc->GetFormationID() == (unsigned int)(-1)))
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, npc->GetFormationID());
        std::vector<CContentShipBase*>::iterator it = members.begin();
        for (; it != members.end(); ++it)
            SetObjectAttitude((*it)->SpaceObjID, objB, result, result);
    }
    RecordVibeSolar(this, objA);
    RecordVibeSolar(this, objB);
    return result;
}

// Retail: 0x06ec9df0
CActSetVibe::CActSetVibe(CMissionScript* inMission)
    : CAct(inMission)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_LabelA.Clear();
    m_LabelA = "";
    m_LabelB.Clear();
    m_LabelB = "";
}

// Retail: 0x06ec9ea0
void CActSetVibe::Parse(INIReader& reader)
{
    m_LabelA = reader.GetValueString(0);
    m_LabelB = reader.GetValueString(1);
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// Retail: 0x06eca050
bool CActSetVibe::Execute()
{
    unsigned int const objA = m_Mission->GetLabelObjectID(&m_LabelA);
    unsigned int const objB = m_Mission->GetLabelObjectID(&m_LabelB);
    if ((objA & ID_VALUE_MASK) != 0 && (objB & ID_VALUE_MASK) != 0)
        m_Mission->SetObjectVibe(objA, objB, m_Lo, m_Hi);
    return true;
}

// Retail: 0x06eca0a0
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

// Retail: 0x06eca130
void CActSetVibeLbl::Parse(INIReader& reader)
{
    m_LabelA = CreateID(reader.GetValueString(0));
    m_LabelB = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// The solar-to-NPC pass does not null-test NPC B, unlike the NPC-to-NPC pass.
// Retail: 0x06eca2b0
bool CActSetVibeLbl::Execute()
{
    std::map<unsigned int, CContentNpcShip*>::const_iterator aIt = m_Mission->NpcObjects.begin();
    for (; aIt != m_Mission->NpcObjects.end(); ++aIt)
    {
        CContentNpcShip* const npcA = aIt->second;
        if (!npcA->HasLabel(m_LabelA))
            continue;
        std::map<unsigned int, CContentNpcShip*>::const_iterator bIt = m_Mission->NpcObjects.begin();
        for (; bIt != m_Mission->NpcObjects.end(); ++bIt)
        {
            CContentNpcShip* const npcB = bIt->second;
            if (npcB == nullptr || !npcB->HasLabel(m_LabelB))
                continue;
            if ((npcA->SpaceObjID & ID_VALUE_MASK) != 0 && (npcB->SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(npcA->SpaceObjID, npcB->SpaceObjID, m_Lo, m_Hi);
        }
        std::list<MissionSolar>::iterator sIt = m_Mission->MissionSolars.begin();
        for (; sIt != m_Mission->MissionSolars.end(); ++sIt)
        {
            if (!sIt->HasLabel(&m_LabelB))
                continue;
            if ((npcA->SpaceObjID & ID_VALUE_MASK) != 0 && (sIt->SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(npcA->SpaceObjID, sIt->SpaceObjID, m_Lo, m_Hi);
        }
    }
    std::list<MissionSolar>::iterator sIt = m_Mission->MissionSolars.begin();
    for (; sIt != m_Mission->MissionSolars.end(); ++sIt)
    {
        if (!sIt->HasLabel(&m_LabelA))
            continue;
        std::map<unsigned int, CContentNpcShip*>::const_iterator bIt = m_Mission->NpcObjects.begin();
        for (; bIt != m_Mission->NpcObjects.end(); ++bIt)
        {
            CContentNpcShip* const npcB = bIt->second;
            if (!npcB->HasLabel(m_LabelB))
                continue;
            if ((sIt->SpaceObjID & ID_VALUE_MASK) != 0 && (npcB->SpaceObjID & ID_VALUE_MASK) != 0)
                m_Mission->SetObjectVibe(sIt->SpaceObjID, npcB->SpaceObjID, m_Lo, m_Hi);
        }
    }
    return true;
}

// Retail leaves m_Lo and m_Hi unset; the port zeroes them.
// Retail: 0x06eca550
CActSetVibeLblToShip::CActSetVibeLblToShip(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_FormationID = CreateID(nullptr);
    m_Ship.Clear();
    m_Ship = "";
}

// Retail: 0x06eca610
void CActSetVibeLblToShip::Parse(INIReader& reader)
{
    m_FormationID = CreateID(reader.GetValueString(0));
    m_Ship = reader.GetValueString(1);
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// The upper bound is re-taken each pass.
// Retail: 0x06eca7a0
bool CActSetVibeLblToShip::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->LabelObjects.upper_bound(m_FormationID))
    {
        if ((member->second & ID_VALUE_MASK) != 0 && (shipID & ID_VALUE_MASK) != 0)
            m_Mission->SetObjectVibe(member->second, shipID, m_Lo, m_Hi);
        ++member;
    }
    return true;
}

// Retail leaves m_Lo and m_Hi unset; the port zeroes them.
// Retail: 0x06eca860
CActSetVibeShipToLbl::CActSetVibeShipToLbl(CMissionScript* inMission)
    : CAct(inMission)
    , m_FormationID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_Ship.Clear();
    m_Ship = "";
    m_FormationID = CreateID(nullptr);
}

// Retail: 0x06eca920
void CActSetVibeShipToLbl::Parse(INIReader& reader)
{
    m_Ship = reader.GetValueString(0);
    m_FormationID = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, m_Mission, &m_Lo, &m_Hi);
}

// Retail: 0x06ecaab0
bool CActSetVibeShipToLbl::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_FormationID);
    while (member != m_Mission->LabelObjects.upper_bound(m_FormationID))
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

// Helpers local to this file.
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

    // The first MissionShips record whose nickname equals name (strcmp), or end.
    std::list<MissionShipGroup>::iterator FindShipGroup(CMissionScript* script,
                                                         FixedString<0x30> const* name)
    {
        std::list<MissionShipGroup>::iterator it = script->MissionShips.begin();
        for (; it != script->MissionShips.end(); ++it)
        {
            if (strcmp(name->Data, it->Nickname.Data) == 0)
                break;
        }
        return it;
    }

    // The placement of Act_SpawnShipRel relative to *relObjID. Retail's fifth argument is the
    // record's orientation and position together; the port passes the two members.
    // GetLocation's result is not tested; the port's outputs start at zero where retail's are
    // indeterminate. A negative or NaN heading means none. POINT places the ship 2500 from the
    // object, away from the offset point, using the fast inverse square root approximation with
    // one Newton step; any other mode leaves the position.
    // Retail: 0x06ecebc0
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
            float const angle = heading * 0.0174532924f;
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
} // namespace

// Retail: 0x06ec62b0
CActSpawnShip::CActSpawnShip(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
    , m_Rename(0)
    , m_ObjList(0)
{
    m_Name.Clear();
    m_Name = "";
    m_NewNickname.Clear();
    m_NewNickname = "";
    TransformSetIdentity(m_Placement);
}

// The position is read from slot 4 down.
// Retail: 0x06ec63f0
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

// A copy of the first MissionShips record of that name is spawned; "no_ol" keeps the record's
// objectives.
// Retail: 0x06ec6580
bool CActSpawnShip::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->MissionShips.end())
        return true;
    MissionShipGroup group = *it;
    std::vector<CMissionShip>::iterator slot = group.Ships.begin();
    for (; slot != group.Ships.end(); ++slot)
        slot->HitPoints = slot->OriginalHitPoints;
    if (m_ObjList != 0)
    {
        if (m_ObjList != CreateID("no_ol"))
            group.Ships.front().InitObjectives.ID = m_ObjList;
        if (m_Position != 0)
        {
            group.RelPos = 0;
            group.Position = m_Placement.translation;
        }
        if (m_Orientation != 0)
            group.Orientation = m_Placement.rotation;
        if (m_Rename != 0)
            group.Ships.front().Nickname = m_NewNickname.Data;
    }
    m_Mission->SpawnMissionShipGroup(&group);
    return true;
}

// The original constructor leaves m_Mode unset (see the header).
// Retail: 0x06ec69c0
CActSpawnShipRel::CActSpawnShipRel(CMissionScript* inMission)
    : CAct(inMission)
    , m_Mode(-1)
    , m_Rename(0)
    , m_ObjList(0)
    , m_Heading(-1.0f)
{
    m_Name.Clear();
    m_RelObj.Clear();
    m_NewNickname.Clear();
    TransformSetIdentity(m_Offset);
}

// The offset is read from slot 6 down.
// Retail: 0x06ec6aa0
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

// Every MissionShips record that matches (a slot's nickname, or the record's, tested
// per slot) spawns a copy holding only that slot; the walk goes on after a match.
// Retail: 0x06ec6c40
bool CActSpawnShipRel::Execute()
{
    std::list<MissionShipGroup>::iterator it = m_Mission->MissionShips.begin();
    for (; it != m_Mission->MissionShips.end(); ++it)
    {
        std::vector<CMissionShip>::iterator slot = it->Ships.begin();
        for (; slot != it->Ships.end(); ++slot)
        {
            if (strcmp(m_Name.Data, slot->Nickname.Data) == 0)
                break;
            if (strcmp(m_Name.Data, it->Nickname.Data) == 0)
                break;
        }
        if (slot == it->Ships.end())
            continue;
        MissionShipGroup group = *it;
        group.Ships.clear();
        group.Ships.push_back(*slot);
        if (m_ObjList != 0)
        {
            if (m_ObjList != CreateID("no_ol"))
                group.Ships.front().InitObjectives.ID = m_ObjList;
            unsigned int const relObjID = m_Mission->GetLabelObjectID(&m_RelObj);
            ComputeSpawnPlacement(&m_Mode, &relObjID, &m_Offset, m_Heading, &group.Orientation,
                                  &group.Position);
            if (m_Rename != 0)
                group.Ships.front().Nickname = m_NewNickname.Data;
        }
        m_Mission->SpawnMissionShipGroup(&group);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The Parse shared by Act_SpawnSolar / SpawnFormation / SpawnLoot. The position is read
    // from slot 3 down.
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
} // namespace

// Retail: 0x06ec6fc0
CActSpawnSolar::CActSpawnSolar(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    TransformSetIdentity(m_Placement);
    m_Name.Clear();
    m_Name = "";
}

// Retail: 0x06ec7450
void CActSpawnSolar::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Without an orientation the record's is copied into the action's own placement and stays
// there.
// Retail: 0x06ec7060
bool CActSpawnSolar::Execute()
{
    std::list<MissionSolar>::iterator it = m_Mission->MissionSolars.begin();
    for (; it != m_Mission->MissionSolars.end(); ++it)
    {
        if (strcmp(it->Nickname.Data, m_Name.Data) == 0)
            break;
    }
    if (it == m_Mission->MissionSolars.end())
        return true;
    if (m_Position != 0)
    {
        if (m_Orientation == 0)
            m_Placement.rotation = it->Orientation;
        m_Mission->SpawnMissionSolar(&m_Name, &m_Placement);
        return true;
    }
    m_Mission->SpawnMissionSolar(&m_Name, nullptr);
    return true;
}

// Retail: 0x06ec7130
CActSpawnFormation::CActSpawnFormation(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    TransformSetIdentity(m_Placement);
    m_Name.Clear();
    m_Name = "";
}

// Retail: 0x06ec7450
void CActSpawnFormation::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Unlike Act_SpawnShip, the hit points are reset on the record itself.
// Retail: 0x06ec71d0
bool CActSpawnFormation::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->MissionShips.end())
        return true;
    std::vector<CMissionShip>::iterator slot = it->Ships.begin();
    for (; slot != it->Ships.end(); ++slot)
        slot->HitPoints = slot->OriginalHitPoints;
    if (m_Position == 0)
    {
        m_Mission->SpawnMissionShipGroup(&*it);
        return true;
    }
    MissionShipGroup group = *it;
    group.Position = m_Placement.translation;
    if (m_Orientation != 0)
        group.Orientation = m_Placement.rotation;
    m_Mission->SpawnMissionShipGroup(&group);
    return true;
}

// Retail: 0x06ec73f0
CActSpawnLoot::CActSpawnLoot(CMissionScript* inMission)
    : CAct(inMission)
    , m_Position(0)
    , m_Orientation(0)
{
    m_Name.Clear();
    TransformSetIdentity(m_Placement);
}

// Retail: 0x06ec7450
void CActSpawnLoot::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Retail: 0x06ec75d0
bool CActSpawnLoot::Execute()
{
    std::list<MissionLoot>::iterator it = m_Mission->MissionLoots.begin();
    for (; it != m_Mission->MissionLoots.end(); ++it)
    {
        if (strcmp(m_Name.Data, it->Nickname.Data) == 0)
            break;
    }
    if (it == m_Mission->MissionLoots.end())
        return true;
    if (m_Position == 0)
    {
        m_Mission->SpawnMissionLoot(&*it);
        return true;
    }
    MissionLoot loot = *it;
    loot.Info.Position = m_Placement.translation;
    if (m_Orientation != 0)
        loot.Info.Orientation = m_Placement.rotation;
    m_Mission->SpawnMissionLoot(&loot);
    return true;
}

// ---------------------------------------------------------------------------------------
// Act_StartDialog
// ---------------------------------------------------------------------------------------

// Retail: 0x06ece7f0
CActStartDialog::CActStartDialog(CMissionScript* inMission)
    : CAct(inMission)
    , m_DialogID(0)
    , m_DelaySeconds(-1)
    , m_DelayPending(0)
{
}

// An explicit -1 passes all three tests and arms the delay.
// Retail: 0x06ece860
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

// A delay re-arms itself for the next run.
// Retail: 0x06ece8c0
bool CActStartDialog::Execute()
{
    if (m_DelayPending != 0)
    {
        MissionTimer timer;
        timer.Remaining = (float)m_DelaySeconds;
        timer.Action = this;
        m_Mission->AddTimer(timer);
        m_DelayPending = 0;
        return true;
    }
    unsigned int const playerID = m_Mission->PlayerID;
    bool const result = StartMissionDialog(&m_DialogID, &playerID);
    if (m_DelaySeconds != -1)
        m_DelayPending = 1;
    return result;
}
