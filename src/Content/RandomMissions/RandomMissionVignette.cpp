// The vignette runtime machine's state machine (CRmVignetteMachine::OnStateEvent, FUN_06f8c460)
// and its helpers, with the two trigger classes it builds (vtables 06fbca40 / 06fbca84).
//
// Declarations are in RandomMissionMachine.h. FUN_06f8c460 is one function in retail; the
// port splits it by state (Handle*, RmMachineState). The helpers are FUN_06f8bc70..
// FUN_06f8c3c0 / FUN_06f90b40 / FUN_06f90b70.
//
// Retail: Content.dll, TU61.

#include "RandomMissions/RandomMissionMachine.h"

#include "Bases/BaseDB.h"                 // CContentBase, FindContentBaseInfo
#include "NPCs/ContentShipBase.h"           // CContentShipBase directives
#include "Core/ContentInternal.h"        // GetContentGameTime, GetContentTimeDistance
#include "SpaceSupport/SpacePop.h"     // the SpacePop flag and sphere accessors
#include "Core/ContentPlayerState.h"     // CContentPlayerState, FindContentPlayerState*
#include "SpaceSupport/DockQueues.h"             // RemoveFromFormation
#include "Comms/Gcs.h"                    // g_GcsConversationManager
#include "Missions/MissionObjList.h"         // CreateObjListDirective, CObjListStayInRange, CObjListGotoVec
#include "NPCs/ContentNpcShip.h"                // CContentNpcShip
#include "RandomMissions/RandomMissionObject.h"    // CRandomMissionObject
#include "Core/ContentRef.h"              // RefHandle
#include "Universe/SystemInfo.h"             // CSystemInfo::SystemId
#include "Common/CmnMisc.h"            // SMM_TIMEOUT
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"         // pub::SpaceObj::GetHealth
#include "Server/GameObjectEvents.h"      // SubObjDamageEvent (controller message 0xd)

#include <cstring>

// LAB_06f84280 (TU61 static init): 3500.0 (DAT_06fbc2c8) + 6000.0 (DAT_06fbc2b4).
float g_RmVignetteOuterRadius = 3500.0f + 6000.0f;

namespace
{
    // DAT_06fd3c0c (.bss, 0): the cookie counter of FUN_06f8c460's function-local statics
    // (guard bytes DAT_06fd3b68 / DAT_06fd3b44); every cookie is the counter's value the first
    // time its code is reached, post-incremented.
    unsigned int g_RmVignetteNextCookie = 0;

    unsigned int RmNextVignetteCookie()
    {
        return g_RmVignetteNextCookie++;
    }

    // The three statics initialised on every entry of FUN_06f8c460, in this order (guard bits
    // 1, 2, 4 of DAT_06fd3b68).
    struct RmVignetteEntryCookies
    {
        unsigned int leaveArea;     // DAT_06fd3b64: CRmProximityLeaveTrigger of the combat area
        unsigned int reenterArea;   // DAT_06fd3b60: CRmProximityTrigger back into the area
        unsigned int countdown;     // DAT_06fd3b5c: CRmTimerTrigger of the countdown
    };

    RmVignetteEntryCookies const& GetRmVignetteEntryCookies()
    {
        static RmVignetteEntryCookies const cookies = {RmNextVignetteCookie(),
                                                        RmNextVignetteCookie(),
                                                        RmNextVignetteCookie()};
        return cookies;
    }

    // The message test FUN_06f8c460 repeats for every message.
    CStateMachineMessage const* RmMessageOf(CStateMachine const* machine, CSMEventData const* event,
                                           unsigned int type)
    {
        if (event->GetEventType() != SMET_MESSAGE)
            return nullptr;
        CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
        if (message->m_DeliveryState != -1 && machine->GetState() != message->m_DeliveryState)
            return nullptr;
        if (message->m_MessageType != type)
            return nullptr;
        return message;
    }

    // A trigger-fired message (DAT_06fd3a18) whose +0x1c is Cookie.
    CRmTriggerFiredMessage const* RmFiredTriggerOf(CStateMachine const* machine,
                                                   CSMEventData const* event, unsigned int cookie)
    {
        CStateMachineMessage const* message = RmMessageOf(machine, event, RM_MSG_TRIGGER_FIRED);
        if (message == nullptr)
            return nullptr;
        CRmTriggerFiredMessage const* fired = static_cast<CRmTriggerFiredMessage const*>(message);
        if (fired->m_Cookie != cookie)
            return nullptr;
        return fired;
    }

    using pub::Controller::Message;

    // A controller event (type 4) of message MessageId. The event's int +0x08 (named
    // ControllerId in Net.h) is the controller message id, cast back after the type test.
    CSMControllerEvent const* RmControllerOf(CSMEventData const* event, Message messageID)
    {
        if (event->GetEventType() != SMET_CONTROLLER)
            return nullptr;
        CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
        if ((Message)controller->m_ControllerID != messageID)
            return nullptr;
        return controller;
    }

    // The enter event test inlined in every state.
    bool RmIsEnterEvent(CSMEventData const* event)
    {
        return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER;
    }

    // FUN_06f90b40 (and its inline copies).
    bool RmHasUnspawnedGroup(std::vector<RmShipGroup> const* groups)
    {
        for (std::vector<RmShipGroup>::const_iterator it = groups->begin(); it != groups->end();
             ++it)
        {
            if (it->required != 0 && it->spawned == 0)
                return true;
        }
        return false;
    }

    // The inline choice of the main battle centre: the solars' when that component is active,
    // else the ships'.
    Vector const* RmMainBattleCenter(CRmVignetteOffer const* offer)
    {
        if (offer->m_Solars.m_Active)
            return &offer->m_Solars.m_Position;
        return &offer->m_Ships.m_Position;
    }

    // FUN_06f931c0 / FUN_06f930a0: the objective of Key in a component's map (insert of
    // {Key, null} when missing, as operator[]).
    CRmParamText* RmComponentObjective(CRmOfferComponent* component, int key)
    {
        return component->m_Objectives.m_Objectives[key];
    }
}

// =======================================================================================
// TU61 triggers
// =======================================================================================

CRmShipCountTrigger::CRmShipCountTrigger(unsigned int inCookie, unsigned int inOwnerID,
                                         CRmRecordList* inRecords, int inThreshold)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Records(inRecords)
    , m_Threshold(inThreshold)
{
}

// LAB_06f92dd0.
bool CRmShipCountTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        if (CountAlive() <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    if (RmControllerOf(event, Message::OBJECT_DESTROYED) != nullptr)
    {
        if (CountAlive() <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    return false;
}

// LAB_06f92e50.
int CRmShipCountTrigger::CountAlive()
{
    int count = 0;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->m_Records.begin();
         it != m_Records->m_Records.end(); ++it)
    {
        if ((*it)->m_Hostile && (*it)->m_State == RM_RECORD_ALIVE)
            ++count;
    }
    return count;
}

CRmShipHealthTrigger::CRmShipHealthTrigger(unsigned int inCookie, unsigned int inOwnerID,
                                           CRmRecordList* inRecords, int inThreshold, int inKind)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Records(inRecords)
    , m_Threshold(inThreshold)
    , m_Kind(inKind)
{
}

// FUN_06f92ed0.
bool CRmShipHealthTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        int const lowest = GetLowestHealth();
        if (lowest != -1 && lowest <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DAMAGED);
    if (controller == nullptr)
        return false;

    // The record of the damaged object, of this trigger's kind.
    SubObjDamageEvent const* damage = static_cast<SubObjDamageEvent const*>(controller->m_DataPtr);
    CRmSpawnRecord* record = nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->m_Records.begin();
         it != m_Records->m_Records.end(); ++it)
    {
        if ((*it)->m_ObjectID == damage->objID)
        {
            record = *it;
            break;
        }
    }
    if (record == nullptr)
        return true;
    if (static_cast<CRmShipRecord*>(record)->m_Kind != m_Kind)
        return true;

    // -100.0 is DAT_06fbcab8; relativeDamage is hit points lost / max (Server 06ceb5d8).
    // Retail keeps both products on the x87 stack and truncates them with _ftol; the doubles
    // below are x87 registers as well (/arch:IA32), so they round the same way.
    unsigned int const objectID = record->m_ObjectID;
    float current = 0.0f;
    float maximum = 0.0f;
    pub::SpaceObj::GetHealth(objectID, current, maximum);
    int const health = (int)((double)current /
                                        (double)maximum * -100.0);
    int const damagePercent =
        (int)((double)damage->relativeDamage * -100.0);
    if (damagePercent - health < m_Threshold)
    {
        SetActivator(record->m_ObjectID);
        SetState(2);
    }
    return true;
}

