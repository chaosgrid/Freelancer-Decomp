// The StateMachine message router that every Content CMessageHandler /
// CStateMachineMessageHandler is bound to.
//
// GameSupport creates the single instance and deletes it in its destructor. The methods are in
// ContentMessageRouter.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/StateMachine.h"
#include "Server/Controller.h"

#include <list>

class CContentMessageRouter;

// The live router, or null.
extern CContentMessageRouter* g_MessageRouter;

// Abstract base over IMessageRouter. Its constructor publishes the object in g_MessageRouter;
// its destructor clears it.
class CContentMessageRouterBase : public IMessageRouter
{
protected:
    CContentMessageRouterBase();
    ~CContentMessageRouterBase();
};

// Delivers StateMachine messages to the registered handlers by id, at once or after a delay
// through a SpaceSupport timer.
class CContentMessageRouter : public CContentMessageRouterBase
{
public:
    CContentMessageRouter();

    void RouteMessage(CStateMachineMessage* msg, float delay, unsigned int target,
                      unsigned int sender, int scope) override;
    unsigned int RegisterHandler(CMessageHandler* handler) override;
    void UnregisterHandler(CMessageHandler* handler) override;
    CMessageHandler* LookupHandlerByID(unsigned int id) override;
    virtual ~CContentMessageRouter();
    // SpaceSupport forwards its timer message here, for the timers RouteMessage sets on
    // g_SpaceSupportControllerID.
    virtual void OnTimerExpired(pub::Controller::TimerExpired const* timer);

private:
    std::list<CStateMachineMessage*> m_PendingMessages;   // ordered by delivery time
    unsigned int m_TimerID;                               // g_ContentNextUniqueID++ at construction
    unsigned int m_LastHandlerID;                         // last handler id handed out
    std::list<CMessageHandler*> m_Handlers;
};
