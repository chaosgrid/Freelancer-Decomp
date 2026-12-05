// The script mission and its trigger engine declared in MissionScript.h: loading of the
// mission ini and [Trigger] sections, trigger dispatch, mission state changes, RTC scripts and
// the mission save and load.
//
// Retail: Content.dll, TU21 (06eb7360-06ed3d90).

#include "MissionScript.h"
#include "Core/StaticIDs.h"   // TU21's 16 static-init thunks 06eb7360-06eb7540
#include "Core/DefaultID.h"   // TU21's "default" thunk 06eb7560
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"
#include "MissionAct.h"
#include "MissionNag.h"
#include "MissionCnd.h"
#include "MissionDialogs.h"
#include "MissionObjList.h"     // CreateObjListDirective, CObjListAvoidance (FUN_06eb8d10)
#include "Core/ContentRef.h"          // RefHandle
#include "NPCs/ContentShipBase.h"       // CContentShipBase::SetDirectives
#include "SpaceSupport/DockQueues.h"
#include "NPCs/NpcArchetypes.h"
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Bases/RTCScripts.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"       // the records of controller messages 0x18, 0x39

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string.h>
#include <windows.h>

// DAT_06fd1c79 (see MissionScript.h).
unsigned char g_MissionScanClamp = 0;

// DAT_06fcf018: stored 0 by the TU21 ctor; retail never reads it.
unsigned int g_MissionScriptDat06Fcf018 = 0;

// Constants local to this file.
namespace
{
    int const MISSION_STATE_FAIL_ALIAS = MISSION_STATE_FAIL;
    int const MISSION_STATE_SUCCEED_ALIAS = MISSION_STATE_SUCCEED;
    int const MISSION_STATE_NO_STATE_ALIAS = MISSION_STATE_NO_STATE;
} // namespace

// =======================================================================================
// Retail trigger engine (TU21). See MissionScript.h.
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

    // One Cnd_* key of FUN_06ebb850: the class and the message ids pushed into trigger +0x18
    // after Parse.
    using pub::Controller::Message;

    struct CndFactoryEntry
    {
        char const* name;
        CCnd* (*create)(CMissionScript* mission);
        int eventCount;
        Message eventIDs[3];   // past EventCount: unused (value-initialized)
    };

    // In the order of the is_value chain.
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

    // One Act_* key of FUN_06ebb850 (new, ctor, Parse, push_back into trigger +0x08 with
    // FUN_06ecfc30, FUN_06ebf700 with trigger +0x2c).
    struct ActFactoryEntry
    {
        char const* name;
        CAct* (*create)(CMissionScript* mission);
    };

    // In the order of the is_value chain.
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

// FUN_06ebb850. A second Cnd_* key replaces the condition without deleting the first (a leak,
// as retail). An unknown InitState and "repeatable = false" leave the field.
void Trigger::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        bool matched = false;
        for (int index = 0; index < (int)(sizeof(g_CndFactory) / sizeof(g_CndFactory[0]));
             ++index)
        {
            CndFactoryEntry const& entry = g_CndFactory[index];
            if (!reader->IsValue(entry.name))
                continue;
            CCnd* const condition = entry.create(m_Mission);
            this->m_Condition = condition;
            condition->Parse(*reader);
            for (int eventIndex = 0; eventIndex < entry.eventCount; ++eventIndex)
                m_EventIDs.push_back(entry.eventIDs[eventIndex]);
            this->m_Condition->SetTriggerID(m_ID);
            matched = true;
            break;
        }
        if (matched)
            continue;
        for (int index = 0; index < (int)(sizeof(g_ActFactory) / sizeof(g_ActFactory[0]));
             ++index)
        {
            ActFactoryEntry const& entry = g_ActFactory[index];
            if (!reader->IsValue(entry.name))
                continue;
            CAct* const action = entry.create(m_Mission);
            action->Parse(*reader);
            m_Actions.push_back(action);
            action->SetTriggerID(m_ID);
            matched = true;
            break;
        }
        if (matched)
            continue;
        if (reader->IsValue("InitState"))
        {
            char const* const stateName = reader->GetValueString(0);
            if (_stricmp("ACTIVE", stateName) == 0)
                m_State = TRIGGER_STATE_ACTIVE;
            else if (_stricmp("INACTIVE", stateName) == 0)
                m_State = TRIGGER_STATE_INACTIVE;
            else if (_stricmp("COMPLETE", stateName) == 0)
                m_State = TRIGGER_STATE_COMPLETE;
            continue;
        }
        if (reader->IsValue("repeatable"))
        {
            if (reader->GetValueBool(0))
                m_Repeatable = 1;
            continue;
        }
        // Retail tests "system" and ignores the result.
        reader->IsValue("system");
    }
}

// FUN_06eb84c0 [Trigger] branch, after is_header("Trigger").
void CMissionScript::LoadTriggerSection(INIReader* reader)
{
    unsigned int triggerID = 0;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            triggerID = CreateID(reader->GetValueString(0));
            // A known nickname is skipped.
            if (m_TriggerMap.find(triggerID) != m_TriggerMap.end())
                continue;
            Trigger trigger;
            trigger.m_State = TRIGGER_STATE_INACTIVE;
            trigger.m_Condition = nullptr;
            trigger.m_Mission = this;
            trigger.m_Repeatable = 0;
            trigger.m_ID = triggerID;
            trigger.Load(reader);
            // The copies share the condition and action pointers.
            m_TriggerMap.insert(TriggerMap::value_type(triggerID, trigger));
            // An InitState ACTIVE trigger also goes into +0x1e4 as {id, id}.
            if (trigger.m_State == TRIGGER_STATE_ACTIVE)
                m_InitiallyActive.insert(
                    std::map<unsigned int, unsigned int>::value_type(triggerID, triggerID));
            continue;
        }
        // "State" goes through vtbl +0x68 and the result is dropped.
        if (reader->IsValue("State"))
            (void)MissionStateFromName(reader->GetValueString(0));
    }
}

// FUN_06ebb830.
void Trigger::Rearm()
{
    m_State = TRIGGER_STATE_ACTIVE;
    if (m_Condition != nullptr)
        m_Condition->OnActivate();
}

// FUN_06ebb7f0.
void Trigger::DeleteContents()
{
    if (m_Condition != nullptr)
        delete m_Condition;
    std::list<CAct*>::iterator it = m_Actions.begin();
    for (; it != m_Actions.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
    }
}

