// The NPC ship event list of SpaceSupport: the table of ships waiting for a comm line to end,
// a lead or tether timer, which SpaceSupport's controller messages are routed through.
//
// FNpcShipEventList is declared in NpcShip.h; the ship class is in NpcShip.cpp.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "NPCs/NpcShip.h"
#include "Bases/BaseDB.h"               // FContentBase::BaseId
#include "Core/ContentInternal.h"      // GSpaceSupportControllerId, GContentNextUniqueId, GetContentGameTime
#include "Core/ContentPlayerState.h"   // FContentPlayerStateBase
#include "SpaceSupport/DockQueues.h"           // RelocateShip (TU53 FUN_06f67740)
#include "NPCs/FactionProps.h"         // GetFactionProps (TU48 FUN_06f50650)
#include "Comms/Gcs.h"                  // PickVoiceLine (TU25 FUN_06eeb010)
#include "Guides/Guides.h"               // FContentGuide, FGuideDesc, CreateGuide
#include "Missions/MissionObjList.h"       // CreateObjListDirective, the TU40 directive classes
#include "NPCs/NpcArchetypes.h"             // FNpcShipArch, FindNpcShipArch, GNpcShipArchs
#include "Missions/ObjListDirective.h"
#include "NPCs/PilotPersonalities.h"   // GetPilotPersonalityWithJob
#include "SpaceSupport/SpacePop.h"           // GSpacePopControllerId
#include "RandomMissions/RandomMissionDB.h"      // GetShipMissionProperties
#include "Universe/SystemInfo.h"
#include "common_newchar.h"       // pub::StateGraph::get_state_graph
#include "server_pub.h"
#include "server_controller.h"

#include <cstring>


// ---------------------------------------------------------------------------------------
// TU53 event list (DAT_06fd1bd8)
// ---------------------------------------------------------------------------------------

// Ctor FUN_06f5ca60 (from _initterm LAB_06f5ca20), dtor FUN_06f15350 (atexit FUN_06f5ca40,
// guarded by bit 0 of DAT_06fd1bd4).
FNpcShipEventList GNpcShipEvents;

namespace
{
    // First record whose ship has the same space object id (inlined in each list method).
    std::list<FNpcShipEvent>::iterator FindShipEvent(std::list<FNpcShipEvent>& Events,
                                                     FContentNpcShip const* Ship)
    {
        std::list<FNpcShipEvent>::iterator It = Events.begin();
        while (It != Events.end() && It->Ship->SpaceObjId != Ship->SpaceObjId)
            ++It;
        return It;
    }
}

// FUN_06f683e0. Each message acts on the first matching record only. Parms[4] of the 0xb
// that the GCS manager sends itself (FUN_06ee8c50) is an unwritten stack word in retail;
// the port writes 0 there (FGcsConversationManager::Update, Gcs.cpp), so for those
// messages the Words[4] test always passes.
void FNpcShipEventList::HandleMessage(pub::Controller::EMessage MsgId, unsigned int const* Words)
{
    if (MsgId == pub::Controller::EMessage::CommComplete)
    {
        for (std::list<FNpcShipEvent>::iterator It = Events.begin(); It != Events.end(); ++It)
        {
            if (It->Ship->SpaceObjId == Words[2] && It->CommLineId == Words[3] && Words[4] == 0)
            {
                It->Ship->OnCommLineDone();
                return;
            }
        }
        return;
    }
    if (MsgId == pub::Controller::EMessage::ObjectDestroyed)
    {
        for (std::list<FNpcShipEvent>::iterator It = Events.begin(); It != Events.end(); ++It)
        {
            if (It->Ship->SpaceObjId == Words[0])
            {
                Events.erase(It);
                return;
            }
        }
        return;
    }
    if (MsgId != pub::Controller::EMessage::TimerExpired)
        return;

    for (std::list<FNpcShipEvent>::iterator It = Events.begin(); It != Events.end(); ++It)
    {
        if (It->TimerId != Words[0])
            continue;
        FContentNpcShip* Ship = It->Ship;
        switch (It->Kind)
        {
        case kNpcShipEventUnmuteComm:
            Ship->SetCommMuted(false);
            It->TimerId = 0;
            break;
        case kNpcShipEventLead:
            LastLeadProgress = 0;
            Ship->lead_object_event(Ship->SpaceObjId, It->ObjectId,
                                    static_cast<pub::AI::ContentCallback::LeadProgressType>(It->LeadProgress),
                                    It->Value, It->Position);
            It->TimerId = 0;
            break;
        case kNpcShipEventFollow:
            LastFollowStatus = 0;
            Ship->follow_event(Ship->SpaceObjId, It->ObjectId,
                               static_cast<pub::AI::ContentCallback::FollowStatusType>(It->FollowStatus),
                               It->Value);
            It->TimerId = 0;
            break;
        case kNpcShipEventTether:
            LastTetherStatus = 0;
            Ship->tether_object_event(Ship->SpaceObjId, It->ObjectId,
                                      static_cast<pub::AI::ContentCallback::TetherStatusType>(It->TetherStatus),
                                      It->Position);
            It->TimerId = 0;
            break;
        default:
            break;
        }
        return;
    }
}

