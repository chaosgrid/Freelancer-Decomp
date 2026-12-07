// The NPC ship event list of SpaceSupport: the table of ships waiting for a comm line to end,
// a lead or tether timer, which SpaceSupport's controller messages are routed through.
//
// NpcShipEventList is declared in NpcShipEventList.h; the ship class is in ContentNpcShip.cpp.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "NPCs/ContentNpcShip.h"
#include "NpcShipEventList.h"
#include "Bases/BaseDB.h"               // CContentBase::BaseId
#include "Core/ContentInternal.h"      // g_SpaceSupportControllerID, g_ContentNextUniqueID, GetContentGameTime
#include "Core/ContentPlayerState.h"   // CContentPlayerStateBase
#include "DockQueues.h"           // RelocateShip (TU53 FUN_06f67740)
#include "NPCs/FactionProps.h"         // GetFactionProps (TU48 FUN_06f50650)
#include "Comms/Gcs.h"                  // PickVoiceLine (TU25 FUN_06eeb010)
#include "Guides/Guides.h"               // CContentGuide, CGuideDesc, CreateGuide
#include "Missions/MissionObjList.h"       // CreateObjListDirective, the TU40 directive classes
#include "NPCs/NpcArchetypes.h"             // NpcShipArch, FindNpcShipArch, g_NpcShipArchs
#include "Missions/ObjListDirective.h"
#include "NPCs/PilotPersonalities.h"   // GetPilotPersonalityWithJob
#include "SpacePop.h"           // g_SpacePopControllerID
#include "RandomMissions/RandomMissionDB.h"      // GetShipMissionProperties
#include "Universe/SystemInfo.h"
#include "Common/NewCharDB.h"       // pub::m_StateGraph::get_state_graph
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"   // ObjectDestroyedMessage

#include <cstring>


// ---------------------------------------------------------------------------------------
// TU53 event list (DAT_06fd1bd8)
// ---------------------------------------------------------------------------------------

// Ctor FUN_06f5ca60 (from _initterm LAB_06f5ca20), dtor FUN_06f15350 (atexit FUN_06f5ca40,
// guarded by bit 0 of DAT_06fd1bd4).
NpcShipEventList g_NpcShipEvents;

// Helpers local to this file.
namespace
{
    // First record whose ship has the same space object id (inlined in each list method).
    std::list<NpcShipEvent>::iterator FindShipEvent(std::list<NpcShipEvent>& events,
                                                     CContentNpcShip const* ship)
    {
        std::list<NpcShipEvent>::iterator it = events.begin();
        while (it != events.end() && it->Ship->GetSpaceObjID() != ship->GetSpaceObjID())
            ++it;
        return it;
    }
} // namespace

// FUN_06f683e0. Each message acts on the first matching record only. The result of the
// COMM_COMPLETE that the GCS manager sends itself (FUN_06ee8c50) is an unwritten stack word in
// retail; the port writes 0 there (CGcsConversationManager::Update, Gcs.cpp), so for those
// messages the result test always passes.
void NpcShipEventList::HandleMessage(pub::Controller::Message msgID, void const* parms)
{
    if (msgID == pub::Controller::Message::COMM_COMPLETE)
    {
        pub::Controller::CommCompleteMessage const* done =
            static_cast<pub::Controller::CommCompleteMessage const*>(parms);
        for (std::list<NpcShipEvent>::iterator it = m_Events.begin(); it != m_Events.end(); ++it)
        {
            if (it->Ship->GetSpaceObjID() == done->SpeakerID && it->CommLineID == done->LastTextID &&
                done->Result == 0)
            {
                it->Ship->OnCommLineDone();
                return;
            }
        }
        return;
    }
    if (msgID == pub::Controller::Message::OBJECT_DESTROYED)
    {
        ObjectDestroyedMessage const* destroyed = static_cast<ObjectDestroyedMessage const*>(parms);
        for (std::list<NpcShipEvent>::iterator it = m_Events.begin(); it != m_Events.end(); ++it)
        {
            if (it->Ship->GetSpaceObjID() == destroyed->ObjID)
            {
                m_Events.erase(it);
                return;
            }
        }
        return;
    }
    if (msgID != pub::Controller::Message::TIMER_EXPIRED)
        return;

    pub::Controller::TimerExpired const* timer =
        static_cast<pub::Controller::TimerExpired const*>(parms);
    for (std::list<NpcShipEvent>::iterator it = m_Events.begin(); it != m_Events.end(); ++it)
    {
        if (it->TimerID != timer->Param1)
            continue;
        CContentNpcShip* ship = it->Ship;
        switch (it->Kind)
        {
        case NPC_SHIP_EVENT_UNMUTE_COMM:
            ship->SetCommMuted(false);
            it->TimerID = 0;
            break;
        case NPC_SHIP_EVENT_LEAD:
            m_LastLeadProgress = 0;
            ship->LeadObjectEvent(ship->GetSpaceObjID(), it->ObjectID,
                                    (pub::AI::CContentCallback::LeadProgressType)it->LeadProgress,
                                    it->Value, it->Position);
            it->TimerID = 0;
            break;
        case NPC_SHIP_EVENT_FOLLOW:
            m_LastFollowStatus = 0;
            ship->FollowEvent(ship->GetSpaceObjID(), it->ObjectID,
                               (pub::AI::CContentCallback::FollowStatusType)it->FollowStatus,
                               it->Value);
            it->TimerID = 0;
            break;
        case NPC_SHIP_EVENT_TETHER:
            m_LastTetherStatus = 0;
            ship->TetherObjectEvent(ship->GetSpaceObjID(), it->ObjectID,
                                      (pub::AI::CContentCallback::TetherStatusType)it->TetherStatus,
                                      it->Position);
            it->TimerID = 0;
            break;
        default:
            break;
        }
        return;
    }
}