// LAB_06f92ff0. 100.0 is DAT_06fb8574; x87 as in OnArmed above.
int CRmShipHealthTrigger::GetLowestHealth()
{
    int lowest = -1;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->m_Records.begin();
         it != m_Records->m_Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if (!record->m_Hostile || record->m_State != RM_RECORD_ALIVE)
            continue;
        if (static_cast<CRmShipRecord*>(record)->m_Kind != m_Kind)
            continue;
        unsigned int const objectID = record->m_ObjectID;
        float current = 0.0f;
        float maximum = 0.0f;
        pub::SpaceObj::GetHealth(objectID, current, maximum);
        int const health = (int)((double)current /
                                            (double)maximum * 100.0);
        if (lowest == -1 || health < lowest)
            lowest = health;
    }
    return lowest;
}

// =======================================================================================
// CRmVignetteMachine helpers
// =======================================================================================

// FUN_06f8bc70. The alive flagged ships are looked up again by id (not null-tested) before
// their flags are cleared.
void CRmVignetteMachine::ClearShipTargets()
{
    RemoveObjective(RM_OBJ_KILL_SHIPS);
    RemoveObjective(RM_OBJ_KILL_BIG_SHIPS);
    CRmRecordList flagged = m_Ships->Query(0, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (std::list<CRmSpawnRecord*>::iterator it = flagged.m_Records.begin();
         it != flagged.m_Records.end(); ++it)
    {
        CRmSpawnRecord* const record = m_Ships->m_Records.FindByID((*it)->m_ObjectID);
        record->m_Flags = 0;
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, record->m_ObjectID, 0);
    }
}

// FUN_06f8bd90.
void CRmVignetteMachine::ClearSolarTargets()
{
    RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
    RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
    CRmRecordList flagged = m_Solars->Query(-1, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (std::list<CRmSpawnRecord*>::iterator it = flagged.m_Records.begin();
         it != flagged.m_Records.end(); ++it)
    {
        CRmSpawnRecord* const record = m_Solars->m_Records.FindByID((*it)->m_ObjectID);
        record->m_Flags = 0;
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, record->m_ObjectID, 0);
    }
}

// FUN_06f8beb0. Retail has no end test after the group search; every caller passes the
// serial of one of Component's groups.
void CRmVignetteMachine::SpawnGroupWithTriggers(unsigned int serial, CRmShipComponent* component,
                                                unsigned int cookie)
{
    std::vector<RmShipGroup>::iterator group = component->m_Groups.begin();
    while (group != component->m_Groups.end() && group->serial != serial)
        ++group;
    if (group->spawned != 0)
        return;
    if (group->clearPriorTargets != 0)
        ClearShipTargets();

    SpawnShipGroup(&*group, group != component->m_Groups.begin());
    CRmRecordList members = m_Ships->QueryGroup(group->serial);
    MarkGroupTargets(&members, &component->m_Objectives);

    // The first-spawn comm sequences. A positive attitude is a friendly group; unordered goes
    // to the hostile side.
    if (group->attitude > 0.0f)
    {
        if (!m_FriendlySpawnSent)
        {
            m_VignetteOffer->m_General.SendConversations(RM_COMM_FIRST_FRIENDLY_SPAWN, this, nullptr);
            m_FriendlySpawnSent = 1;
        }
    }
    else if (!m_BigShipSpawnSent || !m_DefensiveShipSpawnSent)
    {
        bool defensive = false;
        bool big = false;
        for (std::list<CRmSpawnRecord*>::iterator it = members.m_Records.begin();
             it != members.m_Records.end(); ++it)
        {
            int const kind = static_cast<CRmShipRecord*>(*it)->m_Kind;
            if (kind == RM_SHIP_KIND_DEFENSIVE)
                defensive = true;
            else if (kind == RM_SHIP_KIND_BIG)
                big = true;
        }
        if (!m_BigShipSpawnSent && big)
        {
            m_VignetteOffer->m_General.SendConversations(RM_COMM_FIRST_BIG_SHIP_SPAWN, this, nullptr);
            m_BigShipSpawnSent = 1;
        }
        else if (!m_DefensiveShipSpawnSent && defensive)
        {
            m_VignetteOffer->m_General.SendConversations(RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN, this,
                                                     nullptr);
            m_DefensiveShipSpawnSent = 1;
        }
    }

    // The next group not spawned yet gets a trigger for "all ships dead" and, by its
    // spawnTriggerMode, a delayed cookie (2) or a "spawnTriggerParam ships left" trigger (3).
    std::vector<RmShipGroup>::iterator next = group + 1;
    while (next != component->m_Groups.end() && next->spawned != 0)
        ++next;
    if (next == component->m_Groups.end())
        return;

    CRmShipCountTrigger* allDead =
        new CRmShipCountTrigger(cookie, GetID(), &m_Ships->m_Records, 0);
    allDead->SetActivator(next->serial);
    AddAndRecordStateMachine(allDead);
    if (next->spawnTriggerMode == RM_SPAWN_WAVE_DELAY)
    {
        CRmCookieMessage delayed(next->serial);
        SendDelayedMessageToMe(&delayed, (float)next->spawnTriggerParam, SMMS_SELF, 0);
    }
    else if (next->spawnTriggerMode == RM_SPAWN_SHIPS_LEFT)
    {
        CRmShipCountTrigger* fewLeft =
            new CRmShipCountTrigger(cookie, GetID(), &m_Ships->m_Records, next->spawnTriggerParam);
        fewLeft->SetActivator(next->serial);
        AddAndRecordStateMachine(fewLeft);
    }
}

// FUN_06f8c200. No null test on the record.
void CRmVignetteMachine::OnFlaggedShipsLost(unsigned int objectID)
{
    CRmShipRecord* record = static_cast<CRmShipRecord*>(m_Ships->m_Records.FindByID(objectID));
    int const kind = record->m_Kind;
    if (kind == RM_SHIP_KIND_BIG)
    {
        CRmRecordList left = m_Ships->Query(RM_SHIP_KIND_BIG, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (left.m_Records.size() == 0)
            RemoveObjective(RM_OBJ_KILL_BIG_SHIPS);
    }
    else if (kind == RM_SHIP_KIND_DEFENSIVE)
    {
        CRmRecordList left = m_Ships->Query(RM_SHIP_KIND_DEFENSIVE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (left.m_Records.size() == 0)
            RemoveObjective(RM_OBJ_KILL_SHIPS);
    }
}

// FUN_06f8c330.
bool CRmVignetteMachine::HasTargetObjectives()
{
    if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_BIG_SOLAR) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_OTHER_SOLARS) != m_ActiveObjectives.end())
        return true;
    return false;
}