// FUN_06f68570. Retail leaves +0xc..+0x2c of a new record unset.
void FNpcShipEventList::SetCommLine(FContentNpcShip* Ship, unsigned int CommLineId)
{
    std::list<FNpcShipEvent>::iterator Found = FindShipEvent(Events, Ship);
    if (Found != Events.end())
    {
        Found->CommLineId = CommLineId;
        return;
    }
    FNpcShipEvent Event = FNpcShipEvent();
    Event.Ship = Ship;
    Event.CommLineId = CommLineId;
    Event.TimerId = 0;
    Events.push_back(Event);
}

// FUN_06f68600.
void FNpcShipEventList::ClearTimer(FContentNpcShip* Ship)
{
    std::list<FNpcShipEvent>::iterator Found = FindShipEvent(Events, Ship);
    if (Found != Events.end())
        Found->TimerId = 0;
}

// FUN_06f68630. The id counter is DAT_06fce76c.
void FNpcShipEventList::StartTimer(FContentNpcShip* Ship, float Delay)
{
    unsigned int Id = GContentNextUniqueId++;
    Ship->SetCommMuted(true);
    Ship->CommLinesLeft = 5;

    std::list<FNpcShipEvent>::iterator Found = FindShipEvent(Events, Ship);
    if (Found != Events.end())
    {
        Found->TimerId = Id;
        Found->Kind = kNpcShipEventUnmuteComm;
    }
    else
    {
        FNpcShipEvent Event = FNpcShipEvent();
        Event.Ship = Ship;
        Event.CommLineId = 0;
        Event.TimerId = Id;
        Event.Kind = kNpcShipEventUnmuteComm;
        Events.push_back(Event);
    }

    pub::Controller::TimerExpired Timer;
    Timer.Param1 = Id;
    Timer.Param2 = 0;
    LastLeadProgress = 0;
    LastFollowStatus = 0;
    LastTetherStatus = 0;
    pub::SetTimer(GSpaceSupportControllerId, Timer, Delay);
}

// FUN_06f68710.
void FNpcShipEventList::QueueLeadEvent(FContentNpcShip* Ship, unsigned int ObjectId,
                                       unsigned int Progress, float Value, Vector const* Position)
{
    unsigned int Id = GContentNextUniqueId++;
    std::list<FNpcShipEvent>::iterator Found = FindShipEvent(Events, Ship);
    if (Found != Events.end())
    {
        Found->ObjectId = ObjectId;
        Found->Kind = kNpcShipEventLead;
        Found->TimerId = Id;
        Found->LeadProgress = Progress;
        Found->Value = Value;
        Found->Position = *Position;
    }
    else
    {
        FNpcShipEvent Event = FNpcShipEvent();
        Event.Ship = Ship;
        Event.CommLineId = 0;
        Event.TimerId = Id;
        Event.ObjectId = ObjectId;
        Event.LeadProgress = Progress;
        Event.Value = Value;
        Event.Position = *Position;
        Event.Kind = kNpcShipEventLead;
        Events.push_back(Event);
    }

    pub::Controller::TimerExpired Timer;
    Timer.Param1 = Id;
    Timer.Param2 = 0;
    pub::SetTimer(GSpaceSupportControllerId, Timer, 30.0f);
    LastLeadProgress = Progress;
}

// FUN_06f68840.
void FNpcShipEventList::QueueTetherEvent(FContentNpcShip* Ship, unsigned int ObjectId,
                                         unsigned int Status, Vector const* Position)
{
    unsigned int Id = GContentNextUniqueId++;
    std::list<FNpcShipEvent>::iterator Found = FindShipEvent(Events, Ship);
    if (Found != Events.end())
    {
        Found->Kind = kNpcShipEventTether;
        Found->ObjectId = ObjectId;
        Found->TimerId = Id;
        Found->TetherStatus = Status;
        Found->Position = *Position;
    }
    else
    {
        FNpcShipEvent Event = FNpcShipEvent();
        Event.Ship = Ship;
        Event.CommLineId = 0;
        Event.TimerId = Id;
        Event.ObjectId = ObjectId;
        Event.TetherStatus = Status;
        Event.Position = *Position;
        Event.Kind = kNpcShipEventTether;
        Events.push_back(Event);
    }

    pub::Controller::TimerExpired Timer;
    Timer.Param1 = Id;
    Timer.Param2 = 0;
    pub::SetTimer(GSpaceSupportControllerId, Timer, 30.0f);
    LastTetherStatus = Status;
}