// FUN_06eb82c0.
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
    trigger.m_State = TRIGGER_STATE_ACTIVE;
    if (trigger.m_Condition != nullptr)
        trigger.m_Condition->OnActivate();

    // State is re-read; the condition is called without a null check. -1 is no message id:
    // the activation probe.
    if (trigger.m_State == TRIGGER_STATE_ACTIVE &&
        trigger.m_Condition->Matches((Message)(-1), nullptr))
    {
        trigger.m_State = TRIGGER_STATE_COMPLETE;
        std::list<CAct*>::iterator actIt = trigger.m_Actions.begin();
        for (; actIt != trigger.m_Actions.end(); ++actIt)
            (*actIt)->Execute();
        // Trigger::Rearm inlined.
        if (trigger.m_Repeatable != 0)
        {
            trigger.m_State = TRIGGER_STATE_ACTIVE;
            if (trigger.m_Condition != nullptr)
                trigger.m_Condition->OnActivate();
        }
    }

    if (trigger.m_State != TRIGGER_STATE_COMPLETE)
        m_ActiveTriggers.push_back(found);
}

// FUN_06eb83e0.
void CMissionScript::DeactivateTrigger(unsigned int const* triggerID)
{
    // Only the first active node with this key whose trigger is not COMPLETE.
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        Trigger& trigger = (*activeIt)->second;
        if ((*activeIt)->first == *triggerID && trigger.m_State != TRIGGER_STATE_COMPLETE)
        {
            trigger.m_State = TRIGGER_STATE_INACTIVE;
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

// FUN_06eb9af0. *EventId is the message id the caller (FUN_06eb8f50) stored in its local.
void CMissionScript::DispatchTriggerEvent(Message const* eventID, void const* eventParms)
{
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    while (activeIt != m_ActiveTriggers.end())
    {
        Trigger& trigger = (*activeIt)->second;

        bool listens = false;
        std::vector<Message>::iterator eventIt = trigger.m_EventIDs.begin();
        for (; eventIt != trigger.m_EventIDs.end(); ++eventIt)
        {
            if (*eventIt == *eventID)
            {
                listens = true;
                break;
            }
        }

        // Only ACTIVE triggers are evaluated; others are skipped, never erased.
        if (listens && trigger.m_State == TRIGGER_STATE_ACTIVE)
        {
            if (trigger.m_Condition->Matches(*eventID, eventParms))
            {
                trigger.m_State = TRIGGER_STATE_COMPLETE;
                std::list<CAct*>::iterator actIt = trigger.m_Actions.begin();
                for (; actIt != trigger.m_Actions.end(); ++actIt)
                    (*actIt)->Execute();
                if (trigger.m_Repeatable != 0)
                    trigger.Rearm();
            }
            if (trigger.m_State == TRIGGER_STATE_COMPLETE)
            {
                activeIt = m_ActiveTriggers.erase(activeIt);
                continue;
            }
        }
        ++activeIt;
    }

    // Drain the pending map front to back. Retail also looks the source id up in the trigger
    // map and discards the result; that lookup has no side effect and is not reproduced.
    while (!m_PendingActivations.empty())
    {
        std::map<unsigned int, unsigned int>::iterator first = m_PendingActivations.begin();
        unsigned int targetID = first->first;
        m_PendingActivations.erase(first);
        ActivateTrigger(&targetID);
    }
    m_PendingActivations.clear();
}

// FUN_06eb9c60.
void CMissionScript::TickTimers(float deltaSeconds)
{
    std::list<MissionTimer>::iterator it = m_Timers.begin();
    while (it != m_Timers.end())
    {
        it->remaining = it->remaining - deltaSeconds;
        // DAT_06fb444c; unordered does not run.
        if (it->remaining <= 0.0f)
        {
            if (it->action != nullptr)
                it->action->Execute();
            it = m_Timers.erase(it);
            continue;
        }
        ++it;
    }
}

// LAB_06eb8260 (names at DAT_06fb47c0).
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

// LAB_06eb9730.
void CMissionScript::SetDesiredMissionState(int state, unsigned int madLibID)
{
    if (m_IgnoreFail == 1 && state == MISSION_STATE_FAIL_ALIAS)
        return;
    m_MissionState = state;
    m_StateMessageID = madLibID;
}

// FUN_06eb8f50 case 0x1000.
void ActivateInitialMissionTriggers(CMissionScript* script)
{
    std::map<unsigned int, unsigned int>::iterator it = script->m_InitiallyActive.begin();
    for (; it != script->m_InitiallyActive.end(); ++it)
        script->ActivateTrigger(&it->first);
}

// Helpers local to this file.
namespace
{
    // The script's +0x10 (Roles._First) passed as FindCharacter's role: the first role's
    // TString at +0x00; retail passes the raw pointer, null for an empty vector.
    FixedString<32> const* GetFirstRTCRole(CharacterEncounter const* script)
    {
        if (script->m_Roles.empty())
            return nullptr;
        return &script->m_Roles.front().role;
    }
} // namespace

// FUN_06eba430.
void CMissionScript::RemoveRTC(FixedString<0x80> const* path)
{
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (strcmp(it->path.data, path->data) != 0)
            continue;
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            continue;
        // Any miss below still marks the script finished.
        CContentBase* const base = m_PlayerState->GetBaseRecord();
        if (base != nullptr)
        {
            BaseRoomState* const room = base->FindRoomState(&m_CurrentLocationID);
            if (room != nullptr && it->encounter != nullptr &&
                FindContentPlayerState(m_PlayerID) != nullptr)
            {
                BarCharacterList::iterator character;
                if (room->FindCharacter(GetFirstRTCRole(it->encounter), m_PlayerID,
                                        &character))
                {
                    character->SetBehavior((unsigned long)(-1));
                }
            }
        }
        it->finished = 1;
    }
}

// FUN_06ebb540.
void CMissionScript::MovePlayer(Vector const* position, float radiusSq)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    CContentPlayerShip* const ship = m_PlayerState->m_ShipObject;
    if (ship == nullptr)
        return;
    // Each delta is stored as a float.
    Vector shipPosition;
    ship->GetPosition(&shipPosition);
    float const deltaX = shipPosition.x - position->x;
    float const deltaY = shipPosition.y - position->y;
    float const deltaZ = shipPosition.z - position->z;
    // (y*y + z*z) + x*x on the x87 stack; only a distance strictly beyond the radius (and not
    // unordered) moves the ship.
    double const distanceSq = (double)deltaY * deltaY
                              + (double)deltaZ * deltaZ
                              + (double)deltaX * deltaX;
    if (!(distanceSq > (double)radiusSq))
        return;
    // The player's system record is not null-checked.
    Vector currentPosition;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(ship->m_SpaceObjID, currentPosition, currentOrientation);
    unsigned int const systemID = m_PlayerState->GetSystemRecord()->m_SystemID;
    unsigned int const shipID = m_PlayerState->m_ShipObject->m_SpaceObjID;
    RelocateShip(&shipID, &systemID, position, &currentOrientation);
}

// =======================================================================================
// CMissionScript (TU21 script mission, vtable 06fb4710)
// =======================================================================================