// FUN_06f8c3c0.
void CRmVignetteMachine::SendSystemConversations(unsigned int inPlayerID, unsigned int systemID)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(inPlayerID);
    if (it == playerMap->end())
        return;
    CContentPlayerState* const player = it->second;
    if (player->m_ShipObject == nullptr)
        return;
    if (systemID == GetSystemID())
        m_VignetteOffer->m_General.SendConversations(RM_COMM_IN_SPACE_IN_SYSTEM, this, player);
    else
        m_VignetteOffer->m_General.SendConversations(RM_COMM_IN_SPACE_NOT_IN_SYSTEM, this, player);
}

// FUN_06f90b70. Retail reads Members' first record without an empty test; the spawn always
// gives the group a record.
void CRmVignetteMachine::MarkGroupTargets(CRmRecordList* members, CRmObjectiveMap* map)
{
    bool marked = false;

    // The first member flagged as a target (Flags bit 1).
    CRmShipRecord* flagged = nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = members->m_Records.begin();
         it != members->m_Records.end(); ++it)
    {
        if (((*it)->m_Flags & RM_RECORD_FLAG_TARGET) != 0)
        {
            flagged = static_cast<CRmShipRecord*>(*it);
            break;
        }
    }
    if (flagged != nullptr)
    {
        // Defensive ships 6, any other kind 7.
        int const key = (flagged->m_Kind != RM_SHIP_KIND_DEFENSIVE ? 1 : 0) + RM_OBJ_KILL_SHIPS;
        std::vector<CRmObjective*>::iterator active = FindObjective(key);
        unsigned int const systemID = m_Offer->m_System->m_SystemID;
        if (active == m_ActiveObjectives.end())
        {
            // The component's objective marks the members; AddObjective is inlined in retail.
            static_cast<CRmObjectiveType3*>(map->m_Objectives[key])
                ->SetTargetRecords(members, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            AddObjective(key, static_cast<CRmObjective*>(map->m_Objectives[key]));
        }
        else
        {
            // The active objective marks every alive flagged ship of the kind.
            CRmRecordList sameKind = m_Ships->Query(flagged->m_Kind, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            static_cast<CRmObjectiveType3*>(*active)
                ->SetTargetRecords(&sameKind, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            RebuildObjective((*active)->m_Key);
        }
        RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        marked = true;
    }

    // A hostile group (unordered attitude is not) gets the component's objective 8 when
    // nothing was marked above and none of 8, 6, 7 is active.
    CRmSpawnRecord* const first = members->m_Records.front();
    if (!(first->m_Attitude < 0.0f))
        return;
    if (map->m_Objectives.find(RM_OBJ_DONT_KILL_SHIPS) == map->m_Objectives.end())
        return;
    if (marked)
        return;
    if (FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) != m_ActiveObjectives.end())
        return;
    AddObjective(RM_OBJ_DONT_KILL_SHIPS,
                 static_cast<CRmObjective*>(map->m_Objectives[RM_OBJ_DONT_KILL_SHIPS]));
}

// =======================================================================================
// CRmVignetteMachine::OnStateEvent (FUN_06f8c460)
// =======================================================================================

// FUN_06f8c460.
bool CRmVignetteMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    GetRmVignetteEntryCookies();
    if (state < 0)
        return HandleAnyState(event);

    // States 0..2 are the base's slots 13..15, their result dropped.
    if (state == RM_STATE_IDLE)
    {
        OnState0(event, state);
        return false;
    }
    if (state == RM_STATE_WAIT_START)
    {
        OnState1(event, state);
        return false;
    }
    if (state == RM_STATE_STARTED)
    {
        OnState2(event, state);
        return false;
    }
    if (state == RM_STATE_START)
        return HandleStart(event);
    if (state == RM_STATE_PRE_BATTLE)
        return HandlePreBattle(event);
    if (state == RM_STATE_TARGET_BATTLE)
        return HandleTargetBattle(event);
    if (state == RM_STATE_APPROACH_MAIN)
        return HandleApproachMain(event);
    if (state == RM_STATE_MAIN_BATTLE)
        return HandleMainBattle(event);
    if (state == RM_STATE_CRITICAL_LOOT)
        return HandleCriticalLoot(event);
    if (state == RM_STATE_SUCCEEDED)
        return HandleSucceeded(event);
    if (state == RM_STATE_FAILED)
        return HandleFailed(event);
    if (state == RM_STATE_DONE)
        return HandleDone(event);
    return false;
}

