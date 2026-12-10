// The script mission and its trigger engine declared in MissionScript.h: loading of the
// mission ini and [Trigger] sections, trigger dispatch, mission state changes, RTC scripts and
// the mission save and load.
//
// Retail: Content.dll.

#include "MissionScript.h"
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"
#include "MissionAct.h"
#include "MissionNag.h"
#include "MissionCnd.h"
#include "MissionDialogs.h"
#include "MissionObjList.h"
#include "Core/ContentRef.h"
#include "NPCs/ContentShipBase.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/NpcArchetypes.h"
#include "NPCs/PilotPersonalities.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Bases/RTCScripts.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <string.h>
#include <windows.h>

unsigned char g_MissionScanClamp = 0;

// Constants local to this file.
namespace
{
    int const MISSION_STATE_FAIL_ALIAS = MISSION_STATE_FAIL;
    int const MISSION_STATE_SUCCEED_ALIAS = MISSION_STATE_SUCCEED;
    int const MISSION_STATE_NO_STATE_ALIAS = MISSION_STATE_NO_STATE;

    // Mission message strings.
    constexpr unsigned int MISSION_SUCCESS_STRID = 0x4cf;            // "Mission result: success"
    constexpr unsigned int MISSION_FAILURE_STRID = 0x412;            // "Mission result: failure"
    constexpr unsigned int ATTACKED_FRIENDLY_STRID = 0x5460;         // "You have attacked a friendly object."
    constexpr unsigned int GUIDE_NOT_FOLLOWED_STRID = 0x5462;        // "You failed to follow your guide."
    constexpr unsigned int ATTACKED_NEUTRAL_STRID = 0x5463;          // "You have attacked a neutral object."
    constexpr unsigned int REP_CHANGE_TITLE_STRID = 0x54c4;          // "Change reputation?"
    constexpr unsigned int REP_CHANGE_TEXT_STRID = 0x54c5;           // "Your reputation will need to be changed ..."
} // namespace

// =======================================================================================
// The trigger engine. See MissionScript.h.
// =======================================================================================

// Types and helpers local to this file.
namespace
{
    template <class T>
    CCnd* NewTriggerCondition(CMissionScript* mission)
    {
        return new T(mission);
    }

    template <class T>
    CAct* NewTriggerAction(CMissionScript* mission)
    {
        return new T(mission);
    }

    // One Cnd_* key of Trigger::Load: the class and the message ids pushed into the trigger's
    // EventIDs after Parse.
    using pub::Controller::Message;

    struct CndFactoryEntry
    {
        char const* Name;
        CCnd* (*Create)(CMissionScript* mission);
        int EventCount;
        Message EventIDs[3];   // past EventCount: unused (value-initialized)
    };