// FUN_06eb75a0. Slots 18 and 2 are called directly, not through the vtable.
// +0x2b4/+0x2b8/+0x2c0/+0x2c4 and +0x308 are left to the mission ctors.
CMissionScript::CMissionScript(unsigned int const* inControllerID,
                               CStoryMissionCreateParms const* parms)
    : CMissionObject(inControllerID, parms)
    , m_StoryEvents(nullptr)
    , m_PreviousMissionState(MISSION_STATE_NO_STATE)
    , m_MissionState(MISSION_STATE_NO_STATE)
    // Retail stores 0 (06eb7793); the port stores freelancer.ini [Developer]
    // missions_cannot_fail (0 when absent).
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
    g_MissionScriptDat06Fcf018 = 0;
    CMissionObject::SetPlayer(parms->m_PlayerID);
    m_StoryEvents = parms->m_StoryEvents;
    CMissionObject::GetOrCreatePlayer(m_PlayerID);
    m_ElapsedTime = 0.0f;
}

// FUN_06eb7d30; the remaining members, then the TU38 base (FUN_06f0ed00), die afterwards.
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
    std::map<unsigned int, CMissionNag*>::iterator nagIt = m_Nags.begin();
    while (nagIt != m_Nags.end())
    {
        if (nagIt->second != nullptr)
            delete nagIt->second;
        nagIt = m_Nags.erase(nagIt);
    }
    m_FriendlyFireOffLabels.clear();
    std::list<MissionAmbientScene>::iterator sceneIt = m_AmbientScenes.begin();
    for (; sceneIt != m_AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->handle != -1)
        {
            unsigned long handle = (unsigned long)sceneIt->handle;
            pub::GF::AmbientScriptDestroy(&handle);
            sceneIt->handle = -1;
        }
    }
    m_AmbientScenes.clear();
}

// FUN_06eb8b70.
void CMissionScript::ReleaseRTCScripts()
{
    CContentBase* base = nullptr;
    if (FindContentPlayerState(m_PlayerID) != nullptr)
        base = m_PlayerState->GetBaseRecord();
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (it->encounter == nullptr)
            continue;
        if (base != nullptr && it->barSceneHandle != -1)
        {
            // RemoveBarScene = FUN_06ea9fc0.
            base->RemoveBarScene(it->barSceneHandle, nullptr);
            it->barSceneHandle = -1;
        }
        // FUN_06eb8c40 is the script's member-wise teardown.
        delete it->encounter;
        it->encounter = nullptr;
    }
    m_RTCScripts.clear();
}

// FUN_06eb8a20.
void CMissionScript::StartRTCScript(MissionRTC* rtc)
{
    // operator new(0x54) + FUN_06ed4420.
    CharacterEncounter* script = new CharacterEncounter();
    if (FindContentPlayerState(m_PlayerID) != nullptr)
    {
        CContentBase* base = m_PlayerState->GetBaseRecord();
        // Load = FUN_06ed44a0; the script's base must be the player's.
        if (base != nullptr && script->Load(rtc->path.data) && base->m_BaseID == script->m_BaseID)
        {
            // A mission text without a live mission takes the loaded text id.
            if (script->m_MissionTextID != 0 && (m_PlayerState->GetLiveMission() & ID_VALUE_MASK) == 0)
                script->m_MissionTextID = script->m_LoadedMissionTextID;
            // AllocateFormationID = FUN_06efeb00, CreateBarScene = FUN_06ea9640.
            script->m_SequenceID = AllocateFormationID();
            rtc->barSceneHandle = base->CreateBarScene(script, m_PlayerID, m_ControllerID);
            rtc->encounter = script;
            return;
        }
    }
    delete script;
}

// FUN_06eb8d10.
void CMissionScript::RevertStaticCam()
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    // The ship id is not masked here.
    m_CutsceneActive = 0;
    pub::SpaceObj::SetInvincible(m_PlayerState->GetShipID(), false, true, 0.0f);
    m_NagClamp = 0;
    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.begin();
    for (; npcIt != m_NpcObjects.end(); ++npcIt)
        npcIt->second->SetCommMuted(false);
    // The player ship gets one new Avoidance(true) directive.
    CContentPlayerShip* const ship = m_PlayerState->m_ShipObject;
    if (ship != nullptr)
    {
        MissionDirectiveList directives;
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_AVOIDANCE, &directive.pointer);
        static_cast<CObjListAvoidance*>(directive.pointer)->SetAvoidance(true);
        directives.m_Items.push_back(directive.pointer);
        directive.pointer->AddRef();
        ship->SetDirectives(&directives.m_Items, 0);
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

// LAB_06eba010 (m_NNPath.bActive is +0x290).
void CMissionScript::UpdateObjectiveTimer(Message messageID, void const* messageParms)
{
    if (m_NNPath.m_Active != 0)
        return;
    CMissionObject::UpdateObjectiveTimer(messageID, messageParms);
}

// FUN_06ebab90.
void CMissionScript::OnNpcSystemEnter(void const* parms)
{
    Message eventID = Message::NPC_SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, parms);
}

// FUN_06eb9aa0. OnMissionFail / OnMissionSucceed are vtbl +0x60 / +0x5c; OnMissionEvent is
// m_StoryEvents vtbl 0.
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
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_SUCCEEDED, (unsigned int)m_JoinedChapter, m_ControllerID);
}

// FUN_06eb9760: the default mad lib 1 becomes 0x4cf.
void CMissionScript::OnMissionSucceed()
{
    if (m_StateMessageID != 0 && FindContentPlayerState(m_PlayerID) != nullptr)
    {
        if (m_StateMessageID == 1)
            m_StateMessageID = 0x4cf;
        FmtStr missionMsg;
        missionMsg.BeginMadLib(m_StateMessageID);
        missionMsg.EndMadLib();
        pub::Player::DisplayMissionMessage(m_PlayerID, missionMsg, MISSION_MSG_SUCCESS, true);
        // FUN_06f49090.
        m_PlayerState->CountRandomMissionCompleted(7);
        DestroyMissionObjects();
    }
    CMissionObject::OnMissionSucceed();
}