// The messages of every state.
bool CRmVignetteMachine::HandleAnyState(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // Controller message 0x20.
    if (RmControllerOf(event, Message::HEARTBEAT) != nullptr)
    {
        RefreshObjectives();
        return true;
    }

    // A comm sequence conversation (DAT_06fd3b74) goes to the GCS manager (DAT_06fcf1b0)
    // when valid.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_CONVERSATION))
    {
        CRmConversationBase* const conversation =
            static_cast<CRmConversationMessage const*>(message)->m_Conversation;
        if (conversation->IsValid())
            g_GcsConversationManager->Add(conversation);
        return true;
    }

    // Controller messages 0x36 {system, player} and 0x3b {system, .., player}.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::SPACE_ENTER))
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        SendSystemConversations(parms[1], parms[0]);
        return true;
    }
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::SYSTEM_ENTER))
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        SendSystemConversations(parms[2], parms[0]);
        return true;
    }

    // Controller message 0xa {player} of a mapped player.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::GROUP_MEMBER_JOINED))
    {
        unsigned int const* playerID = static_cast<unsigned int const*>(controller->m_DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        if (playerMap->find(*playerID) == playerMap->end())
            return true;
        OnPlayerJoined(*playerID);
        return true;
    }

    // A player left (DAT_06fd3b70).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        unsigned int const playerID = static_cast<CRmPlayerLeftMessage const*>(message)->m_PlayerID;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
        if (it == playerMap->end())
            return true;
        std::vector<CContentPlayerState*> leaving;
        leaving.insert(leaving.begin(), it->second);
        UnmarkObjects(&leaving);
        return true;
    }

    // Controller message 5 {player} of a mapped player.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::PLAYER_LOAD))
    {
        unsigned int const* playerID = static_cast<unsigned int const*>(controller->m_DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(*playerID);
        if (it == playerMap->end())
            return true;
        SetPlayerAttitudes(it->second);
        return true;
    }

    // Controller message 0x27 {ship, base} (docked): in single player, once the area was
    // reached, a mapped player's dock fails the mission (13).
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::Msg0x27))
    {
        if (!pub::SinglePlayer())
            return true;
        if (!m_AreaReached)
            return true;
        CContentPlayerState* player =
            FindContentPlayerStateByShip(static_cast<unsigned int const*>(controller->m_DataPtr));
        if (player == nullptr)
            return true;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        if (playerMap->find(player->m_PlayerID) == playerMap->end())
            return true;
        m_FailReason = 13;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // The critical loot was spawned (DAT_06fd3b98): the loot's objective (0xa or 0xb by its
    // mode) marks it -- the active one rebuilt, else the offer's added. Record not null-tested.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_CRITICAL_LOOT_SPAWNED))
    {
        unsigned int const lootID = static_cast<CRmLootMessage const*>(message)->m_ObjectID;
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(lootID));
        if (record->m_Kind != RM_LOOT_CRITICAL)
            return true;
        ClearShipTargets();
        ClearSolarTargets();
        SetState(RM_STATE_CRITICAL_LOOT);
        int key = 0;
        if (record->m_CriticalLootMode == RM_CRITICAL_LOOT_DESTROY)
            key = RM_OBJ_DESTROY_LOOT;
        else if (record->m_CriticalLootMode == RM_CRITICAL_LOOT_TRACTOR ||
                 record->m_CriticalLootMode == RM_CRITICAL_LOOT_RETURN)
            key = RM_OBJ_TRACTOR_LOOT;
        else
            return true;

        Vector where;
        Matrix orientation;
        pub::SpaceObj::GetLocation(record->m_ObjectID, where, orientation);
        unsigned int systemID = 0;
        pub::SpaceObj::GetSystem(record->m_ObjectID, systemID);
        std::vector<CRmObjective*>::iterator active = FindObjective(key);
        if (active != m_ActiveObjectives.end())
        {
            CRmRecordList critical = m_Loot->Query(record->m_CriticalLootMode, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
            static_cast<CRmObjectiveType3*>(*active)
                ->SetTargetRecords(&critical, m_Mission->GetPlayerStates(), RM_RECORD_FLAG_TARGET, systemID, where);
            RebuildObjective((*active)->m_Key);
        }
        else
        {
            CRmRecordList critical;
            critical.m_Records.push_back(record);
            static_cast<CRmObjectiveType3*>(RmComponentObjective(&m_VignetteOffer->m_General, key))
                ->SetTargetRecords(&critical, m_Mission->GetPlayerStates(), RM_RECORD_FLAG_TARGET, systemID, where);
            AddObjective(key, static_cast<CRmObjective*>(
                                  RmComponentObjective(&m_VignetteOffer->m_General, key)));
        }
        return true;
    }

    // Controller message 0x39 {.., player +0xc, position +0x14}: a mapped player's ship
    // destroyed inside 1e8 squared of the area (DAT_06fbc2f4) counts the players down; at 0
    // the mission fails (reason 2 single player, 3 multiplayer).
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(parms[3]);
        if (it == playerMap->end())
            return true;
        Vector const* killed = reinterpret_cast<Vector const*>(&parms[5]);
        Vector const delta = SubtractVectors(*killed, m_Position);
        // x87 sum in retail's order.
        double const distanceSq = ((double)delta.x * delta.x +
                                   (double)delta.z * delta.z) +
                                  (double)delta.y * delta.y;
        if (!(distanceSq < 100000000.0))
            return true;
        if (m_Mission->DecrementPlayerCount() > 0)
            return true;
        m_VignetteOffer->m_General.SendConversations(RM_COMM_GLOBAL_FAIL_OTHER, this, it->second);
        m_FailReason = pub::SinglePlayer() ? 2 : 3;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // The players left the combat area: the countdown objective 9, a trigger back into the
    // area, the countdown timer and the 5 s tick DAT_06fd3b7c.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.leaveArea))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        m_LeftAreaTime = (float)GetContentGameTime();
        m_VignetteOffer->m_General.SendConversations(
            RM_COMM_LEFT_COMBAT_AREA, this, FindContentPlayerStateByShip(&fired->m_Activator));
        CRmObjectiveType4* countdown = new CRmObjectiveType4();
        countdown->m_ObjectiveType = 0xda;
        countdown->m_StrID =
            RmComponentObjective(&m_VignetteOffer->m_General, RM_OBJ_RETURN_TO_BATTLE)->m_StrID;
        unsigned int const systemID = m_VignetteOffer->m_System->m_SystemID;
        countdown->SetCountdown((int)g_RmMultiplayerDelay, systemID, 0x44d,
                                m_Position);
        InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
        AddMachine(new CRmProximityTrigger(cookies.reenterArea, GetID(),
                                           m_VignetteOffer->m_System->m_SystemID, &m_Position,
                                           m_AreaRadius - 250.0f, GetMissionPlayers()));
        AddMachine(new CRmTimerTrigger(cookies.countdown, GetID(), g_RmMultiplayerDelay));
        CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
        SendDelayedMessageToMe(&tick, 5.0f, SMMS_BROADCAST, 0);
        return true;
    }

    // Back in the area: the countdown objective removed and deleted, a new leave trigger.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.reenterArea))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        m_VignetteOffer->m_General.SendConversations(
            RM_COMM_REENTERED_COMBAT_AREA, this, FindContentPlayerStateByShip(&fired->m_Activator));
        SendPlaceholderObjectives();
        std::vector<CRmObjective*>::iterator active = FindObjective(RM_OBJ_RETURN_TO_BATTLE);
        if (active != m_ActiveObjectives.end())
        {
            CRmObjective* const countdown = *active;
            RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
            if (countdown != nullptr)
                delete countdown;
        }
        AddAndRecordStateMachine(new CRmProximityLeaveTrigger(cookies.leaveArea, GetID(),
                                                     m_VignetteOffer->m_System->m_SystemID, &m_Position,
                                                     m_AreaRadius + 250.0f, GetMissionPlayers()));
        m_LeftAreaTime = -1.0f;
        return true;
    }

    // The countdown ran out: fails when (g_RmMultiplayerDelay - 1.0) <= the time since the
    // players left; unordered does not fail.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.countdown))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        if (m_LeftAreaTime == -1.0f)
            return true;
        double const now = GetContentGameTime();
        double const left = m_LeftAreaTime;
        double const elapsed = GetContentTimeDistance(&left, &now);
        double const limit = (double)g_RmMultiplayerDelay - 1.0;
        if (limit > elapsed || limit != limit || elapsed != elapsed)
            return true;
        m_VignetteOffer->m_General.SendConversations(
            RM_COMM_GLOBAL_FAIL_COMBAT_RANGE, this, FindContentPlayerStateByShip(&fired->m_Activator));
        m_FailReason = pub::SinglePlayer() ? 0xb : 0xc;
        SetState(RM_STATE_FAILED);
        m_LeftAreaTime = -1.0f;
        return true;
    }

    // The 5 s tick (DAT_06fd3b7c): the countdown objective is taken out and, while time is
    // left (unordered stops), put back at the front with the remaining seconds. Retail reads
    // the objective without an end test: the tick only runs while it is active.
    if (RmMessageOf(this, event, RM_MSG_COUNTDOWN_TICK) != nullptr)
    {
        if (m_LeftAreaTime == -1.0f)
            return true;
        double const now = GetContentGameTime();
        double const left = m_LeftAreaTime;
        int const elapsed = (int)GetContentTimeDistance(&left, &now);
        CRmObjective* const countdown = *FindObjective(RM_OBJ_RETURN_TO_BATTLE);
        RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
        double const remaining = (double)g_RmMultiplayerDelay -
                                 (double)elapsed;
        if (!(remaining > 0.0))
            return true;
        unsigned int const systemID = m_VignetteOffer->m_System->m_SystemID;
        static_cast<CRmObjectiveType4*>(countdown)
            ->SetCountdown((int)remaining, systemID, 0x44d, m_Position);
        InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
        CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
        SendDelayedMessageToMe(&tick, 5.0f, SMMS_BROADCAST, 0);
        return true;
    }

    // A ship destroyed (DAT_06fd3ba8): its loot.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SHIP_DESTROYED))
    {
        unsigned int const objectID = static_cast<CRmShipMessage const*>(message)->m_ObjectID;
        SpawnRecordLoot(m_Ships->m_Records.FindByID(objectID));
        return true;
    }
    return false;
}

// State 3: on enter the mission hears the machine started; the target ships' marker
// (state 8) or the main battle's (state 10).
bool CRmVignetteMachine::HandleStart(CSMEventData const* event)
{
    if (!RmIsEnterEvent(event))
        return false;
    CStateMachineMessage started(RM_MSG_MACHINE_STARTED);
    SendImmediateMessage(&started, static_cast<CMessageHandler*>(m_Mission)->GetID());

    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();
    if (vignette->m_TargetShips.m_Active)
    {
        unsigned int const systemID = vignette->m_System->m_SystemID;
        CRmParamText* const guide = RmComponentObjective(&vignette->m_General, RM_OBJ_GUIDE_TO_PRE_BATTLE);
        static_cast<CRmObjectiveType2*>(guide)->SetMarker(systemID, 0x44d,
                                                          vignette->m_TargetShips.m_Position);
        AddObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE, static_cast<CRmObjective*>(guide));
        SetState(RM_STATE_PRE_BATTLE);
    }
    else
    {
        Vector const* center = RmMainBattleCenter(vignette);
        unsigned int const systemID = vignette->m_System->m_SystemID;
        CRmParamText* const guide =
            RmComponentObjective(&vignette->m_General, RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        static_cast<CRmObjectiveType2*>(guide)->SetMarker(systemID, 0x44d, *center);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, static_cast<CRmObjective*>(guide));
        SetState(RM_STATE_APPROACH_MAIN);
    }
    m_AreaRadius = 3500.0f;
    std::vector<CContentPlayerState*>* players = m_Mission->GetPlayerStates();
    for (std::vector<CContentPlayerState*>::iterator it = players->begin(); it != players->end();
         ++it)
    {
        if ((*it)->m_ShipObject == nullptr)
            continue;
        SendSystemConversations((*it)->m_PlayerID, (*it)->GetSystemRecord()->m_SystemID);
    }
    return true;
}

