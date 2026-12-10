// The NPC ship event list: SpaceSupport routes the NPC ship events into
// it. The code is in NpcShipEventList.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"
#include "Common/INIReader.h"

#include <list>

class CContentNpcShip;
class CContentShipBase;

// ---------------------------------------------------------------------------------------
// NPC ship event list. One record per NPC ship with a pending timer / lead / tether report;
// the timers are SpaceSupport's, so SpaceSupport hands its timer and comm messages to
// HandleMessage.
// ---------------------------------------------------------------------------------------

// NpcShipEvent::Kind: what the timer reports.
enum NpcShipEventKind
{
    NPC_SHIP_EVENT_UNMUTE_COMM = 0,
    NPC_SHIP_EVENT_LEAD = 1,
    NPC_SHIP_EVENT_FOLLOW = 2,
    NPC_SHIP_EVENT_TETHER = 3
};

// One record of the list.
struct NpcShipEvent
{
    CContentNpcShip* Ship;        // matched by space object id
    unsigned int CommLineID;      // SetCommLine; matched by COMM_COMPLETE
    unsigned int TimerID;         // 0 = no timer pending
    unsigned int ObjectID;        // lead / tether object
    unsigned int LeadProgress;
    unsigned int FollowStatus;    // NPC_SHIP_EVENT_FOLLOW only; nothing in Content writes it
    unsigned int TetherStatus;
    float Value;                  // lead value (NPC_SHIP_EVENT_FOLLOW: follow distance)
    Vector Position;
    // What the timer reports (NpcShipEventKind): NPC_SHIP_EVENT_UNMUTE_COMM clears the ship's
    // m_CommMuted, the others call LeadObjectEvent, FollowEvent or TetherObjectEvent.
    int Kind;
};

class NpcShipEventList
{
public:
    // SpaceSupport messages TIMER_EXPIRED, OBJECT_DESTROYED and COMM_COMPLETE.
    void HandleMessage(pub::Controller::Message msgID, void const* parms);
    void SetCommLine(CContentNpcShip* ship, unsigned int commLineID);
    void ClearTimer(CContentNpcShip* ship);
    // Stop the repeat of the ship's lead or tether line (its directive has ended).
    void EndRepeat(CContentShipBase const* ship);
    // Mute the ship (SetCommMuted(true)) for delay seconds.
    void StartTimer(CContentNpcShip* ship, float delay);
    // Report the lead event again in 30 s.
    void QueueLeadEvent(CContentNpcShip* ship, unsigned int objectID, unsigned int progress,
                        float value, Vector const* position);
    // Report the tether event again in 30 s.
    void QueueTetherEvent(CContentNpcShip* ship, unsigned int objectID, unsigned int status,
                          Vector const* position);

    unsigned int GetLastLeadProgress() const { return m_LastLeadProgress; }
    unsigned int GetLastTetherStatus() const { return m_LastTetherStatus; }

private:
    std::list<NpcShipEvent> m_Events;
    unsigned int m_LastLeadProgress = 0;
    unsigned int m_LastFollowStatus = 0;
    unsigned int m_LastTetherStatus = 0;
};

extern NpcShipEventList g_NpcShipEvents;