// LAB_06eb9870: the default mad lib 1 becomes 0x412.
void CMissionScript::OnMissionFail()
{
    if (m_StateMessageID == 1)
        m_StateMessageID = 0x412;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    missionMsg.EndMadLib();
    pub::Player::DisplayMissionMessage(m_PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    std::map<unsigned int, CContentNpcShip*>::iterator it = m_NpcObjects.begin();
    for (; it != m_NpcObjects.end(); ++it)
        it->second->SetCommMuted(true);
    DestroyMissionObjects();
    CMissionObject::OnMissionFail();
}

// LAB_06eb8070.
void CMissionScript::EndMission()
{
    std::map<unsigned int, CMissionNag*>::iterator nagIt = m_Nags.begin();
    while (nagIt != m_Nags.end())
    {
        if (nagIt->second != nullptr)
            delete nagIt->second;
        nagIt = m_Nags.erase(nagIt);
    }
    // The timer actions stay owned by their triggers.
    m_Timers.clear();
    // Retail quirk: only a player without a ship gets lock_maneuvers(false), with that (unset)
    // ship id. The player state is not null-tested.
    if ((m_PlayerState->GetShipID() & ID_VALUE_MASK) == 0)
        pub::AI::LockManeuvers(m_PlayerState->GetShipID(), false);
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
        (*activeIt)->second.m_Condition->OnMissionEnd();
    ReleaseRTCScripts();
    m_FriendlyFireOffLabels.clear();
    m_RandEncs.clear();
    // The global dialog map DAT_06fcf260 (TU28).
    g_MissionDialogs.erase(g_MissionDialogs.begin(), g_MissionDialogs.end());
    // The SpacePop clamps back to their defaults.
    SpacePopSetAttackClamp(0);
    g_MissionScanClamp = 0;
    SpacePopSetEncounterEnabled(1);
    SpacePopSetPopulationEnabled(1);
    SpacePopClearExclusionSpheres();
    SpacePopSetHostileClamp(1);
    if (FindContentPlayerState(m_PlayerID) != nullptr)
    {
        m_PlayerState->SetDockAccess(1, nullptr);
        m_PlayerState->SetTradelaneAccess(1, nullptr);
        pub::Audio::CancelMusic(m_PlayerID);
    }
    m_Invulnerables.clear();
    m_DecloakedNames.clear();
    m_MarkObjNames.clear();
    CMissionObject::EndMission();
}

// Inlined by FUN_06eb84c0 and the Act_* comm senders (insert FUN_06ed1d30).
void CMissionScript::AddDialogCostume(Costume const* speakerCostume)
{
    std::vector<Costume>::iterator it = m_DialogCostumes.begin();
    for (; it != m_DialogCostumes.end(); ++it)
    {
        if (*it == *speakerCostume) // Costume::operator==, FUN_06eb8ef0
            return;
    }
    m_DialogCostumes.push_back(*speakerCostume);
}

// FUN_06eb84c0.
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
        // DAT_06fb43a0 = "NPC".
        if (reader->IsHeader("NPC"))
        {
            // LoadMsnNpc = FUN_06f31470; a duplicate id keeps the first block.
            MsnNpc npc;
            IDString nickname;
            nickname.Clear();
            LoadMsnNpc(&nickname, &npc, reader);
            m_MissionNpcs.insert(std::map<unsigned int, MsnNpc>::value_type(nickname.m_ID, npc));
            continue;
        }
        if (!reader->IsHeader("Dialog"))
            continue;

        // Every "line" spoken to "Player": the speaker's costume goes into +0x31c.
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

// FUN_06eb8f50. Every case ends either with the TU38 body (FUN_06f0f150) and the tail, or the
// tail only; the tail runs the NN path and the nag objects unless the mission is ending, then
// always vtbl +0x78.
void CMissionScript::HandleMissionMessage(Message messageID, void const* messageParms)
{
    // Nothing at all without a live player state.
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;

    Message eventID = messageID;
    bool baseBody = true;

    switch (messageID)
    {
    case Message::BASE_ENTER:
    {
        pub::Controller::BaseMessage const* const baseEnter =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseEnter->playerID == m_PlayerID)
            OnBaseEnter(baseEnter);
        break;
    }
    case Message::BASE_EXIT:
    {
        pub::Controller::BaseMessage const* const baseExit =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseExit->playerID == m_PlayerID)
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
        // The TU38 body runs inside, only when the gate passes.
        baseBody = false;
        pub::Controller::PlayerSaveMessage const* const save =
            static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
        if (save->playerID != m_PlayerID || !pub::SinglePlayer())
            break;
        FILE* file = save->file;
        fprintf(file, "\n[MissionState]\n");
        SaveMissionState(file);
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        fprintf(file, "\n[BStoryMissionDone]\n");
        m_TriggerSavePending = 0;
        break;
    }
    case Message::PLAYER_LOAD:
    {
        pub::Controller::PlayerLoadMessage const* const load =
            static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
        m_PlayerState = FindContentPlayerState(m_PlayerID);
        if (m_PlayerState == nullptr)
        {
            m_PendingDestroy = 1;
            SetPlayer(0);
        }
        else if (load->playerID == m_PlayerID)
        {
            INIReader* reader = load->reader;
            INIReader::State savedState;
            reader->GetState(savedState);
            reader->Reset();
            LoadMissionState(reader);
            reader->SetState(savedState);
        }
        // The TU38 body only while a player state is live.
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            baseBody = false;
        break;
    }
    case Message::PLAYER_LAUNCH:
        if (static_cast<pub::Controller::PlayerLaunchMessage const*>(messageParms)->playerID == m_PlayerID)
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
        m_PlayerState = FindContentPlayerState(m_PlayerID);
        if (m_PlayerState == nullptr)
        {
            m_PendingDestroy = 1;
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
        MissionLoot* found = FindLootByID(&acquired->lootID);
        if (found != nullptr)
            found->m_SubObjID = acquired->subObjID;
        break;
    }
    case Message::GF_OBJ_SELECT:
    {
        pub::Controller::BarCharacterSelectMessage const* const select =
            static_cast<pub::Controller::BarCharacterSelectMessage const*>(messageParms);
        if (m_PlayerID == select->playerID)
            OnCharacterSelect(select);
        break;
    }
    case Message::HEARTBEAT:
    {
        // Event 0x20 gets a local copy of dt, event 0x1011 no parms, the TU38 body the real
        // parms.
        float deltaSeconds = *static_cast<float const*>(messageParms);
        m_ElapsedTime = deltaSeconds + m_ElapsedTime;
        TickTimers(deltaSeconds);
        DispatchTriggerEvent(&eventID, &deltaSeconds);
        eventID = Message::TETHER_OBJECT;
        DispatchTriggerEvent(&eventID, nullptr);
        break;
    }
    case Message::ABORT_MISSION:
        // The TU38 body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        OnAbortMission(static_cast<pub::Controller::AbortMissionMessage const*>(messageParms));
        baseBody = false;
        break;
    case Message::LOCATION_ENTER:
    {
        // The location enter on the player's base is remembered.
        pub::Controller::LocationMessage const* const location =
            static_cast<pub::Controller::LocationMessage const*>(messageParms);
        if (m_PlayerID == location->playerID && FindContentPlayerState(m_PlayerID) != nullptr)
        {
            if (m_PlayerState->GetBaseRecord() != nullptr)
                m_CurrentLocationID = location->locationID;
            DispatchTriggerEvent(&eventID, messageParms);
        }
        break;
    }
    case Message::LOCATION_EXIT:
    {
        pub::Controller::LocationMessage const* const location =
            static_cast<pub::Controller::LocationMessage const*>(messageParms);
        if (m_PlayerID == location->playerID)
            OnLocationExit(location);
        break;
    }
    case Message::MISSION_RESPONSE:
    {
        pub::Controller::MissionResponseMessage const* const response =
            static_cast<pub::Controller::MissionResponseMessage const*>(messageParms);
        if (response->playerID == m_PlayerID && response->offerID == m_ControllerID)
            OnOfferResponse(response);
        break;
    }
    case Message::POP_UP_DIALOG:
    {
        // The answer to the reputation pop-up.
        pub::Controller::PopUpDialogMessage const* const dialog =
            static_cast<pub::Controller::PopUpDialogMessage const*>(messageParms);
        if (dialog->playerID == m_PlayerID)
        {
            if (m_RepPopUpShown != 0)
            {
                if ((dialog->buttons & 1) != 0)
                {
                    int playerRep = -1;
                    pub::Player::GetRep(m_PlayerID, playerRep);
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
        // The TU38 body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        pub::Controller::SpaceEnterMessage const* const spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms);
        if (spaceEnter->playerID == m_PlayerID)
            OnSpaceEnter(spaceEnter);
        baseBody = false;
        break;
    }
    case Message::SPACE_EXIT:
        // The TU38 body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        if (static_cast<pub::Controller::SpaceExitMessage const*>(messageParms)->playerID == m_PlayerID)
            DispatchTriggerEvent(&eventID, messageParms);
        baseBody = false;
        break;
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(static_cast<ObjectDestroyedMessage const*>(messageParms));
        break;
    case Message::SYSTEM_EXIT:
        if (static_cast<pub::Controller::SystemExitMessage const*>(messageParms)->playerID == m_PlayerID)
            DispatchTriggerEvent(&eventID, messageParms);
        break;
    case Message::SYSTEM_ENTER:
    {
        // The TU38 body first.
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        pub::Controller::SystemEnterMessage const* const systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(messageParms);
        OnSystemEnter(systemEnter);
        OnSystemEnterPopUp(systemEnter);
        baseBody = false;
        break;
    }
    case Message::MISSION_START:
        ActivateInitialMissionTriggers(this);
        baseBody = false;
        break;
    case Message::DAMAGE_REPUTATION:
        if (FindContentPlayerState(m_PlayerID) != nullptr
            && m_PlayerState->GetLiveMission() == m_ControllerID)
            CheckFriendlyFire(static_cast<pub::Controller::DamageReputationMessage const*>(messageParms));
        baseBody = false;
        break;
    case Message::GUIDE_NOT_FOLLOWED:
    {
        // The failure text; the base body below fails the mission.
        pub::Controller::GuideNotFollowedMessage const* const notFollowed =
            static_cast<pub::Controller::GuideNotFollowedMessage const*>(messageParms);
        if (notFollowed->noFail == 0)
        {
            if (notFollowed->failTextID == 1)
                m_StateMessageID = 0x5462;
            else
                m_StateMessageID = notFollowed->failTextID;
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
        if (npc->m_ControllerID == m_ControllerID)
        {
            RegisterNpc(npcParms);
            SubmitNpcPersonality(npc, 0);
            DispatchTriggerEvent(&eventID, messageParms);
        }
        break;
    }
    default:
        // Every other message id, inside or outside the two jump tables.
        break;
    }

    if (baseBody)
        CMissionObject::HandleMissionMessage(messageID, messageParms);

    // The tail.
    if (m_PendingDestroy == 0)
    {
        if (m_NeedsObjectiveRenumber == 0 && m_NNPath.m_Active != 0
            && (m_PlayerState->GetLiveMission() == m_ControllerID
                || (m_PlayerState->GetLiveMission() & ID_VALUE_MASK) == 0))
            m_NNPath.HandleMessage(messageID, messageParms);
        DispatchNagMessage(messageID, messageParms);
    }
    ApplyDesiredMissionState();
}

// FUN_06eb9dc0.
void CMissionScript::OnBaseEnter(pub::Controller::BaseMessage const* baseEnter)
{
    // Every RTC script not yet started is started.
    std::list<MissionRTC>::iterator scriptIt = m_RTCScripts.begin();
    for (; scriptIt != m_RTCScripts.end(); ++scriptIt)
    {
        if (scriptIt->barSceneHandle == -1)
            StartRTCScript(&*scriptIt);
    }
    // Every ambient scene of this base is created.
    std::list<MissionAmbientScene>::iterator sceneIt = m_AmbientScenes.begin();
    for (; sceneIt != m_AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->baseID != baseEnter->baseID)
            continue;
        AmbientScriptDescription desc;
        desc.roomID = sceneIt->roomID;
        desc.scriptID = 1;
        desc.flags = 0;
        desc.name = sceneIt->path.data;
        desc.filter = m_PlayerID;
        sceneIt->handle = (int)pub::GF::AmbientScriptCreate(desc);
    }
    if (m_NeedsObjectiveRenumber != 0)
    {
        RenumberAllObjectives();
        m_NeedsObjectiveRenumber = 0;
    }
    else if (m_NNPath.m_Active != 0)
    {
        m_NNPath.Rebuild();
        m_NNPath.SendObjectives(false, false);
    }
    Message eventID = Message::BASE_ENTER;
    DispatchTriggerEvent(&eventID, baseEnter);
}

// FUN_06eb9ef0.
void CMissionScript::OnBaseExit(pub::Controller::BaseMessage const* baseExit)
{
    // The scripts are only walked with a base record (FUN_06eac0c0).
    CContentBase* base = FindContentBaseInfo(&baseExit->baseID);
    if (base != nullptr)
    {
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (it->encounter != nullptr)
            {
                // The handle is not tested for -1 here.
                base->RemoveBarScene(it->barSceneHandle, nullptr);
                it->barSceneHandle = -1;
                delete it->encounter;
                it->encounter = nullptr;
            }
            if (it->finished != 0)
                it = m_RTCScripts.erase(it);
            else
                ++it;
        }
    }
    std::list<MissionAmbientScene>::iterator sceneIt = m_AmbientScenes.begin();
    for (; sceneIt != m_AmbientScenes.end(); ++sceneIt)
    {
        if (sceneIt->handle != -1)
        {
            unsigned long handle = (unsigned long)sceneIt->handle;
            pub::GF::AmbientScriptDestroy(&handle);
            sceneIt->handle = -1;
        }
    }
    Message eventID = Message::BASE_EXIT;
    DispatchTriggerEvent(&eventID, baseExit);
}

// FUN_06eba350.
void CMissionScript::OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const* select)
{
    std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
    for (; it != m_RTCScripts.end(); ++it)
    {
        if (it->finished != 0 || it->repeatable != 0)
            continue;
        if (FindContentPlayerState(m_PlayerID) == nullptr)
            continue;
        if (it->encounter == nullptr)
            continue;
        // The selected character of the script's role finishes the script.
        CContentBase* const base = m_PlayerState->GetBaseRecord();
        if (base == nullptr)
            continue;
        BaseRoomState* const room = base->FindRoomState(&m_CurrentLocationID);
        if (room == nullptr)
            continue;
        BarCharacterList::iterator character;
        if (!room->FindCharacter(GetFirstRTCRole(it->encounter), m_PlayerID, &character))
            continue;
        if (character->m_CharacterID != select->characterID)
            continue;
        character->SetBehavior((unsigned long)(-1));
        it->finished = 1;
    }
    Message eventID = Message::GF_OBJ_SELECT;
    DispatchTriggerEvent(&eventID, select);
}