// State 8: the target ships' pre-battle.
bool CRmVignetteMachine::HandlePreBattle(CSMEventData const* event)
{
    static unsigned int const cookieTargetFar = RmNextVignetteCookie();     // DAT_06fd3b58
    static unsigned int const cookieTargetNear = RmNextVignetteCookie();    // DAT_06fd3b54

    // 2500 is DAT_06fbc2c4, 10000 DAT_06fbc2ec.
    if (RmIsEnterEvent(event))
    {
        m_Position = m_VignetteOffer->m_TargetShips.m_Position;
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieTargetNear, GetID(),
                                                m_VignetteOffer->m_System->m_SystemID,
                                                &m_VignetteOffer->m_TargetShips.m_Position, 2500.0f,
                                                GetMissionPlayers()));
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieTargetFar, GetID(),
                                                m_VignetteOffer->m_System->m_SystemID,
                                                &m_VignetteOffer->m_TargetShips.m_Position, 10000.0f,
                                                GetMissionPlayers()));
        return true;
    }

    // A player within 10000: the population is kept out of the target's 10000 sphere.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetFar))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        Vector const& target = m_VignetteOffer->m_TargetShips.m_Position;
        SpacePopAddExclusionSphere(target.x, target.y, target.z, 10000.0f);
        m_AreaReached = 1;
        return true;
    }

    // A player within 2500.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetNear))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        m_VignetteOffer->m_General.SendConversations(
            RM_COMM_PRE_BATTLE_SPAWN_RANGE, this, FindContentPlayerStateByShip(&fired->m_Activator));
        RemoveObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE);
        SetState(RM_STATE_TARGET_BATTLE);
        return true;
    }
    return false;
}

// State 9: the fight with the target ships.
bool CRmVignetteMachine::HandleTargetBattle(CSMEventData const* event)
{
    static unsigned int const cookieNextGroup = RmNextVignetteCookie();     // DAT_06fd3b50
    static unsigned int const cookieTargetDone = RmNextVignetteCookie();    // DAT_06fd3b4c
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();

    // The first target group spawns, the delayed ones (mode 1) get their cookie after
    // spawnTriggerParam seconds; the end condition by m_EndTriggerMode.
    if (RmIsEnterEvent(event))
    {
        AddAndRecordStateMachine(new CRmProximityLeaveTrigger(cookies.leaveArea, GetID(),
                                                     vignette->m_System->m_SystemID,
                                                     &vignette->m_TargetShips.m_Position,
                                                     m_AreaRadius + 250.0f, GetMissionPlayers()));
        std::vector<RmShipGroup>& groups = vignette->m_TargetShips.m_Groups;
        if (!groups.empty())
        {
            SpawnGroupWithTriggers(groups.front().serial, &vignette->m_TargetShips, cookieNextGroup);
            for (std::vector<RmShipGroup>::iterator it = m_VignetteOffer->m_TargetShips.m_Groups.begin() + 1;
                 it != m_VignetteOffer->m_TargetShips.m_Groups.end(); ++it)
            {
                if (it->spawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                    continue;
                CRmCookieMessage delayed(it->serial);
                SendDelayedMessageToMe(&delayed, (float)it->spawnTriggerParam,
                                           SMMS_SELF, 0);
            }
        }
        int const mode = m_VignetteOffer->m_TargetShips.m_EndTriggerMode;
        if (mode == RM_END_TIMER)
        {
            AddAndRecordStateMachine(new CRmTimerTrigger(
                cookieTargetDone, GetID(),
                (float)m_VignetteOffer->m_TargetShips.m_EndTriggerParam));
        }
        else if (mode == RM_END_SHIP_COUNT)
        {
            AddAndRecordStateMachine(new CRmShipCountTrigger(cookieTargetDone, GetID(), &m_Ships->m_Records,
                                                    m_VignetteOffer->m_TargetShips.m_EndTriggerParam));
        }
        else if (mode == RM_END_SHIP_HEALTH)
        {
            AddAndRecordStateMachine(new CRmShipHealthTrigger(cookieTargetDone, GetID(),
                                                     &m_Ships->m_Records,
                                                     m_VignetteOffer->m_TargetShips.m_EndTriggerParam, 2));
        }
        return true;
    }

    // The target fight is over once every target group spawned; the target component's
    // objective 3 marks the main battle (as key 2, at the front).
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetDone))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_TargetShips.m_Groups))
            return true;
        // Built and kept to the end unread, as retail.
        CRmRecordList flagged = m_Ships->Query(0, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        bool noneAlive = false;
        {
            CRmRecordList alive = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
            noneAlive = alive.m_Records.size() == 0;
        }
        if (noneAlive)
        {
            if (!RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
            {
                SetState(RM_STATE_SUCCEEDED);
                return true;
            }
            m_VignetteOffer->m_General.SendConversations(RM_COMM_KILLED_ALL_GOING_TO_MAIN, this, nullptr);
        }
        else
        {
            m_VignetteOffer->m_General.SendConversations(RM_COMM_NOT_KILLED_ALL_GOING_TO_MAIN, this,
                                                     nullptr);
        }
        Vector const* center = RmMainBattleCenter(m_VignetteOffer.Get());
        unsigned int const systemID = m_VignetteOffer->m_System->m_SystemID;
        CRmParamText* const guide =
            RmComponentObjective(&m_VignetteOffer->m_TargetShips, RM_OBJ_GUIDE_TO_MAIN_FROM_PRE);
        static_cast<CRmObjectiveType2*>(guide)->SetMarker(systemID, 0x44d, *center);
        InsertObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, static_cast<CRmObjective*>(guide),
                        m_ActiveObjectives.begin());
        SetState(RM_STATE_APPROACH_MAIN);
        return true;
    }

    // The next target group, unless every group spawned and no target objective is left.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieNextGroup))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->m_TargetShips.m_Groups))
        {
            if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) == m_ActiveObjectives.end() &&
                FindObjective(RM_OBJ_KILL_BIG_SOLAR) == m_ActiveObjectives.end() &&
                FindObjective(RM_OBJ_KILL_SHIPS) == m_ActiveObjectives.end() &&
                FindObjective(RM_OBJ_KILL_OTHER_SOLARS) == m_ActiveObjectives.end())
                return true;
        }
        SpawnGroupWithTriggers(fired->m_Activator, &m_VignetteOffer->m_TargetShips, cookieNextGroup);
        return true;
    }

    // A delayed target group (DAT_06fd3b78).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<CRmCookieMessage const*>(message)->m_Cookie,
                               &m_VignetteOffer->m_TargetShips, cookieNextGroup);
        return true;
    }

    // A whole group destroyed (DAT_06fd3ba4) is taken.
    if (RmMessageOf(this, event, RM_MSG_GROUP_DESTROYED) != nullptr)
        return true;

    // The flagged ships of a group died (DAT_06fd3ba0): once every target group spawned and
    // at most the countdown is active, the main battle starts (or state 5 with no main ships).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->m_ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_TargetShips.m_Groups))
            return true;
        if (m_ActiveObjectives.size() != 0)
        {
            if (m_ActiveObjectives.size() != 1)
                return true;
            if (FindObjective(RM_OBJ_RETURN_TO_BATTLE) == m_ActiveObjectives.end())
                return true;
        }
        if (m_ActiveObjectives.size() == 1)
        {
            RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
            m_LeftAreaTime = -1.0f;
        }
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
        {
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        m_VignetteOffer->m_General.SendConversations(RM_COMM_KILLED_ALL_GOING_TO_MAIN, this, nullptr);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE,
                     static_cast<CRmObjective*>(RmComponentObjective(&m_VignetteOffer->m_TargetShips,
                                                                     RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)));
        SetState(RM_STATE_APPROACH_MAIN);
        return true;
    }

    // The exit to state 10: every alive ship leaves its formation for the main battle
    // (2000 is DAT_06fbc2cc).
    if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_EXIT)
        return false;

    if (m_PendingState != RM_STATE_APPROACH_MAIN)
        return true;
    m_AreaRadius = g_RmVignetteOuterRadius;
    RefHandle<CObjListDirective> stayInRange;
    CreateObjListDirective(OBJLIST_STAY_IN_RANGE, &stayInRange.pointer);
    static_cast<CObjListStayInRange*>(stayInRange.pointer)
        ->SetSphere(RmMainBattleCenter(m_VignetteOffer.Get()), 2000.0f);
    RefHandle<CObjListDirective> gotoCenter;
    CreateObjListDirective(OBJLIST_GOTO_VEC, &gotoCenter.pointer);
    static_cast<CObjListGotoVec*>(gotoCenter.pointer)
        ->SetDestination(RmMainBattleCenter(m_VignetteOffer.Get()), 750.0f, -1.0f, 0, false, true);
    CRmRecordList alive = m_Ships->Query(0, 2, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = alive.m_Records.begin();
         it != alive.m_Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->m_NpcShip;
        RemoveFromFormation(ship);
        ship->CancelDirectives();
        ship->AddDirective(stayInRange.pointer);
        ship->AddDirective(gotoCenter.pointer);
        ship->RestartDirectives();
    }
    return true;
}