    // In the order the original tests the keys.
    CndFactoryEntry const g_CndFactory[] = {
        {"Cnd_BaseEnter", &NewTriggerCondition<CCndBaseEnter>, 1, {Message::BASE_ENTER}},
        {"Cnd_BaseExit", &NewTriggerCondition<CCndBaseExit>, 1, {Message::BASE_EXIT}},
        {"Cnd_CargoScanned", &NewTriggerCondition<CCndCargoScanned>, 1, {Message::CARGO_SCANNED}},
        {"Cnd_CharSelect", &NewTriggerCondition<CCndCharSelect>, 1, {Message::GF_OBJ_SELECT}},
        {"Cnd_CommComplete", &NewTriggerCondition<CCndCommComplete>, 1, {Message::COMM_COMPLETE}},
        {"Cnd_CmpToPlane", &NewTriggerCondition<CCndCmpToPlane>, 1, {Message::HEARTBEAT}},
        {"Cnd_Destroyed", &NewTriggerCondition<CCndDestroyed>, 1, {Message::OBJECT_DESTROYED}},
        {"Cnd_DistCircle", &NewTriggerCondition<CCndDistCircle>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistShip", &NewTriggerCondition<CCndDistShip>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistVec", &NewTriggerCondition<CCndDistVec>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistVecLbl", &NewTriggerCondition<CCndDistVecLbl>, 1, {Message::HEARTBEAT}},
        {"Cnd_EncLaunched", &NewTriggerCondition<CCndEncLaunched>, 1, {Message::ENCOUNTER_LAUNCHED}},
        {"Cnd_HasMsn", &NewTriggerCondition<CCndHasMsn>, 1, {Message::HEARTBEAT}},
        {"Cnd_HealthDec", &NewTriggerCondition<CCndHealthDec>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_InSpace", &NewTriggerCondition<CCndInSpace>, 1, {Message::HEARTBEAT}},
        {"Cnd_InTradelane", &NewTriggerCondition<CCndInTradelane>, 1, {Message::HEARTBEAT}},
        {"Cnd_InZone", &NewTriggerCondition<CCndInZone>, 1, {Message::HEARTBEAT}},
        {"Cnd_JumpgateAct", &NewTriggerCondition<CCndJumpgateAct>, 1, {Message::JUMPGATE_ACT}},
        {"Cnd_JumpInComplete", &NewTriggerCondition<CCndJumpInComplete>, 1, {Message::JUMP_IN_COMPLETE}},
        {"Cnd_LaunchComplete", &NewTriggerCondition<CCndLaunchComplete>, 1, {Message::LAUNCH_COMPLETE}},
        {"Cnd_LocEnter", &NewTriggerCondition<CCndLocEnter>, 1, {Message::LOCATION_ENTER}},
        {"Cnd_LocExit", &NewTriggerCondition<CCndLocExit>, 1, {Message::LOCATION_EXIT}},
        {"Cnd_LootAcquired", &NewTriggerCondition<CCndLootAcquired>, 1, {Message::LOOT_ACQUIRED}},
        {"Cnd_MsnResponse", &NewTriggerCondition<CCndMsnResponse>, 1, {Message::MISSION_RESPONSE}},
        {"Cnd_NPCSystemEnter", &NewTriggerCondition<CCndNpcSystemEnter>, 3,
         {Message::NPC_SYSTEM_ENTER, Message::HEARTBEAT, Message::NPC_SHIP_CREATED}},
        {"Cnd_NPCSystemExit", &NewTriggerCondition<CCndNpcSystemExit>, 1, {Message::NPC_SYSTEM_EXIT}},
        {"Cnd_PlayerLaunch", &NewTriggerCondition<CCndPlayerLaunch>, 1, {Message::PLAYER_LAUNCH}},
        {"Cnd_PlayerManeuver", &NewTriggerCondition<CCndPlayerManeuver>, 1, {Message::PLAYER_MANEUVER}},
        {"Cnd_PopUpDialog", &NewTriggerCondition<CCndPopUpDialog>, 1, {Message::POP_UP_DIALOG}},
        {"Cnd_ProjHit", &NewTriggerCondition<CCndProjHit>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_ProjHitShipToLbl", &NewTriggerCondition<CCndProjHitShipToLbl>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_RTCDone", &NewTriggerCondition<CCndRTCDone>, 1, {Message::RTC_DONE}},
        {"Cnd_RumorHeard", &NewTriggerCondition<CCndRumorHeard>, 1, {Message::RUMOR_HEARD}},
        {"Cnd_SpaceEnter", &NewTriggerCondition<CCndSpaceEnter>, 1, {Message::SPACE_ENTER}},
        {"Cnd_SpaceExit", &NewTriggerCondition<CCndSpaceExit>, 1, {Message::SPACE_EXIT}},
        {"Cnd_SystemEnter", &NewTriggerCondition<CCndSystemEnter>, 1, {Message::SYSTEM_ENTER}},
        {"Cnd_SystemExit", &NewTriggerCondition<CCndSystemExit>, 1, {Message::SYSTEM_EXIT}},
        {"Cnd_TetherBroke", &NewTriggerCondition<CCndTetherBroke>, 1, {Message::TETHER_OBJECT}},
        {"Cnd_Timer", &NewTriggerCondition<CCndTimer>, 1, {Message::HEARTBEAT}},
        {"Cnd_TLEntered", &NewTriggerCondition<CCndTlEntered>, 1, {Message::TRADELANE_ENTER}},
        {"Cnd_TLExited", &NewTriggerCondition<CCndTlExited>, 1, {Message::TRADELANE_EXIT}},
        {"Cnd_True", &NewTriggerCondition<CCndTrue>, 1, {Message::HEARTBEAT}},
        {"Cnd_WatchTrigger", &NewTriggerCondition<CCndWatchTrigger>, 1, {Message::HEARTBEAT}},
        {"Cnd_WatchVibe", &NewTriggerCondition<CCndWatchVibe>, 1, {Message::HEARTBEAT}},
    };

    // One Act_* key of Trigger::Load (created, parsed, appended to the trigger's Actions and
    // given the trigger's ID).
    struct ActFactoryEntry
    {
        char const* Name;
        CAct* (*Create)(CMissionScript* mission);
    };

    // In the order the original tests the keys.
    ActFactoryEntry const g_ActFactory[] = {
        {"Act_ActTrig", &NewTriggerAction<CActActTrig>},
        {"Act_AddAmbient", &NewTriggerAction<CActAddAmbient>},
        {"Act_AddRTC", &NewTriggerAction<CActAddRTC>},
        {"Act_AdjAcct", &NewTriggerAction<CActAdjAcct>},
        {"Act_AdjHealth", &NewTriggerAction<CActAdjHealth>},
        {"Act_CallThorn", &NewTriggerAction<CActCallThorn>},
        {"Act_ChangeState", &NewTriggerAction<CActChangeState>},
        {"Act_Cloak", &NewTriggerAction<CActCloak>},
        {"Act_DeactTrig", &NewTriggerAction<CActDeactTrig>},
        {"Act_DebugMsg", &NewTriggerAction<CActDebugMsg>},
        {"Act_Destroy", &NewTriggerAction<CActDestroy>},
        {"Act_DisableEnc", &NewTriggerAction<CActDisableEnc>},
        {"Act_DisableFriendlyFire", &NewTriggerAction<CActDisableFriendlyFire>},
        {"Act_DisableTradelane", &NewTriggerAction<CActDisableTradelane>},
        {"Act_DockRequest", &NewTriggerAction<CActDockRequest>},
        {"Act_EnableEnc", &NewTriggerAction<CActEnableEnc>},
        {"Act_EnableManeuver", &NewTriggerAction<CActEnableManeuver>},
        {"Act_EtherComm", &NewTriggerAction<CActEtherComm>},
        {"Act_ForceLand", &NewTriggerAction<CActForceLand>},
        {"Act_GCSClamp", &NewTriggerAction<CActGcsClamp>},
        {"Act_GiveMB", &NewTriggerAction<CActGiveMb>},
        {"Act_GiveNNObjs", &NewTriggerAction<CActGiveNNObjs>},
        {"Act_GiveObjList", &NewTriggerAction<CActGiveObjList>},
        {"Act_HostileClamp", &NewTriggerAction<CActHostileClamp>},
        {"Act_Invulnerable", &NewTriggerAction<CActInvulnerable>},
        {"Act_Jumper", &NewTriggerAction<CActJumper>},
        {"Act_LightFuse", &NewTriggerAction<CActLightFuse>},
        {"Act_LockDock", &NewTriggerAction<CActLockDock>},
        {"Act_LockManeuvers", &NewTriggerAction<CActLockManeuvers>},
        {"Act_MarkObj", &NewTriggerAction<CActMarkObj>},
        {"Act_MovePlayer", &NewTriggerAction<CActMovePlayer>},
        {"Act_NagClamp", &NewTriggerAction<CActNagClamp>},
        {"Act_NagDistLeaving", &NewTriggerAction<CActNagDistLeaving>},
        {"Act_NagDistTowards", &NewTriggerAction<CActNagDistTowards>},
        {"Act_NagGreet", &NewTriggerAction<CActNagGreet>},
        {"Act_NagOff", &NewTriggerAction<CActNagOff>},
        {"Act_NNPath", &NewTriggerAction<CActNNPath>},
        {"Act_NNIds", &NewTriggerAction<CActNNIDs>},
        {"Act_PlayerCanDock", &NewTriggerAction<CActPlayerCanDock>},
        {"Act_PlayerCanTradelane", &NewTriggerAction<CActPlayerCanTradelane>},
        {"Act_PlayerEnemyClamp", &NewTriggerAction<CActPlayerEnemyClamp>},
        {"Act_PlayerForm", &NewTriggerAction<CActPlayerForm>},
        {"Act_PlayMusic", &NewTriggerAction<CActPlayMusic>},
        {"Act_PlayNN", &NewTriggerAction<CActPlayNN>},
        {"Act_PlaySoundEffect", &NewTriggerAction<CActPlaySoundEffect>},
        {"Act_PilotParams", &NewTriggerAction<CActPilotParams>},
        {"Act_PobjIdle", &NewTriggerAction<CActPobjIdle>},
        {"Act_PopUpDialog", &NewTriggerAction<CActPopUpDialog>},
        {"Act_SetPriority", &NewTriggerAction<CActSetPriority>},
        {"Act_RandomPop", &NewTriggerAction<CActRandomPop>},
        {"Act_RandomPopSphere", &NewTriggerAction<CActRandomPopSphere>},
        {"Act_RelocateForm", &NewTriggerAction<CActRelocateForm>},
        {"Act_RelocateShip", &NewTriggerAction<CActRelocateShip>},
        {"Act_RemoveAmbient", &NewTriggerAction<CActRemoveAmbient>},
        {"Act_RemoveCargo", &NewTriggerAction<CActRemoveCargo>},
        {"Act_RemoveRTC", &NewTriggerAction<CActRemoveRTC>},
        {"Act_RepChangeRequest", &NewTriggerAction<CActRepChangeRequest>},
        {"Act_RevertCam", &NewTriggerAction<CActRevertCam>},
        {"Act_RpopAttClamp", &NewTriggerAction<CActRpopAttClamp>},
        {"Act_RpopTLAttacksEnabled", &NewTriggerAction<CActRpopTlAttacksEnabled>},
        {"Act_Save", &NewTriggerAction<CActSave>},
        {"Act_SendComm", &NewTriggerAction<CActSendComm>},
        {"Act_SetFlee", &NewTriggerAction<CActSetFlee>},
        {"Act_SetInitialPlayerPos", &NewTriggerAction<CActSetInitialPlayerPos>},
        {"Act_SetLifeTime", &NewTriggerAction<CActSetLifeTime>},
        {"Act_SetNNHidden", &NewTriggerAction<CActSetNNHidden>},
        {"Act_SetNNObj", &NewTriggerAction<CActSetNNObj>},
        {"Act_SetNNState", &NewTriggerAction<CActSetNNState>},
        {"Act_SetOffer", &NewTriggerAction<CActSetOffer>},
        {"Act_SetOrient", &NewTriggerAction<CActSetOrient>},
        {"Act_SetRep", &NewTriggerAction<CActSetRep>},
        {"Act_SetShipAndLoadout", &NewTriggerAction<CActSetShipAndLoadout>},
        {"Act_SetTitle", &NewTriggerAction<CActSetTitle>},
        {"Act_SetVibe", &NewTriggerAction<CActSetVibe>},
        {"Act_SetVibeLbl", &NewTriggerAction<CActSetVibeLbl>},
        {"Act_SetVibeLblToShip", &NewTriggerAction<CActSetVibeLblToShip>},
        {"Act_SetVibeShipToLbl", &NewTriggerAction<CActSetVibeShipToLbl>},
        {"Act_SetVibeOfferBaseHack", &NewTriggerAction<CActSetVibeOfferBaseHack>},
        {"Act_SpawnFormation", &NewTriggerAction<CActSpawnFormation>},
        {"Act_SpawnLoot", &NewTriggerAction<CActSpawnLoot>},
        {"Act_SpawnShip", &NewTriggerAction<CActSpawnShip>},
        {"Act_SpawnShipRel", &NewTriggerAction<CActSpawnShipRel>},
        {"Act_SpawnSolar", &NewTriggerAction<CActSpawnSolar>},
        {"Act_StartDialog", &NewTriggerAction<CActStartDialog>},
        {"Act_StaticCam", &NewTriggerAction<CActStaticCam>},
    };
} // namespace

// A second Cnd_* key replaces the condition without deleting the first (a leak,
// as in the original). An unknown InitState and "repeatable = false" leave the field.
// Retail: 0x06ebb850
void Trigger::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        bool matched = false;
        for (int index = 0; index < (int)(sizeof(g_CndFactory) / sizeof(g_CndFactory[0]));
             ++index)
        {
            CndFactoryEntry const& entry = g_CndFactory[index];
            if (!reader->IsValue(entry.Name))
                continue;
            CCnd* const newCondition = entry.Create(Mission);
            this->Condition = newCondition;
            newCondition->Parse(*reader);
            for (int eventIndex = 0; eventIndex < entry.EventCount; ++eventIndex)
                EventIDs.push_back(entry.EventIDs[eventIndex]);
            this->Condition->SetTriggerID(ID);
            matched = true;
            break;
        }
        if (matched)
            continue;
        for (int index = 0; index < (int)(sizeof(g_ActFactory) / sizeof(g_ActFactory[0]));
             ++index)
        {
            ActFactoryEntry const& entry = g_ActFactory[index];
            if (!reader->IsValue(entry.Name))
                continue;
            CAct* const action = entry.Create(Mission);
            action->Parse(*reader);
            Actions.push_back(action);
            action->SetTriggerID(ID);
            matched = true;
            break;
        }
        if (matched)
            continue;
        if (reader->IsValue("InitState"))
        {
            char const* const stateName = reader->GetValueString(0);
            if (_stricmp("ACTIVE", stateName) == 0)
                State = TRIGGER_STATE_ACTIVE;
            else if (_stricmp("INACTIVE", stateName) == 0)
                State = TRIGGER_STATE_INACTIVE;
            else if (_stricmp("COMPLETE", stateName) == 0)
                State = TRIGGER_STATE_COMPLETE;
            continue;
        }
        if (reader->IsValue("repeatable"))
        {
            if (reader->GetValueBool(0))
                Repeatable = 1;
            continue;
        }
        // Tests "system" and ignores the result, as in the original.
        reader->IsValue("system");
    }
}

