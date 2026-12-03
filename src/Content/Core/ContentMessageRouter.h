// The StateMachine message router that every Content MessageHandler /
// StateMachineMessageHandler is bound to.
//
// GameSupport creates the single instance (FUN_06efeb10: operator new(0x24) + FUN_06f058d0)
// and deletes it in its dtor (FUN_06efebb0: DAT_06fcf254->vtbl[+0x10](1)). The methods are in
// ContentMessageRouter.cpp.
//
// Retail: Content.dll, TU36 (06f056d0-06f05d00).

#pragma once

#include "Common/StateMachine.h"
#include "Server/Controller.h"

#include <list>

class CContentMessageRouter;

// Retail DAT_06fcf254: the live router, or null.
extern CContentMessageRouter* g_MessageRouter;

// Retail abstract base: vtable 06fb80d4 holds only the four IMessageRouter slots (all
// purecall). Its ctor (inlined at the top of FUN_06f058d0) publishes the object in
// DAT_06fcf254; its dtor FUN_06f05cf0 clears it.
class CContentMessageRouterBase : public IMessageRouter
{
protected:
    CContentMessageRouterBase();
    ~CContentMessageRouterBase();
};

// Retail object: 0x24 bytes, vtable 06fb80bc (6 slots).
class CContentMessageRouter : public CContentMessageRouterBase
{
public:
    // FUN_06f058d0.
    CContentMessageRouter();

    // Slot 0, LAB_06f05a70 (RET 0x14).
    void RouteMessage(CStateMachineMessage* msg, float delay, unsigned int target,
                      unsigned int sender, int scope) override;
    // Slot 1, FUN_06f05c00 (RET 4).
    unsigned int RegisterHandler(CMessageHandler* handler) override;
    // Slot 2, FUN_06f05c50 (RET 4).
    void UnregisterHandler(CMessageHandler* handler) override;
    // Slot 3, FUN_06f05ca0 (RET 4).
    CMessageHandler* LookupHandlerByID(unsigned int id) override;
    // Slot 4, FUN_06f05970 scalar deleting dtor -> FUN_06f05990.
    virtual ~CContentMessageRouter();
    // Slot 5, LAB_06f05b90 (RET 4): SpaceSupport forwards its timer message here
    // (06f5d74f), for the timers RouteMessage sets on DAT_06fd1c74.
    virtual void OnTimerExpired(pub::Controller::TimerExpired const* timer);

private:
    std::list<CStateMachineMessage*> m_PendingMessages;   // +0x04 ordered by delivery time
    unsigned int m_TimerID;                               // +0x10 DAT_06fce76c++ at construction
    unsigned int m_LastHandlerID;                         // +0x14 last handler id handed out
    std::list<CMessageHandler*> m_Handlers;                // +0x18
};