// FUN_06f68570. Retail leaves +0xc..+0x2c of a new record unset.
void NpcShipEventList::SetCommLine(CContentNpcShip* ship, unsigned int commLineID)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
    {
        found->CommLineID = commLineID;
        return;
    }
    NpcShipEvent event = NpcShipEvent();
    event.Ship = ship;
    event.CommLineID = commLineID;
    event.TimerID = 0;
    m_Events.push_back(event);
}

// FUN_06f68600.
void NpcShipEventList::ClearTimer(CContentNpcShip* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
        found->TimerID = 0;
}

// FUN_06f68630. The id counter is DAT_06fce76c.
void NpcShipEventList::StartTimer(CContentNpcShip* ship, float delay)
{
    unsigned int id = g_ContentNextUniqueID++;
    ship->SetCommMuted(true);
    ship->SetCommLinesLeft(5);

    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
    {
        found->TimerID = id;
        found->Kind = NPC_SHIP_EVENT_UNMUTE_COMM;
    }
    else
    {
        NpcShipEvent event = NpcShipEvent();
        event.Ship = ship;
        event.CommLineID = 0;
        event.TimerID = id;
        event.Kind = NPC_SHIP_EVENT_UNMUTE_COMM;
        m_Events.push_back(event);
    }

    pub::Controller::TimerExpired timer;
    timer.Param1 = id;
    timer.Param2 = 0;
    m_LastLeadProgress = 0;
    m_LastFollowStatus = 0;
    m_LastTetherStatus = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
}

// FUN_06f68710.
void NpcShipEventList::QueueLeadEvent(CContentNpcShip* ship, unsigned int objectID,
                                       unsigned int progress, float value, Vector const* position)
{
    unsigned int id = g_ContentNextUniqueID++;
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
    {
        found->ObjectID = objectID;
        found->Kind = NPC_SHIP_EVENT_LEAD;
        found->TimerID = id;
        found->LeadProgress = progress;
        found->Value = value;
        found->Position = *position;
    }
    else
    {
        NpcShipEvent event = NpcShipEvent();
        event.Ship = ship;
        event.CommLineID = 0;
        event.TimerID = id;
        event.ObjectID = objectID;
        event.LeadProgress = progress;
        event.Value = value;
        event.Position = *position;
        event.Kind = NPC_SHIP_EVENT_LEAD;
        m_Events.push_back(event);
    }

    pub::Controller::TimerExpired timer;
    timer.Param1 = id;
    timer.Param2 = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    m_LastLeadProgress = progress;
}

// FUN_06f68840.
void NpcShipEventList::QueueTetherEvent(CContentNpcShip* ship, unsigned int objectID,
                                         unsigned int status, Vector const* position)
{
    unsigned int id = g_ContentNextUniqueID++;
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
    {
        found->Kind = NPC_SHIP_EVENT_TETHER;
        found->ObjectID = objectID;
        found->TimerID = id;
        found->TetherStatus = status;
        found->Position = *position;
    }
    else
    {
        NpcShipEvent event = NpcShipEvent();
        event.Ship = ship;
        event.CommLineID = 0;
        event.TimerID = id;
        event.ObjectID = objectID;
        event.TetherStatus = status;
        event.Position = *position;
        event.Kind = NPC_SHIP_EVENT_TETHER;
        m_Events.push_back(event);
    }

    pub::Controller::TimerExpired timer;
    timer.Param1 = id;
    timer.Param2 = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    m_LastTetherStatus = status;
}