// The LoadMission [Trigger] branch, after IsHeader("Trigger").
void CMissionScript::LoadTriggerSection(INIReader* reader)
{
    unsigned int triggerID = 0;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            char const* const nickname = reader->GetValueString(0);
            triggerID = CreateID(nickname);
            // A known nickname is skipped.
            if (m_TriggerMap.find(triggerID) != m_TriggerMap.end())
                continue;
            // Kept for the error line below; Load reuses the reader's value buffer.
            std::string const nicknameText(nickname);
            Trigger trigger;
            trigger.State = TRIGGER_STATE_INACTIVE;
            trigger.Condition = nullptr;
            trigger.Mission = this;
            trigger.Repeatable = 0;
            trigger.ID = triggerID;
            trigger.Load(reader);
            // A trigger with no Cnd_ line has nothing to test when it is activated; it is left
            // out, and activating it does nothing.
            if (trigger.Condition == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [Trigger] %s has no Cnd_ line; the trigger is left "
                      "out\n",
                      "MissionScript.cpp", __LINE__, reader->GetFileName(), nicknameText.c_str());
                trigger.DeleteContents();
                continue;
            }
            // The copies share the condition and action pointers.
            m_TriggerMap.insert(TriggerMap::value_type(triggerID, trigger));
            // An InitState ACTIVE trigger also goes into m_InitiallyActive as {id, id}.
            if (trigger.State == TRIGGER_STATE_ACTIVE)
                m_InitiallyActive.insert(
                    std::map<unsigned int, unsigned int>::value_type(triggerID, triggerID));
            continue;
        }
        // "State" goes through MissionStateFromName and the result is dropped.
        if (reader->IsValue("State"))
            (void)MissionStateFromName(reader->GetValueString(0));
    }
}

// Retail: 0x06ebb830
void Trigger::Rearm()
{
    State = TRIGGER_STATE_ACTIVE;
    if (Condition != nullptr)
        Condition->OnActivate();
}

// Retail: 0x06ebb7f0
void Trigger::DeleteContents()
{
    if (Condition != nullptr)
        delete Condition;
    std::list<CAct*>::iterator it = Actions.begin();
    for (; it != Actions.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
    }
}

// Retail: 0x06eb82c0
void CMissionScript::ActivateTrigger(unsigned int const* triggerID)
{
    TriggerMap::iterator found = m_TriggerMap.find(*triggerID);
    if (found == m_TriggerMap.end())
        return;

    // The whole active list is walked (no early exit).
    bool alreadyActive = false;
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        if ((*activeIt)->first == *triggerID)
            alreadyActive = true;
    }
    if (alreadyActive)
        return;

    Trigger& trigger = found->second;
    trigger.State = TRIGGER_STATE_ACTIVE;
    if (trigger.Condition != nullptr)
        trigger.Condition->OnActivate();

    // State is re-read; the condition is called without a null check. -1 is no message id:
    // the activation probe.
    if (trigger.State == TRIGGER_STATE_ACTIVE &&
        trigger.Condition->Matches((Message)(-1), nullptr))
    {
        trigger.State = TRIGGER_STATE_COMPLETE;
        std::list<CAct*>::iterator actIt = trigger.Actions.begin();
        for (; actIt != trigger.Actions.end(); ++actIt)
            (*actIt)->Execute();
        // Same as Trigger::Rearm.
        if (trigger.Repeatable != 0)
        {
            trigger.State = TRIGGER_STATE_ACTIVE;
            if (trigger.Condition != nullptr)
                trigger.Condition->OnActivate();
        }
    }

    if (trigger.State != TRIGGER_STATE_COMPLETE)
        m_ActiveTriggers.push_back(found);
}

// Retail: 0x06eb83e0
void CMissionScript::DeactivateTrigger(unsigned int const* triggerID)
{
    // Only the first active node with this key whose trigger is not COMPLETE.
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        Trigger& trigger = (*activeIt)->second;
        if ((*activeIt)->first == *triggerID && trigger.State != TRIGGER_STATE_COMPLETE)
        {
            trigger.State = TRIGGER_STATE_INACTIVE;
            m_ActiveTriggers.erase(activeIt);
            break;
        }
    }

    std::map<unsigned int, unsigned int>::iterator pendingIt = m_PendingActivations.begin();
    while (pendingIt != m_PendingActivations.end())
    {
        if (pendingIt->first == *triggerID)
            pendingIt = m_PendingActivations.erase(pendingIt);
        else
            ++pendingIt;
    }
}

// *eventID is the message id the caller stored in its local.
// Retail: 0x06eb9af0
void CMissionScript::DispatchTriggerEvent(Message const* eventID, void const* eventParms)
{
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    while (activeIt != m_ActiveTriggers.end())
    {
        Trigger& trigger = (*activeIt)->second;

        bool listens = false;
        std::vector<Message>::iterator eventIt = trigger.EventIDs.begin();
        for (; eventIt != trigger.EventIDs.end(); ++eventIt)
        {
            if (*eventIt == *eventID)
            {
                listens = true;
                break;
            }
        }

        // Only ACTIVE triggers are evaluated; others are skipped, never erased.
        if (listens && trigger.State == TRIGGER_STATE_ACTIVE)
        {
            if (trigger.Condition->Matches(*eventID, eventParms))
            {
                trigger.State = TRIGGER_STATE_COMPLETE;
                std::list<CAct*>::iterator actIt = trigger.Actions.begin();
                for (; actIt != trigger.Actions.end(); ++actIt)
                    (*actIt)->Execute();
                if (trigger.Repeatable != 0)
                    trigger.Rearm();
            }
            if (trigger.State == TRIGGER_STATE_COMPLETE)
            {
                activeIt = m_ActiveTriggers.erase(activeIt);
                continue;
            }
        }
        ++activeIt;
    }

    // Drain the pending map front to back. The original also looks the source id up in the
    // trigger map and discards the result; that lookup has no side effect and is left out.
    while (!m_PendingActivations.empty())
    {
        std::map<unsigned int, unsigned int>::iterator first = m_PendingActivations.begin();
        unsigned int targetID = first->first;
        m_PendingActivations.erase(first);
        ActivateTrigger(&targetID);
    }
    m_PendingActivations.clear();
}

// Retail: 0x06eb9c60
void CMissionScript::TickTimers(float deltaSeconds)
{
    std::list<MissionTimer>::iterator it = m_Timers.begin();
    while (it != m_Timers.end())
    {
        it->Remaining = it->Remaining - deltaSeconds;
        // A NaN does not run.
        if (it->Remaining <= 0.0f)
        {
            if (it->Action != nullptr)
                it->Action->Execute();
            it = m_Timers.erase(it);
            continue;
        }
        ++it;
    }
}

// Retail: 0x06eb8260
int CMissionScript::MissionStateFromName(char const* name)
{
    if (_stricmp(name, "FAIL") == 0)
        return MISSION_STATE_FAIL_ALIAS;
    if (_stricmp(name, "SUCCEED") == 0)
        return MISSION_STATE_SUCCEED_ALIAS;
    if (_stricmp(name, "NO_STATE") == 0)
        return MISSION_STATE_NO_STATE_ALIAS;
    return -1;
}

// Retail: 0x06eb9730
void CMissionScript::SetDesiredMissionState(int state, unsigned int madLibID)
{
    if (m_IgnoreFail == 1 && state == MISSION_STATE_FAIL_ALIAS)
        return;
    m_MissionState = state;
    m_StateMessageID = madLibID;
}

void CMissionScript::ActivateInitialMissionTriggers()
{
    std::map<unsigned int, unsigned int>::iterator it = m_InitiallyActive.begin();
    for (; it != m_InitiallyActive.end(); ++it)
        ActivateTrigger(&it->first);
}

// Helpers local to this file.
namespace
{
    // The script's first role, passed as FindCharacter's role; null for an empty role list,
    // as in the original.
    FixedString<32> const* GetFirstRTCRole(CharacterEncounter const* script)
    {
        if (script->Roles.empty())
            return nullptr;
        return &script->Roles.front().Role;
    }
} // namespace

// Retail: 0x06eba430
void CMissionScript::RemoveRTC(FixedString<0x80> const* path)
{
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (strcmp(it->Path.Data, path->Data) != 0)
            continue;
        if (FindContentPlayerState(PlayerID) == nullptr)
            continue;
        // Any miss below still marks the script finished.
        CContentBase* const base = PlayerState->GetBaseRecord();
        if (base != nullptr)
        {
            BaseRoomState* const room = base->FindRoomState(&m_CurrentLocationID);
            if (room != nullptr && it->Encounter != nullptr &&
                FindContentPlayerState(PlayerID) != nullptr)
            {
                BarCharacterList::iterator character;
                if (room->FindCharacter(GetFirstRTCRole(it->Encounter), PlayerID,
                                        &character))
                {
                    character->SetBehavior((unsigned long)(-1));
                }
            }
        }
        it->Finished = 1;
    }
}

// Retail: 0x06ebb540
void CMissionScript::MovePlayer(Vector const* position, float radiusSq)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    CContentPlayerShip* const ship = PlayerState->GetShipObject();
    if (ship == nullptr)
        return;
    // Each delta is stored as a float.
    Vector shipPosition;
    ship->GetPosition(&shipPosition);
    float const deltaX = shipPosition.x - position->x;
    float const deltaY = shipPosition.y - position->y;
    float const deltaZ = shipPosition.z - position->z;
    // (y*y + z*z) + x*x in double, as on the x87; only a distance strictly beyond the radius
    // (and not NaN) moves the ship.
    double const distanceSq = (double)deltaY * deltaY
                              + (double)deltaZ * deltaZ
                              + (double)deltaX * deltaX;
    if (!(distanceSq > (double)radiusSq))
        return;
    // The player's system record is not null-checked.
    Vector currentPosition;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(ship->SpaceObjID, currentPosition, currentOrientation);
    unsigned int const systemID = PlayerState->GetSystemRecord()->GetSystemID();
    unsigned int const shipID = PlayerState->GetShipObject()->SpaceObjID;
    RelocateShip(&shipID, &systemID, position, &currentOrientation);
}