// FUN_06eba530.
void CMissionScript::OnLocationExit(pub::Controller::LocationMessage const* location)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    CContentBase* base = m_PlayerState->GetBaseRecord();
    if (base != nullptr)
    {
        // The roles of the unfinished scripts of this location are kept.
        unsigned int const locationID = location->locationID;
        std::vector<RTCScriptRole> keepRoles;
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        for (; it != m_RTCScripts.end(); ++it)
        {
            if (it->finished != 0 || it->encounter == nullptr)
                continue;
            if (it->encounter->m_LocationID != locationID)
                continue;
            std::vector<RTCScriptRole>::const_iterator role = it->encounter->m_Roles.begin();
            for (; role != it->encounter->m_Roles.end(); ++role)
                keepRoles.push_back(*role);
        }
        // Every finished script with an object is released, sparing the kept roles.
        it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (it->finished != 1 || it->encounter == nullptr)
            {
                ++it;
                continue;
            }
            base->RemoveBarScene(it->barSceneHandle, &keepRoles);
            it->barSceneHandle = -1;
            delete it->encounter;
            it->encounter = nullptr;
            it = m_RTCScripts.erase(it);
        }
    }
    Message eventID = Message::LOCATION_EXIT;
    DispatchTriggerEvent(&eventID, location);
}

