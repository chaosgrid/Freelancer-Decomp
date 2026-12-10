// The NPC ship event list of SpaceSupport: the table of ships waiting for a comm line to end,
// a lead or tether timer, which SpaceSupport's controller messages are routed through.
//
// NpcShipEventList is declared in NpcShipEventList.h; the ship class is in ContentNpcShip.cpp.
//
// Retail: Content.dll.

#include "NPCs/ContentNpcShip.h"
#include "NpcShipEventList.h"
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "DockQueues.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "NPCs/NpcArchetypes.h"
#include "Missions/ObjListDirective.h"
#include "NPCs/PilotPersonalities.h"
#include "SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"

#include <cstring>


// ---------------------------------------------------------------------------------------
// NPC ship event list
// ---------------------------------------------------------------------------------------

NpcShipEventList g_NpcShipEvents;

// Helpers local to this file.
namespace
{
    // First record whose ship has the same space object id.
    std::list<NpcShipEvent>::iterator FindShipEvent(std::list<NpcShipEvent>& events,
                                                     CContentShipBase const* ship)
    {
        std::list<NpcShipEvent>::iterator it = events.begin();
        while (it != events.end() && it->Ship->SpaceObjID != ship->SpaceObjID)
            ++it;
        return it;
    }
} // namespace

// Each message acts on the first matching record only. The COMM_COMPLETE that the GCS manager
// sends itself (CGcsConversationManager::Update) carries result 0 here; the original leaves
// it unset. So for those messages the result test always passes.
// Retail: 0x06f683e0
void NpcShipEventList::HandleMessage(pub::Controller::Message msgID, void const* parms)
{
    if (msgID == pub::Controller::Message::COMM_COMPLETE)
    {
        pub::Controller::CommCompleteMessage const* done =
            static_cast<pub::Controller::CommCompleteMessage const*>(parms);
        for (std::list<NpcShipEvent>::iterator it = m_Events.begin(); it != m_Events.end(); ++it)
        {
            if (it->Ship->SpaceObjID == done->SpeakerID && it->CommLineID == done->LastTextID &&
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
            if (it->Ship->SpaceObjID == destroyed->ObjID)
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
        if (it->TimerID != timer->TimerID)
            continue;
        CContentNpcShip* ship = it->Ship;
        // A lead or tether event function sends its line again and queues the next repeat,
        // which gives the record a new timer id; while the status does not change the line
        // comes back every 30 s. A function that queues nothing leaves the repeat ended.
        it->TimerID = 0;
        // In combat the AI reports no lead or tether change, so the status may no longer
        // hold: the repeat ends.
        if (it->Kind != NPC_SHIP_EVENT_UNMUTE_COMM && ship->IsInCombat())
            return;
        switch (it->Kind)
        {
        case NPC_SHIP_EVENT_UNMUTE_COMM:
            ship->SetCommMuted(false);
            break;
        case NPC_SHIP_EVENT_LEAD:
            m_LastLeadProgress = 0;
            ship->LeadObjectEvent(ship->SpaceObjID, it->ObjectID,
                                    (pub::AI::CContentCallback::LeadProgressType)it->LeadProgress,
                                    it->Value, it->Position);
            break;
        case NPC_SHIP_EVENT_FOLLOW:
            m_LastFollowStatus = 0;
            ship->FollowEvent(ship->SpaceObjID, it->ObjectID,
                               (pub::AI::CContentCallback::FollowStatusType)it->FollowStatus,
                               it->Value);
            break;
        case NPC_SHIP_EVENT_TETHER:
            m_LastTetherStatus = 0;
            ship->TetherObjectEvent(ship->SpaceObjID, it->ObjectID,
                                      (pub::AI::CContentCallback::TetherStatusType)it->TetherStatus,
                                      it->Position);
            break;
        default:
            break;
        }
        return;
    }
}

// The original leaves the fields after TimerID of a new record unset; here they start at
// zero.
// Retail: 0x06f68570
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

// Retail: 0x06f68600
void NpcShipEventList::ClearTimer(CContentNpcShip* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
        found->TimerID = 0;
}

// A pending un-mute stays.
void NpcShipEventList::EndRepeat(CContentShipBase const* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end() && found->Kind != NPC_SHIP_EVENT_UNMUTE_COMM)
        found->TimerID = 0;
}

// Retail: 0x06f68630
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
    timer.TimerID = id;
    timer.UserData = 0;
    m_LastLeadProgress = 0;
    m_LastFollowStatus = 0;
    m_LastTetherStatus = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
}

// Retail: 0x06f68710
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
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    m_LastLeadProgress = progress;
}

// Retail: 0x06f68840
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
    timer.TimerID = id;
    timer.UserData = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    m_LastTetherStatus = status;
}