// =======================================================================================
// CMissionScript
// =======================================================================================

// The CMissionObject calls are made directly, not virtually. The chapters and string ids
// (SetChapter) and m_CurrentLocationID are left to the mission ctors.
// Retail: 0x06eb75a0
CMissionScript::CMissionScript(unsigned int const* inControllerID,
                               CStoryMissionCreateParms const* parms)
    : CMissionObject(inControllerID, parms)
    , m_StoryEvents(nullptr)
    , m_PreviousMissionState(MISSION_STATE_NO_STATE)
    , m_MissionState(MISSION_STATE_NO_STATE)
    // The original stores 0; here it is freelancer.ini [Developer] missions_cannot_fail
    // (0 when absent).
    , m_IgnoreFail(ContentMissionsCannotFail())
    , m_StartChapter(0)
    , m_JoinedChapter(0)
    , m_StoryCue(0)
    , m_TitleStringID(0)
    , m_JoinSaveStringID(0)
    , m_CutsceneActive(0)
    , m_RepPopUpShown(0)
    , m_RepPopUpArmed(0)
    , m_RepPopUpSystemID(0)
    , m_StateMessageID(1)
    , m_NeedsObjectiveRenumber(0)
{
    // The original also clears a global dword here that nothing reads.
    CMissionObject::SetPlayer(parms->PlayerID);
    m_StoryEvents = parms->StoryEvents;
    CMissionObject::GetOrCreatePlayer(PlayerID);
    m_ElapsedTime = 0.0f;
}

// The remaining members, then the CMissionObject base, die afterwards.
// Retail: 0x06eb7d30
CMissionScript::~CMissionScript()
{
    m_ActiveTriggers.clear();
    TriggerMap::iterator triggerIt = m_TriggerMap.begin();
    while (triggerIt != m_TriggerMap.end())
    {
        triggerIt->second.DeleteContents();
        triggerIt = m_TriggerMap.erase(triggerIt);
    }
    m_TriggerMap.clear();
    ReleaseRTCScripts();
    std::map<unsigned int, CMissionNag*>::iterator nagIt = Nags.begin();
    while (nagIt != Nags.end())
    {
        if (nagIt->second != nullptr)
            delete nagIt->second;
        nagIt = Nags.erase(nagIt);
    }
    m_FriendlyFireOffLabels.clear();
    std::list<MissionAmbientScene>::iterator sceneIt = AmbientScenes.begin();
    for (; sceneIt != AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->Handle != -1)
        {
            unsigned long handle = (unsigned long)sceneIt->Handle;
            pub::GF::AmbientScriptDestroy(&handle);
            sceneIt->Handle = -1;
        }
    }
    AmbientScenes.clear();
}

// Retail: 0x06eb8b70
void CMissionScript::ReleaseRTCScripts()
{
    CContentBase* base = nullptr;
    if (FindContentPlayerState(PlayerID) != nullptr)
        base = PlayerState->GetBaseRecord();
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (it->Encounter == nullptr)
            continue;
        if (base != nullptr && it->BarSceneHandle != -1)
        {
            base->RemoveBarScene(it->BarSceneHandle, nullptr);
            it->BarSceneHandle = -1;
        }
        delete it->Encounter;
        it->Encounter = nullptr;
    }
    m_RTCScripts.clear();
}

// Retail: 0x06eb8a20
void CMissionScript::StartRTCScript(MissionRTC* rtc)
{
    CharacterEncounter* script = new CharacterEncounter();
    if (FindContentPlayerState(PlayerID) != nullptr)
    {
        CContentBase* base = PlayerState->GetBaseRecord();
        // The script's base must be the player's.
        if (base != nullptr && script->Load(rtc->Path.Data) && base->BaseID == script->BaseID)
        {
            // A mission text without a live mission takes the loaded text id.
            if (script->MissionTextID != 0 && (PlayerState->GetLiveMission() & ID_VALUE_MASK) == 0)
                script->MissionTextID = script->LoadedMissionTextID;
            script->SequenceID = AllocateFormationID();
            rtc->BarSceneHandle = base->CreateBarScene(script, PlayerID, ControllerID);
            rtc->Encounter = script;
            return;
        }
    }
    delete script;
}

// Retail: 0x06eb8d10
void CMissionScript::RevertStaticCam()
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    // The ship id is not masked here.
    m_CutsceneActive = 0;
    pub::SpaceObj::SetInvincible(PlayerState->GetShipID(), false, true, 0.0f);
    m_NagClamp = 0;
    std::map<unsigned int, CContentNpcShip*>::const_iterator npcIt = NpcObjects.begin();
    for (; npcIt != NpcObjects.end(); ++npcIt)
        npcIt->second->SetCommMuted(false);
    // The player ship gets one new Avoidance(true) directive.
    CContentPlayerShip* const ship = PlayerState->GetShipObject();
    if (ship != nullptr)
    {
        MissionDirectiveList directives;
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_AVOIDANCE, &directive.Pointer);
        static_cast<CObjListAvoidance*>(directive.Pointer)->SetAvoidance(true);
        directives.Items.push_back(directive.Pointer);
        directive.Pointer->AddRef();
        ship->SetDirectives(&directives.Items, 0);
    }
    SpacePopSetGcsClampEnabled(0);
}

void CMissionScript::SetChapter(int startChapter, int joinedChapter, unsigned int titleStringID,
                                unsigned int joinSaveStringID)
{
    m_StartChapter = startChapter;
    m_JoinedChapter = joinedChapter;
    m_TitleStringID = titleStringID;
    m_JoinSaveStringID = joinSaveStringID;
}

void CMissionScript::LoadMissionINI(char const* iniPath)
{
    INIReader reader;
    OpenContentDataINI(iniPath, &reader);
    LoadMission(&reader);
    reader.Close();
}

// Retail: 0x06eba010
void CMissionScript::UpdateObjectiveTimer(Message messageID, void const* messageParms)
{
    if (m_NNPath.IsActive())
        return;
    CMissionObject::UpdateObjectiveTimer(messageID, messageParms);
}

// Retail: 0x06ebab90
void CMissionScript::OnNpcSystemEnter(void const* parms)
{
    Message eventID = Message::NPC_SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, parms);
}

// Retail: 0x06eb9aa0
void CMissionScript::ApplyDesiredMissionState()
{
    int desired = m_MissionState;
    if (desired == m_PreviousMissionState)
        return;
    m_PreviousMissionState = desired;
    if (desired == MISSION_STATE_FAIL)
    {
        OnMissionFail();
        return;
    }
    if (desired != MISSION_STATE_SUCCEED)
        return;
    OnMissionSucceed();
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_SUCCEEDED, (unsigned int)m_JoinedChapter, ControllerID);
}

// The default mad lib 1 becomes MISSION_SUCCESS_STRID.
// Retail: 0x06eb9760
void CMissionScript::OnMissionSucceed()
{
    if (m_StateMessageID != 0 && FindContentPlayerState(PlayerID) != nullptr)
    {
        if (m_StateMessageID == 1)
            m_StateMessageID = MISSION_SUCCESS_STRID;
        FmtStr missionMsg;
        missionMsg.BeginMadLib(m_StateMessageID);
        missionMsg.EndMadLib();
        pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_SUCCESS, true);
        PlayerState->CountRandomMissionCompleted(7);
        DestroyMissionObjects();
    }
    CMissionObject::OnMissionSucceed();
}