// FUN_06eba030.
void CMissionScript::OnOfferResponse(pub::Controller::MissionResponseMessage const* response)
{
    Message eventID = Message::MISSION_RESPONSE;
    if (response->accepted == 0 || FindContentPlayerState(m_PlayerID) == nullptr)
    {
        DispatchTriggerEvent(&eventID, response);
        return;
    }
    // An empty FmtStr shown with type 10, broadcast.
    {
        FmtStr emptyMsg;
        pub::Player::DisplayMissionMessage(m_PlayerID, emptyMsg,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    DispatchTriggerEvent(&eventID, response);
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_JoinedChapter, m_ControllerID);
    // Another live mission of the player is destroyed and left.
    unsigned int const liveMission = m_PlayerState->GetLiveMission();
    if ((liveMission & ID_VALUE_MASK) != 0 && liveMission != m_ControllerID)
    {
        pub::Controller::Destroy(liveMission);
        m_PlayerState->EndLiveMission(liveMission, VNPC_MISSION_ABORTED, true);
    }
    m_RepPopUpShown = 0;
    m_RepPopUpArmed = 0;
    m_RepPopUpSystemID = 0;
    m_RepPopUpGroups.clear();
    SpacePopSetAttackClamp(1);
    SpacePopSetEncounterEnabled(0);
    g_MissionScanClamp = 1;
    // The group joins this mission (FUN_06f488b0).
    IDString noVnpc;
    noVnpc.Clear();
    m_PlayerState->JoinMissionAsGroup(m_ControllerID, 0, &noVnpc, true, m_JoinSaveStringID);
}

// FUN_06eba720.
void CMissionScript::OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter)
{
    if (spaceEnter->playerID != m_PlayerID)
        return;
    // A CostumeHint per dialog costume (Costume's inline operator= copies `count` accessories).
    std::vector<Costume>::iterator it = m_DialogCostumes.begin();
    for (; it != m_DialogCostumes.end(); ++it)
    {
        CCostumeHint hint;
        hint.m_Cost.m_PartIDs[0] = it->m_PartIDs[0];
        hint.m_Cost.m_PartIDs[1] = it->m_PartIDs[1];
        hint.m_Cost.m_PartIDs[2] = it->m_PartIDs[2];
        hint.m_Cost.m_PartIDs[3] = it->m_PartIDs[3];
        hint.m_Cost.m_AccessoryCount = it->m_AccessoryCount;
        for (int index = 0; index < (int)it->m_AccessoryCount; ++index)
            hint.m_Cost.m_AccessoryIDs[index] = it->m_AccessoryIDs[index];
        pub::Player::LoadHint(m_PlayerID, &hint);
    }
    Message eventID = Message::SPACE_ENTER;
    DispatchTriggerEvent(&eventID, spaceEnter);
    if (m_NNPath.m_Active == 0)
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

// FUN_06ebaae0.
void CMissionScript::OnObjectDestroyed(ObjectDestroyedMessage const* destroyed)
{
    Message eventID = Message::OBJECT_DESTROYED;
    DispatchTriggerEvent(&eventID, destroyed);
    // The first friendly-fire label naming the destroyed object is dropped.
    std::list<FixedString<0x30>>::iterator it = m_FriendlyFireOffLabels.begin();
    for (; it != m_FriendlyFireOffLabels.end(); ++it)
    {
        if (GetLabelObjectID(&*it) == destroyed->objID)
        {
            m_FriendlyFireOffLabels.erase(it);
            break;
        }
    }
    if (!IsPlayerDocked(m_PlayerID) && FindContentPlayerState(m_PlayerID) != nullptr
        && m_PlayerState->m_ShipObject == nullptr)
        m_PendingDestroy = 1;
}

// FUN_06eba860.
void CMissionScript::OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter)
{
    if (systemEnter->playerID != m_PlayerID || FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    Message eventID = Message::SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, systemEnter);
    CContentPlayerShip* const ship = m_PlayerState->m_ShipObject;
    if (ship == nullptr)
        return;
    // NPC_SYSTEM_ENTER for the player's ship; the arrival object only on a system change.
    pub::Controller::NpcSystemEnterMessage npcEnter;
    npcEnter.shipID = ship->m_SpaceObjID;
    npcEnter.systemID = systemEnter->systemID;
    npcEnter.arrivalObjID = (systemEnter->otherSystemID & ID_VALUE_MASK) != 0 ? systemEnter->arrivalObjID : 0;
    eventID = Message::NPC_SYSTEM_ENTER;
    DispatchTriggerEvent(&eventID, &npcEnter);
}

// FUN_06eba1f0.
void CMissionScript::OnSystemEnterPopUp(pub::Controller::SystemEnterMessage const* systemEnter)
{
    if (m_RepPopUpArmed == 0 || systemEnter->systemID != m_RepPopUpSystemID ||
        systemEnter->playerID != m_PlayerID)
        return;
    FmtStr title;
    title.BeginMadLib(0x54c4);
    title.EndMadLib();
    FmtStr text;
    text.BeginMadLib(0x54c5);
    text.EndMadLib();
    pub::Player::PopUpDialog(m_PlayerID, title, text, 5);
    m_RepPopUpShown = 1;
}

