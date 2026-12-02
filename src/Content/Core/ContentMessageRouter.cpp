// Implementation of the StateMachine message router declared in ContentMessageRouter.h.
//
// Retail: Content.dll, TU36 (06f056d0-06f05d00).

#include "Core/ContentMessageRouter.h"
#include "Core/ContentInternal.h"
#include "Core/ContentStaticIds.h" // TU36 static IDs 06f056d0..06f058b0 (DAT_06fd0638..DAT_06fd05fc)

CContentMessageRouter* g_MessageRouter = nullptr;

CContentMessageRouterBase::CContentMessageRouterBase()
{
    g_MessageRouter = static_cast<CContentMessageRouter*>(this);
}

// FUN_06f05cf0.
CContentMessageRouterBase::~CContentMessageRouterBase()
{
    g_MessageRouter = nullptr;
}

// FUN_06f058d0 (06f058d0-06f05968).
CContentMessageRouter::CContentMessageRouter()
    : m_TimerID(g_ContentNextUniqueID++)
    , m_LastHandlerID(0)
{
}

// FUN_06f05990 (06f05990-06f05a6f). The handlers themselves are not deleted.
CContentMessageRouter::~CContentMessageRouter()
{
    std::list<CStateMachineMessage*>::iterator it = m_PendingMessages.begin();
    for (; it != m_PendingMessages.end(); ++it)
    {
        CStateMachineMessage* pending = *it;
        if (pending != nullptr)
            delete pending;
    }
}

// LAB_06f05a70 (06f05a70-06f05b85). Delay <= 0.0f (DAT_06fb444c): deliver now. Otherwise
// (greater or unordered) queue a clone and arm a timer.
void CContentMessageRouter::RouteMessage(CStateMachineMessage* msg, float delay,
                                         unsigned int target, unsigned int sender, int scope)
{
    if (delay <= 0.0f)
    {
        msg->SetDeliveryOptions(0.0f, sender, target, scope);
        CMessageHandler* handler = LookupHandlerByID(msg->m_Receiver);
        if (handler == nullptr)
            return;
        msg->m_Delivered = 1;
        handler->ReceiveMessage(msg);
        return;
    }

    float deliveryTime = (float)(GetContentGameTime() + delay);

    // Insert before the first queued message whose time is greater.
    std::list<CStateMachineMessage*>::iterator where = m_PendingMessages.begin();
    for (; where != m_PendingMessages.end(); ++where)
    {
        if ((*where)->m_DeliveryTime > deliveryTime)
            break;
    }

    CStateMachineMessage* copy = msg->Clone();
    copy->SetDeliveryOptions(deliveryTime, sender, target, scope);
    m_PendingMessages.insert(where, copy);

    pub::Controller::TimerExpired timer;
    timer.param1 = m_TimerID;
    timer.param2 = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
}

// FUN_06f05c00 (06f05c00-06f05c42).
unsigned int CContentMessageRouter::RegisterHandler(CMessageHandler* handler)
{
    m_Handlers.push_back(handler);
    ++m_LastHandlerID;
    return m_LastHandlerID;
}

// FUN_06f05c50 (06f05c50-06f05c8f).
void CContentMessageRouter::UnregisterHandler(CMessageHandler* handler)
{
    std::list<CMessageHandler*>::iterator it = m_Handlers.begin();
    for (; it != m_Handlers.end(); ++it)
    {
        if (*it == handler)
        {
            m_Handlers.erase(it);
            return;
        }
    }
}

// FUN_06f05ca0 (06f05ca0-06f05ce0).
CMessageHandler* CContentMessageRouter::LookupHandlerByID(unsigned int id)
{
    std::list<CMessageHandler*>::iterator it = m_Handlers.begin();
    for (; it != m_Handlers.end(); ++it)
    {
        if ((*it)->GetID() == id)
            return *it;
    }
    return nullptr;
}

// LAB_06f05b90 (06f05b90-06f05bf2). Only the timer armed by this router
// is handled: the earliest queued message is delivered like an immediate one, then
// deleted. Retail takes the first node without an emptiness test: every queued message armed
// exactly one timer.
void CContentMessageRouter::OnTimerExpired(pub::Controller::TimerExpired const* timer)
{
    if (timer->param1 != m_TimerID)
        return;

    std::list<CStateMachineMessage*>::iterator first = m_PendingMessages.begin();
    CStateMachineMessage* msg = *first;
    CMessageHandler* handler = LookupHandlerByID(msg->m_Receiver);
    if (handler != nullptr)
    {
        msg->m_Delivered = 1;
        handler->ReceiveMessage(msg);
    }
    if (msg != nullptr)
        delete msg;
    m_PendingMessages.erase(first);
}