// The default mad lib 1 becomes MISSION_FAILURE_STRID.
// Retail: 0x06eb9870
void CMissionScript::OnMissionFail()
{
    if (m_StateMessageID == 1)
        m_StateMessageID = MISSION_FAILURE_STRID;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    missionMsg.EndMadLib();
    pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    std::map<unsigned int, CContentNpcShip*>::const_iterator it = NpcObjects.begin();
    for (; it != NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    DestroyMissionObjects();
    CMissionObject::OnMissionFail();
}

// Retail: 0x06eb8070
void CMissionScript::EndMission()
{
    std::map<unsigned int, CMissionNag*>::iterator nagIt = Nags.begin();
    while (nagIt != Nags.end())
    {
        if (nagIt->second != nullptr)
            delete nagIt->second;
        nagIt = Nags.erase(nagIt);
    }
    // The timer actions stay owned by their triggers.
    m_Timers.clear();
    // As in the original, only a player without a ship gets LockManeuvers(false), with that
    // (unset) ship id. The player state is not null-tested.
    if ((PlayerState->GetShipID() & ID_VALUE_MASK) == 0)
        pub::AI::LockManeuvers(PlayerState->GetShipID(), false);
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
        (*activeIt)->second.Condition->OnMissionEnd();
    ReleaseRTCScripts();
    m_FriendlyFireOffLabels.clear();
    RandEncs.clear();
    // The global dialog map.
    g_MissionDialogs.erase(g_MissionDialogs.begin(), g_MissionDialogs.end());
    // The SpacePop clamps back to their defaults.
    SpacePopSetAttackClamp(0);
    g_MissionScanClamp = 0;
    SpacePopSetEncounterEnabled(1);
    SpacePopSetPopulationEnabled(1);
    SpacePopClearExclusionSpheres();
    SpacePopSetHostileClamp(1);
    if (FindContentPlayerState(PlayerID) != nullptr)
    {
        PlayerState->SetDockAccess(1, nullptr);
        PlayerState->SetTradelaneAccess(1, nullptr);
        pub::Audio::CancelMusic(PlayerID);
    }
    Invulnerables.clear();
    DecloakedNames.clear();
    MarkObjNames.clear();
    CMissionObject::EndMission();
}

// Used by LoadMission and the Act_* comm senders.
void CMissionScript::AddDialogCostume(Costume const* speakerCostume)
{
    std::vector<Costume>::iterator it = m_DialogCostumes.begin();
    for (; it != m_DialogCostumes.end(); ++it)
    {
        if (*it == *speakerCostume)
            return;
    }
    m_DialogCostumes.push_back(*speakerCostume);
}

// Retail: 0x06eb84c0
void CMissionScript::LoadMission(INIReader* reader)
{
    CMissionObject::LoadMission(reader);
    reader->Reset();
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Trigger"))
        {
            LoadTriggerSection(reader);
            continue;
        }
        if (reader->IsHeader("NPC"))
        {
            // A duplicate id keeps the first block.
            MsnNpc npc;
            IDString nickname;
            nickname.Clear();
            LoadMsnNpc(&nickname, &npc, reader);
            MissionNpcs.insert(std::map<unsigned int, MsnNpc>::value_type(nickname.ID, npc));
            continue;
        }
        if (!reader->IsHeader("Dialog"))
            continue;

        // Every "line" spoken to "Player": the speaker's costume goes into m_DialogCostumes.
        while (reader->ReadValue())
        {
            if (!reader->IsValue("line"))
                continue;
            if (_stricmp(reader->GetValueString(1), "Player") != 0)
                continue;
            FixedString<0x30> speaker;
            speaker.Clear();
            speaker = reader->GetValueString(0);
            Costume* const speakerCostume = GetMissionCostume(&speaker);
            if (speakerCostume == nullptr)
                continue;
            AddDialogCostume(speakerCostume);
        }
    }
}

// Every case ends either with the CMissionObject body and the tail, or the tail only; the
// tail runs the NN path and the nag objects unless the mission is ending, then always
// ApplyDesiredMissionState.
// Retail: 0x06eb8f50
void CMissionScript::HandleMissionMessage(Message messageID, void const* messageParms)
{
    // Nothing at all without a live player state.
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;

    Message eventID = messageID;
    bool baseBody = true;

    switch (messageID)
    {
    case Message::BASE_ENTER:
    {
        pub::Controller::BaseMessage const* const baseEnter =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseEnter->PlayerID == PlayerID)
            OnBaseEnter(baseEnter);
        break;
    }
    case Message::BASE_EXIT:
    {
        pub::Controller::BaseMessage const* const baseExit =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseExit->PlayerID == PlayerID)
            OnBaseExit(baseExit);
        break;
    }
    case Message::CARGO_SCANNED:
    case Message::COMM_COMPLETE:
    case Message::OBJECT_DAMAGED:
    case Message::TRADELANE_ENTER:
    case Message::TRADELANE_EXIT:
    case Message::RTC_DONE:
    case Message::JUMP_IN_COMPLETE:
    case Message::LAUNCH_COMPLETE:
    case Message::PLAYER_MANEUVER:
    case Message::JUMPGATE_ACT:
    case Message::NPC_SYSTEM_EXIT:
    case Message::ENCOUNTER_LAUNCHED:
    case Message::RUMOR_HEARD:
    case Message::TETHER_OBJECT:
        DispatchTriggerEvent(&eventID, messageParms);
        break;
    case Message::PLAYER_SAVE:
    {
        // The CMissionObject body runs inside, only when the gate passes.
        baseBody = false;
        pub::Controller::PlayerSaveMessage const* const save =
            static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
        if (save->PlayerID != PlayerID || !pub::SinglePlayer())
            break;
        FILE* file = save->File;
        fprintf(file, "\n[MissionState]\n");
        SaveMissionState(file);
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        fprintf(file, "\n[BStoryMissionDone]\n");
        TriggerSavePending = 0;
        break;
    }
    case Message::PLAYER_LOAD:
    {
        pub::Controller::PlayerLoadMessage const* const load =
            static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
        PlayerState = FindContentPlayerState(PlayerID);
        if (PlayerState == nullptr)
        {
            PendingDestroy = 1;
            SetPlayer(0);
        }
        else if (load->PlayerID == PlayerID)
        {
            INIReader* reader = load->Reader;
            INIReader::State savedState;
            reader->GetState(savedState);
            reader->Reset();
            LoadMissionState(reader);
            reader->SetState(savedState);
        }
        // The CMissionObject body only while a player state is live.
        if (FindContentPlayerState(PlayerID) == nullptr)
            baseBody = false;
        break;
    }
    case Message::PLAYER_LAUNCH:
        if (static_cast<pub::Controller::PlayerLaunchMessage const*>(messageParms)->PlayerID == PlayerID)
            DispatchTriggerEvent(&eventID, messageParms);
        break;
    case Message::PLAYER_LOGIN:
    case Message::SYSTEM_LOADED:
    case Message::LOAD_GAME:
        baseBody = false;
        break;
    case Message::PLAYER_LOGOUT:
    {
        // Drop every trigger.
        m_ActiveTriggers.clear();
        TriggerMap::iterator triggerIt = m_TriggerMap.begin();
        for (; triggerIt != m_TriggerMap.end(); ++triggerIt)
            triggerIt->second.DeleteContents();
        m_TriggerMap.clear();
        PlayerState = FindContentPlayerState(PlayerID);
        if (PlayerState == nullptr)
        {
            PendingDestroy = 1;
            SetPlayer(0);
            baseBody = false;
        }
        break;
    }
    case Message::LOOT_ACQUIRED:
    {
        // The trigger event, then the cargo sub-object into the loot record.
        LootAcquiredMessage const* const acquired =
            static_cast<LootAcquiredMessage const*>(messageParms);
        DispatchTriggerEvent(&eventID, messageParms);
        MissionLoot* found = FindLootByID(&acquired->LootID);
        if (found != nullptr)
            found->SubObjID = acquired->SubObjID;
        break;
    }
    case Message::GF_OBJ_SELECT:
    {
        pub::Controller::BarCharacterSelectMessage const* const select =
            static_cast<pub::Controller::BarCharacterSelectMessage const*>(messageParms);
        if (PlayerID == select->PlayerID)
            OnCharacterSelect(select);
        break;
    }
    case Message::HEARTBEAT:
    {
        // HEARTBEAT gets a local copy of dt, TETHER_OBJECT no parms, the CMissionObject body
        // the real parms.
        float deltaSeconds = *static_cast<float const*>(messageParms);
        m_ElapsedTime = deltaSeconds + m_ElapsedTime;
        TickTimers(deltaSeconds);
        DispatchTriggerEvent(&eventID, &deltaSeconds);
        eventID = Message::TETHER_OBJECT;
        DispatchTriggerEvent(&eventID, nullptr);
        break;
    }
    case Message::ABORT_MISSION:
        // The CMissionObject body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        OnAbortMission(static_cast<pub::Controller::AbortMissionMessage const*>(messageParms));
        baseBody = false;
        break;
    case Message::LOCATION_ENTER:
    {
        // The location enter on the player's base is remembered.
        pub::Controller::LocationMessage const* const location =
            static_cast<pub::Controller::LocationMessage const*>(messageParms);
        if (PlayerID == location->PlayerID && FindContentPlayerState(PlayerID) != nullptr)
        {
            if (PlayerState->GetBaseRecord() != nullptr)
                m_CurrentLocationID = location->LocationID;
            DispatchTriggerEvent(&eventID, messageParms);
        }
        break;
    }
    case Message::LOCATION_EXIT:
    {
        pub::Controller::LocationMessage const* const location =
            static_cast<pub::Controller::LocationMessage const*>(messageParms);
        if (PlayerID == location->PlayerID)
            OnLocationExit(location);
        break;
    }
    case Message::MISSION_RESPONSE:
    {
        pub::Controller::MissionResponseMessage const* const response =
            static_cast<pub::Controller::MissionResponseMessage const*>(messageParms);
        if (response->PlayerID == PlayerID && response->OfferID == ControllerID)
            OnOfferResponse(response);
        break;
    }
    case Message::POP_UP_DIALOG:
    {
        // The answer to the reputation pop-up.
        pub::Controller::PopUpDialogMessage const* const dialog =
            static_cast<pub::Controller::PopUpDialogMessage const*>(messageParms);
        if (dialog->PlayerID == PlayerID)
        {
            if (m_RepPopUpShown != 0)
            {
                if ((dialog->Buttons & 1) != 0)
                {
                    int playerRep = -1;
                    pub::Player::GetRep(PlayerID, playerRep);
                    std::vector<unsigned int>::iterator groupIt = m_RepPopUpGroups.begin();
                    for (; groupIt != m_RepPopUpGroups.end(); ++groupIt)
                        pub::Reputation::SetReputation(playerRep, *groupIt, 0.6f);
                    m_RepPopUpArmed = 0;
                }
                m_RepPopUpShown = 0;
            }
            DispatchTriggerEvent(&eventID, messageParms);
        }
        break;
    }
    case Message::SPACE_ENTER:
    {
        // The CMissionObject body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        pub::Controller::SpaceEnterMessage const* const spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms);
        if (spaceEnter->PlayerID == PlayerID)
            OnSpaceEnter(spaceEnter);
        baseBody = false;
        break;
    }
    case Message::SPACE_EXIT:
        // The CMissionObject body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        if (static_cast<pub::Controller::SpaceExitMessage const*>(messageParms)->PlayerID == PlayerID)
            DispatchTriggerEvent(&eventID, messageParms);
        baseBody = false;
        break;
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(static_cast<ObjectDestroyedMessage const*>(messageParms));
        break;
    case Message::SYSTEM_EXIT:
        if (static_cast<pub::Controller::SystemExitMessage const*>(messageParms)->PlayerID == PlayerID)
            DispatchTriggerEvent(&eventID, messageParms);
        break;
    case Message::SYSTEM_ENTER:
    {
        // The CMissionObject body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        OnSystemEnter(systemEnter);
        OnSystemEnterPopUp(systemEnter);
        baseBody = false;
        break;
    }
    case Message::MISSION_START:
        ActivateInitialMissionTriggers();
        baseBody = false;
        break;
    case Message::DAMAGE_REPUTATION:
        if (FindContentPlayerState(PlayerID) != nullptr
            && PlayerState->GetLiveMission() == ControllerID)
            CheckFriendlyFire(static_cast<pub::Controller::DamageReputationMessage const*>(messageParms));
        baseBody = false;
        break;
    case Message::GUIDE_NOT_FOLLOWED:
    {
        // The failure text; the base body below fails the mission.
        pub::Controller::GuideNotFollowedMessage const* const notFollowed =
            static_cast<pub::Controller::GuideNotFollowedMessage const*>(messageParms);
        if (notFollowed->NoFail == 0)
        {
            if (notFollowed->FailTextID == 1)
                m_StateMessageID = GUIDE_NOT_FOLLOWED_STRID;
            else
                m_StateMessageID = notFollowed->FailTextID;
        }
        break;
    }
    case Message::PLAYER_MISSION_CHANGED:
        OnPlayerMissionChanged(static_cast<pub::Controller::PlayerMissionChangedMessage const*>(messageParms));
        break;
    case Message::NPC_SHIP_CREATED:
    {
        CContentNpcShip* const* npcParms = static_cast<CContentNpcShip* const*>(messageParms);
        CContentNpcShip* npc = *npcParms;
        if (npc->GetControllerID() == ControllerID)
        {
            RegisterNpc(npcParms);
            SubmitNpcPersonality(npc, 0);
            DispatchTriggerEvent(&eventID, messageParms);
        }
        break;
    }
    default:
        // Every other message id.
        break;
    }

    if (baseBody)
        CMissionObject::HandleMissionMessage(messageID, messageParms);

    // The tail.
    if (PendingDestroy == 0)
    {
        if (m_NeedsObjectiveRenumber == 0 && m_NNPath.IsActive()
            && (PlayerState->GetLiveMission() == ControllerID
                || (PlayerState->GetLiveMission() & ID_VALUE_MASK) == 0))
            m_NNPath.HandleMessage(messageID, messageParms);
        DispatchNagMessage(messageID, messageParms);
    }
    ApplyDesiredMissionState();
}