// State 10: on the way to the main battle.
bool CRmVignetteMachine::HandleApproachMain(CSMEventData const* event)
{
    static unsigned int const cookieMainShips = RmNextVignetteCookie();     // DAT_06fd3b48
    static unsigned int const cookieMainFar = RmNextVignetteCookie();       // DAT_06fd3b40
    static unsigned int const cookieMainNear = RmNextVignetteCookie();      // DAT_06fd3b3c
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // The objectives still at the old centre move to the main battle's (unordered skips);
    // 7500 is DAT_06fbc2b0.
    if (RmIsEnterEvent(event))
    {
        Vector const* centerPtr = RmMainBattleCenter(m_VignetteOffer.Get());
        Vector const center = *centerPtr;
        Vector const old = m_Position;
        for (std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
             it != m_ActiveObjectives.end(); ++it)
        {
            Vector at;
            if (!(*it)->GetPosition(&at))
                continue;
            double const dx = (double)at.x - (double)old.x;
            if (!(dx * dx <= 1.0))
                continue;
            double const dy = (double)at.y - (double)old.y;
            if (!(dy * dy <= 1.0))
                continue;
            double const dz = (double)at.z - (double)old.z;
            if (!(dz * dz <= 1.0))
                continue;
            (*it)->SetPosition(center);
        }
        m_Position = center;
        if (m_VignetteOffer->m_TargetShips.m_Active)
        {
            AddAndRecordStateMachine(new CRmProximityLeaveTrigger(
                cookies.leaveArea, GetID(), m_VignetteOffer->m_System->m_SystemID,
                RmMainBattleCenter(m_VignetteOffer.Get()), m_AreaRadius + 250.0f, GetMissionPlayers()));
        }
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieMainShips, GetID(),
                                                m_VignetteOffer->m_System->m_SystemID,
                                                RmMainBattleCenter(m_VignetteOffer.Get()), 7500.0f,
                                                GetMissionPlayers()));
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieMainFar, GetID(),
                                                m_VignetteOffer->m_System->m_SystemID,
                                                RmMainBattleCenter(m_VignetteOffer.Get()), 10000.0f,
                                                GetMissionPlayers()));
        return true;
    }

    // The flagged ships of a group died (DAT_06fd3ba0): with every main group spawned and no
    // target, loot or dock objective left, state 5.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->m_ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
            return true;
        if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_KILL_BIG_SOLAR) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_KILL_OTHER_SOLARS) != m_ActiveObjectives.end())
            return true;
        if (FindObjective(RM_OBJ_DESTROY_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_TRACTOR_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_RETURN_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_JETTISON_LOOT) != m_ActiveObjectives.end())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    // A solar destroyed (DAT_06fd3b9c): the last flagged solar of its type takes objective 4
    // (type 0) or 5 (type 1); with no flagged solar left the lone objective 8 goes; once
    // nothing else is left, state 5. Record not null-tested.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        unsigned int const solarID = static_cast<CRmSolarMessage const*>(message)->m_ObjectID;
        CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->m_Records.FindByID(solarID));
        size_t typeLeft = 0;
        {
            CRmRecordList left = m_Solars->Query(record->m_SolarType, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            typeLeft = left.m_Records.size();
        }
        if (typeLeft != 0)
            return true;
        if (record->m_SolarType == RM_SOLAR_BIG)
            RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
        else if (record->m_SolarType == RM_SOLAR_DEFENSIVE)
            RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
        size_t anyLeft = 0;
        {
            CRmRecordList left = m_Solars->Query(-1, 2, 2);
            anyLeft = left.m_Records.size();
        }
        if (anyLeft != 0)
            return true;
        if (m_ActiveObjectives.size() == 1 &&
            FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
            RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
            return true;
        if (FindObjective(RM_OBJ_DESTROY_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_TRACTOR_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_RETURN_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_JETTISON_LOOT) != m_ActiveObjectives.end())
            return true;
        // Retail searches key 7 through the FUN_06f90a40 getter here.
        std::vector<CRmObjective*>::iterator big = m_ActiveObjectives.begin();
        while (big != m_ActiveObjectives.end() && (*big)->m_Key != RM_OBJ_KILL_BIG_SHIPS)
            ++big;
        if (big != m_ActiveObjectives.end())
            return true;
        if (FindObjective(RM_OBJ_KILL_BIG_SOLAR) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_KILL_OTHER_SOLARS) != m_ActiveObjectives.end())
            return true;
        if (FindObjective(RM_OBJ_RETURN_TO_BATTLE) != m_ActiveObjectives.end())
        {
            RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
            m_LeftAreaTime = -1.0f;
        }
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    // A player within 7500: the solars spawn, a trigger at 2500 for the ships.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieMainShips))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        m_VignetteOffer->m_General.SendConversations(RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(&fired->m_Activator));
        SpawnSolars(&m_VignetteOffer->m_Solars.m_Solars);
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieMainNear, GetID(),
                                                m_VignetteOffer->m_System->m_SystemID,
                                                RmMainBattleCenter(m_VignetteOffer.Get()), 2500.0f,
                                                GetMissionPlayers()));
        return true;
    }

    // A player within 10000.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieMainFar))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        Vector const* center = RmMainBattleCenter(m_VignetteOffer.Get());
        SpacePopAddExclusionSphere(center->x, center->y, center->z, 10000.0f);
        m_AreaReached = 1;
        return true;
    }

    // A player within 2500.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieMainNear))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        m_VignetteOffer->m_General.SendConversations(RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(&fired->m_Activator));
        SetState(RM_STATE_MAIN_BATTLE);
        return true;
    }

    // The exit drops the main battle marker (key 2).
    if (event->IsSmEvent() && event->GetEventType() == SMET_EXIT)
    {
        RemoveObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        return true;
    }
    return false;
}

