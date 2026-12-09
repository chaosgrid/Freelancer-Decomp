// The NPC ship event list of TU53 (DAT_06fd1bd8): SpaceSupport routes the NPC ship events into
// it. The code is in NpcShipEventList.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"
#include "Common/INIReader.h"

#include <list>

class CContentNpcShip;

// ---------------------------------------------------------------------------------------
// TU53 NPC ship event list (DAT_06fd1bd8; ctor FUN_06f5ca60 from the _initterm thunk
// LAB_06f5ca20, dtor FUN_06f15350 from the atexit thunk FUN_06f5ca40). One record per NPC
// ship with a pending timer / lead / tether report; the timers are SpaceSupport's
// (DAT_06fd1c74), so SpaceSupport hands its timer and comm messages to HandleMessage.
// ---------------------------------------------------------------------------------------

// NpcShipEvent::Kind: what the timer reports.
enum NpcShipEventKind
{
    NPC_SHIP_EVENT_UNMUTE_COMM = 0,
    NPC_SHIP_EVENT_LEAD = 1,
    NPC_SHIP_EVENT_FOLLOW = 2,
    NPC_SHIP_EVENT_TETHER = 3
};

// List value (0x30; node 0x38).
struct NpcShipEvent
{
    CContentNpcShip* Ship;        // +0x00 matched by space object id (+4)
    unsigned int CommLineID;      // +0x04 SetCommLine; matched by msg 0xb
    unsigned int TimerID;         // +0x08 0 = no timer pending
    unsigned int ObjectID;        // +0x0c lead / tether object
    unsigned int LeadProgress;
    unsigned int FollowStatus;    // +0x14 kind 2 only; no writer in Content
    unsigned int TetherStatus;
    float Value;                  // +0x1c lead value (kind 2: follow distance)
    Vector Position;
    // +0x2c what the timer reports: 0 clear the ship's m_CommMuted, 1 lead_object_event,
    // 2 follow_event, 3 tether_object_event.
    int Kind;
};

class NpcShipEventList
{
public:
    // FUN_06f683e0: SpaceSupport messages 0x3e (timer), 0x39 (object destroyed), 0xb (comm
    // line finished).
    void HandleMessage(pub::Controller::Message msgID, void const* parms);
    void SetCommLine(CContentNpcShip* ship, unsigned int commLineID);
    void ClearTimer(CContentNpcShip* ship);
    // Mute the ship (SetCommMuted(true)) for Delay seconds.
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