// Retail: 0x06eb9dc0
void CMissionScript::OnBaseEnter(pub::Controller::BaseMessage const* baseEnter)
{
    // Every RTC script not yet started is started.
    std::list<MissionRTC>::iterator scriptIt = m_RTCScripts.begin();
    for (; scriptIt != m_RTCScripts.end(); ++scriptIt)
    {
        if (scriptIt->BarSceneHandle == -1)
            StartRTCScript(&*scriptIt);
    }
    // Every ambient scene of this base is created.
    std::list<MissionAmbientScene>::iterator sceneIt = AmbientScenes.begin();
    for (; sceneIt != AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->BaseID != baseEnter->BaseID)
            continue;
        AmbientScriptDescription desc;
        desc.RoomID = sceneIt->RoomID;
        desc.ScriptID = 1;
        desc.Flags = 0;
        desc.Name = sceneIt->Path.Data;
        desc.Filter = PlayerID;
        sceneIt->Handle = (int)pub::GF::AmbientScriptCreate(desc);
    }
    if (m_NeedsObjectiveRenumber != 0)
    {
        RenumberAllObjectives();
        m_NeedsObjectiveRenumber = 0;
    }
    else if (m_NNPath.IsActive())
    {
        m_NNPath.Rebuild();
        m_NNPath.SendObjectives(false, false);
    }
    Message eventID = Message::BASE_ENTER;
    DispatchTriggerEvent(&eventID, baseEnter);
}

// Retail: 0x06eb9ef0
void CMissionScript::OnBaseExit(pub::Controller::BaseMessage const* baseExit)
{
    // The scripts are only walked with a base record.
    CContentBase* base = FindContentBaseInfo(&baseExit->BaseID);
    if (base != nullptr)
    {
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (it->Encounter != nullptr)
            {
                // The handle is not tested for -1 here.
                base->RemoveBarScene(it->BarSceneHandle, nullptr);
                it->BarSceneHandle = -1;
                delete it->Encounter;
                it->Encounter = nullptr;
            }
            if (it->Finished != 0)
                it = m_RTCScripts.erase(it);
            else
                ++it;
        }
    }
    std::list<MissionAmbientScene>::iterator sceneIt = AmbientScenes.begin();
    for (; sceneIt != AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->Handle != -1)
        {
            unsigned long handle = (unsigned long)sceneIt->Handle;
            pub::GF::AmbientScriptDestroy(&handle);
            sceneIt->Handle = -1;
        }
    }
    Message eventID = Message::BASE_EXIT;
    DispatchTriggerEvent(&eventID, baseExit);
}

// Retail: 0x06eba350
void CMissionScript::OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const* select)
{
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (it->Finished != 0 || it->Repeatable != 0)
            continue;
        if (FindContentPlayerState(PlayerID) == nullptr)
            continue;
        if (it->Encounter == nullptr)
            continue;
        // The selected character of the script's role finishes the script.
        CContentBase* const base = PlayerState->GetBaseRecord();
        if (base == nullptr)
            continue;
        BaseRoomState* const room = base->FindRoomState(&m_CurrentLocationID);
        if (room == nullptr)
            continue;
        BarCharacterList::iterator character;
        if (!room->FindCharacter(GetFirstRTCRole(it->Encounter), PlayerID, &character))
            continue;
        if (character->CharacterID != select->CharacterID)
            continue;
        character->SetBehavior((unsigned long)(-1));
        it->Finished = 1;
    }
    Message eventID = Message::GF_OBJ_SELECT;
    DispatchTriggerEvent(&eventID, select);
}

// Retail: 0x06eba530
void CMissionScript::OnLocationExit(pub::Controller::LocationMessage const* location)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    CContentBase* base = PlayerState->GetBaseRecord();
    if (base != nullptr)
    {
        // The roles of the unfinished scripts of this location are kept.
        unsigned int const locationID = location->LocationID;
        std::vector<RTCScriptRole> keepRoles;
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        for (; it != m_RTCScripts.end(); ++it)
        {
            if (it->Finished != 0 || it->Encounter == nullptr)
                continue;
            if (it->Encounter->LocationID != locationID)
                continue;
            std::vector<RTCScriptRole>::const_iterator role = it->Encounter->Roles.begin();
            for (; role != it->Encounter->Roles.end(); ++role)
                keepRoles.push_back(*role);
        }
        // Every finished script with an object is released, sparing the kept roles.
        it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (it->Finished != 1 || it->Encounter == nullptr)
            {
                ++it;
                continue;
            }
            base->RemoveBarScene(it->BarSceneHandle, &keepRoles);
            it->BarSceneHandle = -1;
            delete it->Encounter;
            it->Encounter = nullptr;
            it = m_RTCScripts.erase(it);
        }
    }
    Message eventID = Message::LOCATION_EXIT;
    DispatchTriggerEvent(&eventID, location);
}

// Retail: 0x06eba030
void CMissionScript::OnOfferResponse(pub::Controller::MissionResponseMessage const* response)
{
    Message eventID = Message::MISSION_RESPONSE;
    if (response->Accepted == 0 || FindContentPlayerState(PlayerID) == nullptr)
    {
        DispatchTriggerEvent(&eventID, response);
        return;
    }
    // An empty FmtStr shown as MISSION_MSG_PRUNE_HISTORY, broadcast.
    {
        FmtStr emptyMsg;
        pub::Player::DisplayMissionMessage(PlayerID, emptyMsg,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    DispatchTriggerEvent(&eventID, response);
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_JoinedChapter, ControllerID);
    // Another live mission of the player is destroyed and left.
    unsigned int const liveMission = PlayerState->GetLiveMission();
    if ((liveMission & ID_VALUE_MASK) != 0 && liveMission != ControllerID)
    {
        pub::Controller::Destroy(liveMission);
        PlayerState->EndLiveMission(liveMission, VNPC_MISSION_ABORTED, true);
    }
    m_RepPopUpShown = 0;
    m_RepPopUpArmed = 0;
    m_RepPopUpSystemID = 0;
    m_RepPopUpGroups.clear();
    SpacePopSetAttackClamp(1);
    SpacePopSetEncounterEnabled(0);
    g_MissionScanClamp = 1;
    // The group joins this mission.
    IDString noVnpc;
    noVnpc.Clear();
    PlayerState->JoinMissionAsGroup(ControllerID, 0, &noVnpc, true, m_JoinSaveStringID);
}

// Retail: 0x06eba720
void CMissionScript::OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter)
{
    if (spaceEnter->PlayerID != PlayerID)
        return;
    // A CCostumeHint per dialog costume (Costume's operator= copies `count` accessories).
    std::vector<Costume>::iterator it = m_DialogCostumes.begin();
    for (; it != m_DialogCostumes.end(); ++it)
    {
        CCostumeHint hint;
        hint.AssignCost(*it);
        pub::Player::LoadHint(PlayerID, &hint);
    }
    Message eventID = Message::SPACE_ENTER;
    DispatchTriggerEvent(&eventID, spaceEnter);
    if (!m_NNPath.IsActive())
    {
        RenumberAllObjectives();
    }
    else
    {
        m_NNPath.Rebuild();
        HideAllObjectives();
        m_NNPath.SendObjectives(false, false);
    }
    m_NeedsObjectiveRenumber = 0;
}