// FUN_06eb9cd0.
void CMissionScript::OnAbortMission(pub::Controller::AbortMissionMessage const* abort)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (abort->playerID != m_PlayerID)
        return;
    if (m_PlayerState->GetLiveMission() != m_ControllerID)
        return;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    missionMsg.EndMadLib();
    pub::Player::DisplayMissionMessage(m_PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    m_PendingDestroy = 1;
}

// FUN_06eb99a0.
void CMissionScript::CheckFriendlyFire(pub::Controller::DamageReputationMessage const* reputation)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    CContentPlayerShip* const ship = m_PlayerState->m_ShipObject;
    if (ship == nullptr)
        return;
    if (reputation->attackerID != ship->m_SpaceObjID || reputation->provoked != 1)
        return;
    // A victim named by a friendly-fire label is excused.
    std::list<FixedString<0x30>>::iterator it = m_FriendlyFireOffLabels.begin();
    for (; it != m_FriendlyFireOffLabels.end(); ++it)
    {
        if (GetLabelObjectID(&*it) == reputation->victimID)
            return;
    }
    int victimRep = 0;
    int shipRep;
    float attitude = 0.0f;
    pub::SpaceObj::GetRep(reputation->victimID, victimRep);
    pub::SpaceObj::GetRep(reputation->attackerID, shipRep);
    pub::Reputation::GetAttitude(victimRep, shipRep, attitude);
    // DAT_06fb4668 (0.2f).
    if (attitude > 0.2f)
    {
        SetDesiredMissionState(MISSION_STATE_FAIL, 0x5460);
        return;
    }
    // DAT_06fb4660 (-0.2f); unordered does not fail.
    if (attitude >= -0.2f)
        SetDesiredMissionState(MISSION_STATE_FAIL, 0x5463);
}

// FUN_06eba8f0.
void CMissionScript::OnPlayerMissionChanged(pub::Controller::PlayerMissionChangedMessage const* changed)
{
    if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->m_ShipObject != nullptr
        && changed->missionControllerID != m_ControllerID)
    {
        MissionRTC restart;
        // The first unfinished script with a mission text (+0x2c) is restarted, while the
        // player has a base.
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        for (; it != m_RTCScripts.end(); ++it)
        {
            if (it->encounter == nullptr || it->encounter->m_MissionTextID == 0 ||
                it->finished != 0)
            {
                continue;
            }
            CContentBase* const base = m_PlayerState->GetBaseRecord();
            if (base == nullptr)
                continue;
            restart.path = it->path.data;
            restart.repeatable = it->repeatable;
            base->RemoveBarScene(it->barSceneHandle, nullptr);
            it->barSceneHandle = -1;
            delete it->encounter;
            it->encounter = nullptr;
            m_RTCScripts.erase(it);
            break;
        }
        if (restart.path.length != 0)
        {
            StartRTCScript(&restart);
            m_RTCScripts.push_back(restart);
        }
    }
    // Without a mission (missionControllerID 0) the player's first objective is resent with its
    // type or-ed with 0x30.
    // The first objective is not null-tested.
    if (changed->missionControllerID != 0)
        return;
    CMissionPlayer* player = FindPlayer(m_PlayerID);
    if (player == nullptr)
        return;
    CMissionObjective* first = player->m_Objectives.GetFront();
    unsigned int const savedType = first->m_Objective.type;
    first->m_Objective.type = savedType | 0x30;
    player->SetForceResendObjectives(true);
    player->SendObjectives();
    player->SetForceResendObjectives(false);
    first->m_Objective.type = savedType;
}

// FUN_06ebabb0. The player state is not null-tested.
void CMissionScript::SaveMissionState(FILE* file)
{
    fprintf(file, "mission_accepted = %d\n", m_PlayerState->GetLiveMission() == m_ControllerID ? 1 : 0);
    // DAT_06fd1c78.
    fprintf(file, g_SpacePopAttackClamp == 1 ? "att_clamp = true\n" : "att_clamp = false\n");
    fprintf(file, SpacePopGetEncounterEnabled() == 1 ? "tradelane_attacks = true\n"
                                                      : "tradelane_attacks = false\n");
    fprintf(file, g_MissionScanClamp == 1 ? "scan_clamp = true\n" : "scan_clamp = false\n");
    fprintf(file, ContentIsGcsClampEnabled() ? "gcs_clamp = true\n" : "gcs_clamp = false\n");
    fprintf(file, SpacePopGetHostileClamp() == 1 ? "hostile_clamp = true\n"
                                                  : "hostile_clamp = false \n");
    fprintf(file, SpacePopGetPopulationEnabled() != 0 ? "random_pop = true\n"
                                                       : "random_pop = false\n");
    fprintf(file, "msn_offer = %d\n", m_MissionOffer.m_MadLibID);
    fprintf(file, "msn_title = %d\n", m_MissionTitle.m_MadLibID);
    if (m_NNPath.m_Active != 0)
        m_NNPath.Save(file);
    if (m_TriggerSavePending != 0)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", m_SaveTriggerID);
        return;
    }
    std::list<MissionRTC>::iterator scriptIt = m_RTCScripts.begin();
    for (; scriptIt != m_RTCScripts.end(); ++scriptIt)
    {
        if (scriptIt->finished != 0)
            continue;
        fprintf(file, "rtc = %s, %s\n", scriptIt->path.data, scriptIt->repeatable != 0 ? "true" : "false");
    }
    std::list<MissionAmbientScene>::iterator sceneIt = m_AmbientScenes.begin();
    for (; sceneIt != m_AmbientScenes.end(); ++sceneIt)
        fprintf(file, "ambi_scene = %s, %u, %u\n", sceneIt->path.data, sceneIt->roomID,
                sceneIt->baseID);
    std::list<FixedString<0x30>>::iterator labelIt = m_FriendlyFireOffLabels.begin();
    for (; labelIt != m_FriendlyFireOffLabels.end(); ++labelIt)
        fprintf(file, "friendly_fire_excused = %s\n", labelIt->data);
    fprintf(file, "story_cue = %d\n", m_StoryCue);
    // A [TriggerSave] per active trigger with its condition's Save (slot 5, +0x14).
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", (*activeIt)->first);
        (*activeIt)->second.m_Condition->Save(file);
    }
}