// State 11: the main battle.
bool CRmVignetteMachine::HandleMainBattle(CSMEventData const* event)
{
    static unsigned int const cookieNextGroup = RmNextVignetteCookie();     // DAT_06fd3b38
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // The flagged solars are marked; the first main group spawns unless delayed, every
    // delayed group gets its cookie.
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        m_AreaRadius = 3500.0f;
        CRmRecordList others = m_Solars->Query(1, 2, 2);
        if (others.m_Records.size() != 0)
        {
            CRmParamText* const kill =
                RmComponentObjective(&m_VignetteOffer->m_Solars, RM_OBJ_KILL_OTHER_SOLARS);
            static_cast<CRmObjectiveType3*>(kill)->SetTargetRecords(
                &others, GetMissionPlayers(), 2, m_VignetteOffer->m_System->m_SystemID, m_Position);
            AddObjective(RM_OBJ_KILL_OTHER_SOLARS, static_cast<CRmObjective*>(kill));
        }
        CRmRecordList big = m_Solars->Query(0, 2, 2);
        if (big.m_Records.size() != 0)
        {
            CRmParamText* const kill =
                RmComponentObjective(&m_VignetteOffer->m_Solars, RM_OBJ_KILL_BIG_SOLAR);
            static_cast<CRmObjectiveType3*>(kill)->SetTargetRecords(
                &big, GetMissionPlayers(), 2, m_VignetteOffer->m_System->m_SystemID, m_Position);
            AddObjective(RM_OBJ_KILL_BIG_SOLAR, static_cast<CRmObjective*>(kill));
        }
        if (!m_VignetteOffer->m_Ships.m_Groups.empty())
        {
            std::vector<RmShipGroup>::iterator first = m_VignetteOffer->m_Ships.m_Groups.begin();
            if (first->spawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                SpawnGroupWithTriggers(first->serial, &m_VignetteOffer->m_Ships, cookieNextGroup);
            for (std::vector<RmShipGroup>::iterator it = first;
                 it != m_VignetteOffer->m_Ships.m_Groups.end(); ++it)
            {
                if (it->spawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                    continue;
                CRmCookieMessage delayed(it->serial);
                SendDelayedMessageToMe(&delayed, (float)it->spawnTriggerParam,
                                           SMMS_SELF, 0);
            }
        }
        AddAndRecordStateMachine(new CRmProximityLeaveTrigger(
            cookies.leaveArea, GetID(), m_VignetteOffer->m_System->m_SystemID,
            RmMainBattleCenter(m_VignetteOffer.Get()), m_AreaRadius + 250.0f, GetMissionPlayers()));
        return true;
    }

    // The next main group.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieNextGroup))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups) && !HasTargetObjectives())
            return true;
        SpawnGroupWithTriggers(fired->m_Activator, &m_VignetteOffer->m_Ships, cookieNextGroup);
        return true;
    }

    // A delayed main group (DAT_06fd3b78).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<CRmCookieMessage const*>(message)->m_Cookie,
                               &m_VignetteOffer->m_Ships, cookieNextGroup);
        return true;
    }

    // The common tail of the two handlers below: with no objective or only the countdown,
    // state 5 (the countdown removed).
    struct Tail
    {
        static bool Run(CRmVignetteMachine* machine)
        {
            if (!machine->m_ActiveObjectives.empty())
            {
                if (machine->m_ActiveObjectives.size() != 1)
                    return true;
                if (machine->FindObjective(RM_OBJ_RETURN_TO_BATTLE) == machine->m_ActiveObjectives.end())
                    return true;
            }
            if (machine->m_ActiveObjectives.size() == 1)
            {
                machine->RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
                machine->m_LeftAreaTime = -1.0f;
            }
            machine->SetState(RM_STATE_SUCCEEDED);
            return true;
        }
    };

    // The flagged ships of a group died (DAT_06fd3ba0).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->m_ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
            return true;
        return Tail::Run(this);
    }

    // A solar destroyed (DAT_06fd3b9c).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        unsigned int const solarID = static_cast<CRmSolarMessage const*>(message)->m_ObjectID;
        CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->m_Records.FindByID(solarID));
        bool typeGone = false;
        {
            CRmRecordList left = m_Solars->Query(record->m_SolarType, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            typeGone = left.m_Records.empty();
        }
        if (!typeGone)
            return true;
        if (record->m_SolarType == RM_SOLAR_BIG)
            RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
        else if (record->m_SolarType == RM_SOLAR_DEFENSIVE)
            RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
        if (m_ActiveObjectives.size() == 1 &&
            FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
            RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->m_Ships.m_Groups))
            return true;
        return Tail::Run(this);
    }
    return false;
}