// Retail: 0x06ebaae0
void CMissionScript::OnObjectDestroyed(ObjectDestroyedMessage const* destroyed)
{
    Message eventID = Message::OBJECT_DESTROYED;
    DispatchTriggerEvent(&eventID, destroyed);
    // The first friendly-fire label naming the destroyed object is dropped.
    std::list<FixedString<0x30>>::iterator it = m_FriendlyFireOffLabels.begin();
    for (; it != m_FriendlyFireOffLabels.end(); ++it)
    {
        if (GetLabelObjectID(&*it) == destroyed->ObjID)
        {
            m_FriendlyFireOffLabels.erase(it);
            break;
        }
    }
    if (!IsPlayerDocked(PlayerID) && FindContentPlayerState(PlayerID) != nullptr
        && PlayerState->GetShipObject() == nullptr)
        PendingDestroy = 1;
}

// Retail: 0x06eba860
void CMissionScript::OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter)
{
    if (systemEnter->PlayerID != PlayerID || FindContentPlayerState(PlayerID) == nullptr)
        return;
    Message eventID = Message::SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, systemEnter);
    CContentPlayerShip* const ship = PlayerState->GetShipObject();
    if (ship == nullptr)
        return;
    // NPC_SYSTEM_ENTER for the player's ship; the arrival object only on a system change.
    pub::Controller::NpcSystemEnterMessage npcEnter;
    npcEnter.ShipID = ship->SpaceObjID;
    npcEnter.SystemID = systemEnter->SystemID;
    npcEnter.ArrivalObjID = (systemEnter->OtherSystemID & ID_VALUE_MASK) != 0 ? systemEnter->ArrivalObjID : 0;
    eventID = Message::NPC_SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, &npcEnter);
}

// Retail: 0x06eba1f0
void CMissionScript::OnSystemEnterPopUp(pub::Controller::SystemEnterMessage const* systemEnter)
{
    if (m_RepPopUpArmed == 0 || systemEnter->SystemID != m_RepPopUpSystemID ||
        systemEnter->PlayerID != PlayerID)
        return;
    FmtStr title;
    title.BeginMadLib(REP_CHANGE_TITLE_STRID);
    title.EndMadLib();
    FmtStr text;
    text.BeginMadLib(REP_CHANGE_TEXT_STRID);
    text.EndMadLib();
    pub::Player::PopUpDialog(PlayerID, title, text, 5);
    m_RepPopUpShown = 1;
}

// Retail: 0x06eb9cd0
void CMissionScript::OnAbortMission(pub::Controller::AbortMissionMessage const* abort)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    if (abort->PlayerID != PlayerID)
        return;
    if (PlayerState->GetLiveMission() != ControllerID)
        return;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    missionMsg.EndMadLib();
    pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    PendingDestroy = 1;
}

// Retail: 0x06eb99a0
void CMissionScript::CheckFriendlyFire(pub::Controller::DamageReputationMessage const* reputation)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    CContentPlayerShip* const ship = PlayerState->GetShipObject();
    if (ship == nullptr)
        return;
    if (reputation->AttackerID != ship->SpaceObjID || reputation->Provoked != 1)
        return;
    // A victim named by a friendly-fire label is excused.
    std::list<FixedString<0x30>>::iterator it = m_FriendlyFireOffLabels.begin();
    for (; it != m_FriendlyFireOffLabels.end(); ++it)
    {
        if (GetLabelObjectID(&*it) == reputation->VictimID)
            return;
    }
    int victimRep = 0;
    int shipRep;
    float attitude = 0.0f;
    pub::SpaceObj::GetRep(reputation->VictimID, victimRep);
    pub::SpaceObj::GetRep(reputation->AttackerID, shipRep);
    pub::Reputation::GetAttitude(victimRep, shipRep, attitude);
    if (attitude > 0.2f)
    {
        SetDesiredMissionState(MISSION_STATE_FAIL, ATTACKED_FRIENDLY_STRID);
        return;
    }
    // A NaN attitude does not fail.
    if (attitude >= -0.2f)
        SetDesiredMissionState(MISSION_STATE_FAIL, ATTACKED_NEUTRAL_STRID);
}

// Retail: 0x06eba8f0
void CMissionScript::OnPlayerMissionChanged(pub::Controller::PlayerMissionChangedMessage const* changed)
{
    if (FindContentPlayerState(PlayerID) != nullptr && PlayerState->GetShipObject() != nullptr
        && changed->MissionControllerID != ControllerID)
    {
        MissionRTC restart;
        // The first unfinished script with a mission text (MissionTextID) is restarted, while
        // the player has a base.
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        for (; it != m_RTCScripts.end(); ++it)
        {
            if (it->Encounter == nullptr || it->Encounter->MissionTextID == 0 ||
                it->Finished != 0)
            {
                continue;
            }
            CContentBase* const base = PlayerState->GetBaseRecord();
            if (base == nullptr)
                continue;
            restart.Path = it->Path.Data;
            restart.Repeatable = it->Repeatable;
            base->RemoveBarScene(it->BarSceneHandle, nullptr);
            it->BarSceneHandle = -1;
            delete it->Encounter;
            it->Encounter = nullptr;
            m_RTCScripts.erase(it);
            break;
        }
        if (restart.Path.Length != 0)
        {
            StartRTCScript(&restart);
            m_RTCScripts.push_back(restart);
        }
    }
    // Without a mission (MissionControllerID 0) the player's first objective is resent with its
    // type or-ed with 0x30. A player with no objective has nothing to resend.
    if (changed->MissionControllerID != 0)
        return;
    CMissionPlayer* player = FindPlayer(PlayerID);
    if (player == nullptr)
        return;
    CMissionObjective* first = player->GetObjectives().GetFront();
    if (first == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Mission controller 0x%08x: player %u has no objective "
                "when the player's mission ends; no objective is resent\n",
                "MissionScript.cpp", __LINE__, ControllerID, PlayerID);
        return;
    }
    unsigned int const savedType = first->Objective.Type;
    first->Objective.Type = savedType | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING;
    player->SetForceResendObjectives(true);
    player->SendObjectives();
    player->SetForceResendObjectives(false);
    first->Objective.Type = savedType;
}

// The player state is not null-tested.
// Retail: 0x06ebabb0
void CMissionScript::SaveMissionState(FILE* file)
{
    fprintf(file, "mission_accepted = %d\n", PlayerState->GetLiveMission() == ControllerID ? 1 : 0);
    fprintf(file, g_SpacePopAttackClamp == 1 ? "att_clamp = true\n" : "att_clamp = false\n");
    fprintf(file, SpacePopGetEncounterEnabled() == 1 ? "tradelane_attacks = true\n"
                                                      : "tradelane_attacks = false\n");
    fprintf(file, g_MissionScanClamp == 1 ? "scan_clamp = true\n" : "scan_clamp = false\n");
    fprintf(file, ContentIsGcsClampEnabled() ? "gcs_clamp = true\n" : "gcs_clamp = false\n");
    fprintf(file, SpacePopGetHostileClamp() == 1 ? "hostile_clamp = true\n"
                                                  : "hostile_clamp = false \n");
    fprintf(file, SpacePopGetPopulationEnabled() != 0 ? "random_pop = true\n"
                                                       : "random_pop = false\n");
    fprintf(file, "msn_offer = %d\n", MissionOffer.GetMadLibID());
    fprintf(file, "msn_title = %d\n", MissionTitle.GetMadLibID());
    if (m_NNPath.IsActive())
        m_NNPath.Save(file);
    if (TriggerSavePending != 0)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", m_SaveTriggerID);
        return;
    }
    std::list<MissionRTC>::iterator scriptIt = m_RTCScripts.begin();
    for (; scriptIt != m_RTCScripts.end(); ++scriptIt)
    {
        if (scriptIt->Finished != 0)
            continue;
        fprintf(file, "rtc = %s, %s\n", scriptIt->Path.Data, scriptIt->Repeatable != 0 ? "true" : "false");
    }
    std::list<MissionAmbientScene>::iterator sceneIt = AmbientScenes.begin();
    for (; sceneIt != AmbientScenes.end(); ++sceneIt)
        fprintf(file, "ambi_scene = %s, %u, %u\n", sceneIt->Path.Data, sceneIt->RoomID,
                sceneIt->BaseID);
    std::list<FixedString<0x30>>::iterator labelIt = m_FriendlyFireOffLabels.begin();
    for (; labelIt != m_FriendlyFireOffLabels.end(); ++labelIt)
        fprintf(file, "friendly_fire_excused = %s\n", labelIt->Data);
    fprintf(file, "story_cue = %d\n", m_StoryCue);
    // A [TriggerSave] per active trigger with its condition's Save.
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", (*activeIt)->first);
        (*activeIt)->second.Condition->Save(file);
    }
}