// FUN_06ebae10. Four local flags: [MissionState] seen (the [NNObjective]
// gate), the RTC list released, the active triggers dropped, the objectives cleared. The
// header loop ends at [BStoryMissionDone]; any other header is skipped.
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
                    script.path = reader->GetValueString(0);
                    script.repeatable = reader->GetValueBool(1) ? 1 : 0;
                    m_RTCScripts.push_back(script);
                    rtcReleased = true;
                    continue;
                }
                if (reader->IsValue("ambi_scene"))
                {
                    // Retail also fills an AmbientScriptDescription on the stack that is never
                    // passed anywhere.
                    MissionAmbientScene scene;
                    scene.path.Clear();
                    scene.handle = -1;
                    scene.roomID = 0;
                    scene.baseID = 0;
                    scene.path = reader->GetValueString(0);
                    scene.roomID = (unsigned int)reader->GetValueInt(1);
                    scene.baseID = (unsigned int)reader->GetValueInt(2);
                    m_AmbientScenes.push_back(scene);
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
                    if (FindContentPlayerState(m_PlayerID) == nullptr)
                        continue;
                    IDString objectiveIDs;
                    objectiveIDs.Clear();
                    m_PlayerState->JoinMissionAsGroup(m_ControllerID, 0, &objectiveIDs, false, 0);
                    if (m_StoryEvents != nullptr)
                        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_JoinedChapter,
                                                    m_ControllerID);
                    continue;
                }
                if (reader->IsValue("att_clamp"))
                {
                    // DAT_06fd1c78 in place.
                    g_SpacePopAttackClamp = reader->GetValueBool(0) ? 1 : 0;
                    continue;
                }
                if (reader->IsValue("tradelane_attacks"))
                {
                    SpacePopSetEncounterEnabled(reader->GetValueBool(0) ? 1 : 0); // FUN_06f5a820
                    continue;
                }
                if (reader->IsValue("scan_clamp"))
                {
                    g_MissionScanClamp = reader->GetValueBool(0) ? 1 : 0;
                    continue;
                }
                if (reader->IsValue("gcs_clamp"))
                {
                    SpacePopSetGcsClampEnabled(reader->GetValueBool(0) ? 1 : 0); // FUN_06f5cf60
                    continue;
                }
                if (reader->IsValue("random_pop"))
                {
                    SpacePopSetPopulationEnabled(reader->GetValueBool(0) ? 1 : 0); // FUN_06f5a800
                    continue;
                }
                if (reader->IsValue("hostile_clamp"))
                {
                    SpacePopSetHostileClamp(reader->GetValueBool(0) ? 1 : 0); // FUN_06f5a7b0
                    continue;
                }
                // A non-zero id rebuilds the offer / title mad lib (i0 is read again).
                FmtStr* madLib = nullptr;
                if (reader->IsValue("msn_offer"))
                {
                    if (reader->GetValueInt(0) != 0)
                        madLib = &m_MissionOffer;
                }
                else if (reader->IsValue("msn_title"))
                {
                    if (reader->GetValueInt(0) != 0)
                        madLib = &m_MissionTitle;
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
                // +0x1e4 and +0x1d0.
                if (!triggersDropped)
                {
                    m_ActiveTriggers.clear();
                    m_InitiallyActive.clear();
                    m_PendingActivations.clear();
                }
                // {i0, i0} unique into +0x1e4 (activated by message 0x1000). The key is the
                // second read, the value the first.
                unsigned int const firstRead = (unsigned int)reader->GetValueInt(0);
                unsigned int const secondRead = (unsigned int)reader->GetValueInt(0);
                m_InitiallyActive.insert(
                    std::map<unsigned int, unsigned int>::value_type(secondRead, firstRead));
                // Every trigger with id i0 (read a third time) loads its condition (slot 6).
                unsigned int const triggerID = (unsigned int)reader->GetValueInt(0);
                TriggerMap::iterator it = m_TriggerMap.begin();
                for (; it != m_TriggerMap.end(); ++it)
                {
                    if (it->first == triggerID)
                        it->second.m_Condition->Load(reader);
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
            LoadNNObjective(reader, this, &GetFirstPlayer()->m_Objectives);
            continue;
        }
        if (reader->IsHeader("BStoryMissionDone"))
            return;
    }
}

// FUN_06ebb620 (stdcall, no this); case 0x1010 passes (*parms, 0).
void CMissionScript::SubmitNpcPersonality(CContentNpcShip* npc, int mode)
{
    if (npc == nullptr)
        return;
    unsigned int const flid = npc->m_SpaceObjID;
    pub::AI::Personality localPersonality;
    if (!pub::AI::GetPersonality(flid, localPersonality))
        return;
    if (mode == 0)
    {
        localPersonality.m_JobParams.rangeThreshold = 0;
        localPersonality.m_JobParams.sceneToughnessThreshold = 4;
        localPersonality.m_JobParams.lootPreference = 0;
        localPersonality.m_JobParams.fleeSceneThreatStyle = 4;
        localPersonality.m_JobParams.fleeWhenHullDamagedPercent = 0;
        localPersonality.m_JobParams.fleeWhenLeaderFleesStyle = 0;
        localPersonality.m_JobParams.fleeNoWeaponsStyle = 0;
    }
    else if (mode == 1)
    {
        // The job fields come from the ship's own pilot or, when that is empty, from the
        // pilot of its npcships entry (FUN_06f324d0).
        pub::AI::Personality pilotPersonality;
        IDString pilotID = npc->m_PilotID;
        bool loaded = false;
        if (pilotID.IsEmpty())
        {
            NpcShipArch* const arch = FindNpcShipArchByShip(npc->m_ShipArchID, &g_NpcShipArchs);
            if (arch != nullptr)
                loaded = GetPilotPersonality(&arch->m_Pilot.m_ID, &pilotPersonality);
        }
        else
        {
            loaded = GetPilotPersonality(&pilotID.m_ID, &pilotPersonality);
        }
        if (loaded)
        {
            localPersonality.m_JobParams.fleeSceneThreatStyle = pilotPersonality.m_JobParams.fleeSceneThreatStyle;
            localPersonality.m_JobParams.fleeWhenHullDamagedPercent = pilotPersonality.m_JobParams.fleeWhenHullDamagedPercent;
            localPersonality.m_JobParams.fleeWhenLeaderFleesStyle = pilotPersonality.m_JobParams.fleeWhenLeaderFleesStyle;
            localPersonality.m_JobParams.fleeNoWeaponsStyle = pilotPersonality.m_JobParams.fleeNoWeaponsStyle;
            localPersonality.m_JobParams.sceneToughnessThreshold = pilotPersonality.m_JobParams.sceneToughnessThreshold;
            localPersonality.m_JobParams.rangeThreshold = pilotPersonality.m_JobParams.rangeThreshold;
            localPersonality.m_JobParams.lootPreference = pilotPersonality.m_JobParams.lootPreference;
        }
    }
    pub::AI::CSetPersonalityParams params;
    params.m_SetPersonality = 1;
    params.m_Value = localPersonality;
    params.m_StateGraphID = pub::AI::GetStateGraphID(flid);
    // npc +0x174 (ContentCallback) and +0x118 (DirectiveCallback).
    params.m_ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(npc);
    params.m_DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(npc);
    pub::AI::SubmitState(flid, &params);
}