// State 12: the critical loot.
bool CRmVignetteMachine::HandleCriticalLoot(CSMEventData const* event)
{
    // Controller message 0x27 is taken (the "any state" dock failure does not apply here).
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
        return true;
    if (RmControllerOf(event, Message::Msg0x27) != nullptr)
        return true;

    // A mapped player with a ship left (DAT_06fd3b70): the critical loot he holds is dropped
    // next to his ship. False: the "any state" handler runs as well. The first
    // FindContentPlayerState call's result is unused, as retail.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        unsigned int const playerID = static_cast<CRmPlayerLeftMessage const*>(message)->m_PlayerID;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
        if (it == playerMap->end())
            return false;
        if (!it->second->HasShip())
            return false;
        CRmRecordList held = m_Loot->Query(0, 2, 0, 4, playerID);
        if (held.m_Records.empty())
            return false;

        CRmLootRecord* const record = static_cast<CRmLootRecord*>(held.m_Records.front());
        FindContentPlayerState(record->m_HolderID);
        unsigned int const shipID = FindContentPlayerState(record->m_HolderID)->GetShipID();
        CRmLootMessage drop(RM_MSG_DROP_LOOT, record->m_ObjectID, shipID);
        SendImmediateMessage(&drop, static_cast<CMessageHandler*>(m_Loot)->GetID());
        return false;
    }

    // The DAT_06fd3b6c drop of the loot record's holder (inlined several times).
    struct Drop
    {
        static void Send(CRmVignetteMachine* machine, CRmLootRecord* record)
        {
            unsigned int const shipID = FindContentPlayerState(record->m_HolderID)->GetShipID();
            CRmLootMessage drop(RM_MSG_DROP_LOOT, record->m_ObjectID, shipID);
            machine->SendImmediateMessage(&drop,
                                            static_cast<CMessageHandler*>(machine->m_Loot)->GetID());
        }
    };

    // The loot picked up (DAT_06fd3b90 {loot, ship}). Mode 1: dropped again.
    // Mode 2: a mission player has it -> objective 0xb goes, state 5. Mode 3: a mission player
    // has it -> objective 0xb goes, the dock of the offer base becomes objective 0xc. A
    // non-mission picker gets it dropped again.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_PICKED_UP))
    {
        CRmLootMessage const* picked = static_cast<CRmLootMessage const*>(message);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(picked->m_ObjectID));
        int const mode = record->m_CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
        {
            Drop::Send(this, record);
            return true;
        }
        if (mode != RM_CRITICAL_LOOT_TRACTOR && mode != RM_CRITICAL_LOOT_RETURN)
            return true;
        CContentPlayerState* picker = FindContentPlayerStateByShip(&picked->m_Value);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        if (playerMap->find(picker->m_PlayerID) == playerMap->end())
        {
            Drop::Send(this, record);
            return true;
        }
        RemoveObjective(RM_OBJ_TRACTOR_LOOT);
        if (mode == RM_CRITICAL_LOOT_TRACTOR)
        {
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }

        // The dock object of the offer base (FUN_06eac4d0) nearest the holder's ship.
        CContentPlayerState* holder = FindContentPlayerState(record->m_HolderID);
        CContentBase* base = FindContentBaseInfo(&m_VignetteOffer->m_OfferBase);
        Vector shipPosition;
        holder->m_ShipObject->GetPosition(&shipPosition);
        unsigned int const dockID = base->FindDockObject(&shipPosition);
        Vector where;
        Matrix orientation;
        pub::SpaceObj::GetLocation(dockID, where, orientation);
        std::vector<unsigned int> dock;
        dock.push_back(dockID);
        CRmParamText* const returnObject = RmComponentObjective(&m_VignetteOffer->m_General, RM_OBJ_RETURN_LOOT);
        static_cast<CRmObjectiveType3*>(returnObject)->SetTargets(
            &dock, GetMissionPlayers(), base->GetSystemInfo()->m_SystemID, where);
        AddObjective(RM_OBJ_RETURN_LOOT, static_cast<CRmObjective*>(returnObject));
        return true;
    }

    // The loot created again (DAT_06fd3b84): mode 3 -> the offer's objective 0xb marks the
    // loot; modes 1 / 2 -> the active objective 0xa / 0xb marks every alive critical loot of
    // the mode (no end test on the find, as retail).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_DROPPED))
    {
        unsigned int const lootID = static_cast<CRmLootMessage const*>(message)->m_ObjectID;
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(lootID));
        int const mode = record->m_CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_RETURN)
        {
            RemoveObjective(RM_OBJ_RETURN_LOOT);
            RemoveObjective(RM_OBJ_TRACTOR_LOOT);
            Vector where;
            Matrix orientation;
            pub::SpaceObj::GetLocation(record->m_ObjectID, where, orientation);
            unsigned int systemID = 0;
            pub::SpaceObj::GetSystem(record->m_ObjectID, systemID);
            CRmRecordList single;
            single.m_Records.push_back(record);
            CRmParamText* const tractor =
                RmComponentObjective(&m_VignetteOffer->m_General, RM_OBJ_TRACTOR_LOOT);
            static_cast<CRmObjectiveType3*>(tractor)->SetTargetRecords(
                &single, GetMissionPlayers(), 2, systemID, where);
            AddObjective(RM_OBJ_TRACTOR_LOOT, static_cast<CRmObjective*>(tractor));
            return true;
        }
        if (mode != RM_CRITICAL_LOOT_DESTROY && mode != RM_CRITICAL_LOOT_TRACTOR)
            return true;
        Vector where;
        Matrix orientation;
        pub::SpaceObj::GetLocation(record->m_ObjectID, where, orientation);
        unsigned int systemID = 0;
        pub::SpaceObj::GetSystem(record->m_ObjectID, systemID);
        std::vector<CRmObjective*>::iterator active =
            FindObjective(mode == RM_CRITICAL_LOOT_DESTROY ? RM_OBJ_DESTROY_LOOT : RM_OBJ_TRACTOR_LOOT);
        CRmRecordList critical = m_Loot->Query(record->m_CriticalLootMode, 2, 0, 2, 0);
        CRmObjective* const objective = *active;
        static_cast<CRmObjectiveType3*>(objective)
            ->SetTargetRecords(&critical, GetMissionPlayers(), 2, systemID, where);
        RebuildObjective(objective->m_Key);
        return true;
    }

    // The loot destroyed by a player (DAT_06fd3b94 {loot, ship}): mode 1 succeeds, modes 2 / 3
    // fail.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_DESTROYED))
    {
        CRmLootMessage const* destroyed = static_cast<CRmLootMessage const*>(message);
        CRmLootRecord* record =
            static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(destroyed->m_ObjectID));
        int const mode = record->m_CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
        {
            RemoveObjective(RM_OBJ_DESTROY_LOOT);
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        if (mode != RM_CRITICAL_LOOT_TRACTOR && mode != RM_CRITICAL_LOOT_RETURN)
            return true;
        RemoveObjective(RM_OBJ_TRACTOR_LOOT);
        m_VignetteOffer->m_General.SendConversations(RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT, this,
                                                 FindContentPlayerStateByShip(&destroyed->m_Value));
        m_FailReason = mode == RM_CRITICAL_LOOT_TRACTOR ? 4 : 5;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // The loot destroyed otherwise (DAT_06fd3b80); the reason is unchanged for another mode.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_LOST))
    {
        unsigned int const lootID = static_cast<CRmLootMessage const*>(message)->m_ObjectID;
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(lootID));
        int const mode = record->m_CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
            m_FailReason = 6;
        else if (mode == RM_CRITICAL_LOOT_TRACTOR)
            m_FailReason = 7;
        else if (mode == RM_CRITICAL_LOOT_RETURN)
            m_FailReason = 8;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // Controller message 0x39 of a mapped player (parms +0xc) holding the first critical loot.
    // False either way. Retail reads the first record without an empty test: in state 12 a
    // critical loot record exists.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        if (playerMap->find(parms[3]) == playerMap->end())
            return false;
        CRmRecordList critical = m_Loot->Query(0, 2, 0, 0, 0);
        CRmLootRecord* const first = static_cast<CRmLootRecord*>(critical.m_Records.front());
        if (first->m_State == RM_RECORD_TRACTORED && first->m_HolderID == parms[3])
        {
            m_FailReason = 9;
            SetState(RM_STATE_FAILED);
        }
        return false;
    }

    // The holder docked (DAT_06fd3b88 {loot, ship, base}): mode 3 at the offer base succeeds,
    // elsewhere fails.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_HOLDER_DOCKED))
    {
        CRmLootPlayerMessage const* docked = static_cast<CRmLootPlayerMessage const*>(message);
        CRmLootRecord* record =
            static_cast<CRmLootRecord*>(m_Loot->m_Records.FindByID(docked->m_ObjectID));
        if (record->m_CriticalLootMode != RM_CRITICAL_LOOT_RETURN)
            return true;
        if (docked->m_Value1 == m_VignetteOffer->m_OfferBase)
        {
            RemoveObjective(RM_OBJ_RETURN_LOOT);
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        m_FailReason = 10;
        SetState(RM_STATE_FAILED);
        return true;
    }
    return false;
}

// State 5: succeeded.
bool CRmVignetteMachine::HandleSucceeded(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        m_VignetteOffer->m_General.SendConversations(RM_COMM_GLOBAL_SUCCESS, this, nullptr);
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, 5.0f, SMMS_SELF, 0);
        return true;
    }
    if (RmMessageOf(this, event, SMM_TIMEOUT) != nullptr)
    {
        OnSucceeded();
        CStateMachineMessage done(RM_MSG_MACHINE_SUCCEEDED);
        SendDelayedMessage(&done, 0.001f, static_cast<CMessageHandler*>(m_Mission)->GetID());
        SetState(RM_STATE_DONE);
        return true;
    }
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.reenterArea))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        return true;
    }
    return false;
}

// State 6: failed.
bool CRmVignetteMachine::HandleFailed(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, 5.0f, SMMS_SELF, 0);
        return true;
    }
    if (RmMessageOf(this, event, SMM_TIMEOUT) != nullptr)
    {
        CRmMachineFailedMessage failed(m_FailReason);
        SendDelayedMessage(&failed, 0.001f, static_cast<CMessageHandler*>(m_Mission)->GetID());
        SetState(RM_STATE_DONE);
        return true;
    }
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.reenterArea))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        return true;
    }
    return false;
}

// State 7: done.
bool CRmVignetteMachine::HandleDone(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        Shutdown();
        return true;
    }
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.reenterArea))
    {
        if (fired->m_Final)
            RemoveMachine(fired->m_Sender);
        return true;
    }
    return false;
}