// Four local flags: [MissionState] seen (the [NNObjective]
// gate), the RTC list released, the active triggers dropped, the objectives cleared. The
// header loop ends at [BStoryMissionDone]; any other header is skipped.
// Retail: 0x06ebae10
void CMissionScript::LoadMissionState(INIReader* reader)
{
    bool missionStateSeen = false;
    bool rtcReleased = false;
    bool triggersDropped = false;
    bool objectivesCleared = false;
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("MissionState"))
        {
            m_NeedsObjectiveRenumber = 1;
            missionStateSeen = true;
            while (reader->ReadValue())
            {
                if (reader->IsValue("rtc"))
                {
                    // The first "rtc" releases the started scripts.
                    if (!rtcReleased)
                        ReleaseRTCScripts();
                    MissionRTC script;
                    script.Path = reader->GetValueString(0);
                    script.Repeatable = reader->GetValueBool(1) ? 1 : 0;
                    m_RTCScripts.push_back(script);
                    rtcReleased = true;
                    continue;
                }
                if (reader->IsValue("ambi_scene"))
                {
                    // The original also fills an AmbientScriptDescription on the stack that is
                    // never passed anywhere.
                    MissionAmbientScene scene;
                    scene.Path.Clear();
                    scene.Handle = -1;
                    scene.RoomID = 0;
                    scene.BaseID = 0;
                    scene.Path = reader->GetValueString(0);
                    scene.RoomID = (unsigned int)reader->GetValueInt(1);
                    scene.BaseID = (unsigned int)reader->GetValueInt(2);
                    AmbientScenes.push_back(scene);
                    continue;
                }
                if (reader->IsValue("friendly_fire_excused"))
                {
                    FixedString<0x30> label;
                    label = reader->GetValueString(0);
                    m_FriendlyFireOffLabels.push_back(label);
                    continue;
                }
                if (reader->IsValue("mission_accepted"))
                {
                    if (reader->GetValueBool(0) != true)
                        continue;
                    if (FindContentPlayerState(PlayerID) == nullptr)
                        continue;
                    IDString objectiveIDs;
                    objectiveIDs.Clear();
                    PlayerState->JoinMissionAsGroup(ControllerID, 0, &objectiveIDs, false, 0);
                    if (m_StoryEvents != nullptr)
                        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_JoinedChapter,
                                                    ControllerID);
                    continue;
                }
                if (reader->IsValue("att_clamp"))
                {
                    // Written directly, not through a setter.
                    g_SpacePopAttackClamp = reader->GetValueBool(0) ? 1 : 0;
                    continue;
                }
                if (reader->IsValue("tradelane_attacks"))
                {
                    SpacePopSetEncounterEnabled(reader->GetValueBool(0) ? 1 : 0);
                    continue;
                }
                if (reader->IsValue("scan_clamp"))
                {
                    g_MissionScanClamp = reader->GetValueBool(0) ? 1 : 0;
                    continue;
                }
                if (reader->IsValue("gcs_clamp"))
                {
                    SpacePopSetGcsClampEnabled(reader->GetValueBool(0) ? 1 : 0);
                    continue;
                }
                if (reader->IsValue("random_pop"))
                {
                    SpacePopSetPopulationEnabled(reader->GetValueBool(0) ? 1 : 0);
                    continue;
                }
                if (reader->IsValue("hostile_clamp"))
                {
                    SpacePopSetHostileClamp(reader->GetValueBool(0) ? 1 : 0);
                    continue;
                }
                // A non-zero id rebuilds the offer / title mad lib (value 0 is read again).
                FmtStr* madLib = nullptr;
                if (reader->IsValue("msn_offer"))
                {
                    if (reader->GetValueInt(0) != 0)
                        madLib = &MissionOffer;
                }
                else if (reader->IsValue("msn_title"))
                {
                    if (reader->GetValueInt(0) != 0)
                        madLib = &MissionTitle;
                }
                else if (reader->IsValue("nnpath"))
                {
                    HideAllObjectives();
                    m_NNPath.Load(reader, this);
                    continue;
                }
                if (madLib == nullptr)
                    continue;

                madLib->Reset();
                madLib->BeginMadLib((unsigned int)reader->GetValueInt(0));
                madLib->EndMadLib();
            }
            continue;
        }
        if (reader->IsHeader("TriggerSave"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("trigger"))
                    continue;
                // The first "trigger" drops the active list (the triggers' states untouched),
                // m_InitiallyActive and m_PendingActivations.
                if (!triggersDropped)
                {
                    m_ActiveTriggers.clear();
                    m_InitiallyActive.clear();
                    m_PendingActivations.clear();
                }
                // {value 0, value 0} unique into m_InitiallyActive (activated by
                // MISSION_START). The key is the second read, the value the first.
                unsigned int const firstRead = (unsigned int)reader->GetValueInt(0);
                unsigned int const secondRead = (unsigned int)reader->GetValueInt(0);
                m_InitiallyActive.insert(
                    std::map<unsigned int, unsigned int>::value_type(secondRead, firstRead));
                // Every trigger with value 0 as its id (read a third time) loads its condition.
                unsigned int const triggerID = (unsigned int)reader->GetValueInt(0);
                TriggerMap::iterator it = m_TriggerMap.begin();
                for (; it != m_TriggerMap.end(); ++it)
                {
                    if (it->first == triggerID)
                        it->second.Condition->Load(reader);
                }
                triggersDropped = true;
            }
            continue;
        }
        if (reader->IsHeader("NNObjective") && missionStateSeen)
        {
            // The first one clears every objective. GetFirstPlayer() is not null-tested.
            if (!objectivesCleared)
            {
                ClearObjectives();
                objectivesCleared = true;
            }
            LoadNNObjective(reader, this, &GetFirstPlayer()->GetObjectives());
            continue;
        }
        if (reader->IsHeader("BStoryMissionDone"))
            return;
    }
}

// NPC_SHIP_CREATED passes (*parms, 0).
// Retail: 0x06ebb620
void CMissionScript::SubmitNpcPersonality(CContentNpcShip* npc, int mode)
{
    if (npc == nullptr)
        return;
    unsigned int const flid = npc->SpaceObjID;
    pub::AI::Personality localPersonality;
    if (!pub::AI::GetPersonality(flid, localPersonality))
        return;
    if (mode == 0)
    {
        localPersonality.JobParams.RangeThreshold = 0;
        localPersonality.JobParams.SceneToughnessThreshold = 4;
        localPersonality.JobParams.LootPreferenceMask = 0;
        localPersonality.JobParams.FleeSceneThreatStyle = 4;
        localPersonality.JobParams.FleeWhenHullDamagedPercent = 0;
        localPersonality.JobParams.FleeWhenLeaderFleesStyle = 0;
        localPersonality.JobParams.FleeNoWeaponsStyle = 0;
    }
    else if (mode == 1)
    {
        // The job fields come from the ship's own pilot or, when that is empty, from the
        // pilot of its npcships entry.
        pub::AI::Personality pilotPersonality;
        IDString pilotID = npc->GetPilotID();
        bool loaded = false;
        if (pilotID.IsEmpty())
        {
            NpcShipArch* const arch = FindNpcShipArchByShip(npc->GetShipArchID(), &g_NpcShipArchs);
            if (arch != nullptr)
                loaded = GetPilotPersonality(&arch->Pilot.ID, &pilotPersonality);
        }
        else
        {
            loaded = GetPilotPersonality(&pilotID.ID, &pilotPersonality);
        }
        if (loaded)
        {
            localPersonality.JobParams.FleeSceneThreatStyle = pilotPersonality.JobParams.FleeSceneThreatStyle;
            localPersonality.JobParams.FleeWhenHullDamagedPercent = pilotPersonality.JobParams.FleeWhenHullDamagedPercent;
            localPersonality.JobParams.FleeWhenLeaderFleesStyle = pilotPersonality.JobParams.FleeWhenLeaderFleesStyle;
            localPersonality.JobParams.FleeNoWeaponsStyle = pilotPersonality.JobParams.FleeNoWeaponsStyle;
            localPersonality.JobParams.SceneToughnessThreshold = pilotPersonality.JobParams.SceneToughnessThreshold;
            localPersonality.JobParams.RangeThreshold = pilotPersonality.JobParams.RangeThreshold;
            localPersonality.JobParams.LootPreferenceMask = pilotPersonality.JobParams.LootPreferenceMask;
        }
    }
    pub::AI::CSetPersonalityParams params;
    params.SetPersonality = 1;
    params.Value = localPersonality;
    params.StateGraphID = pub::AI::GetStateGraphID(flid);
    // The NPC's CContentCallback and CDirectiveCallback bases.
    params.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(npc);
    params.DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(npc);
    pub::AI::SubmitState(flid, &params);
}
