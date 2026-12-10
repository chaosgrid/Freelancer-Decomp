// Implementation of the StateMachine message router declared in ContentMessageRouter.h.
//
// Retail: Content.dll.

#include "ContentMessageRouter.h"
#include "ContentInternal.h"
#include "StaticIDs.h"

CContentMessageRouter* g_MessageRouter = nullptr;

CContentMessageRouterBase::CContentMessageRouterBase()
{
    g_MessageRouter = static_cast<CContentMessageRouter*>(this);
}

// Retail: 0x06f05cf0
CContentMessageRouterBase::~CContentMessageRouterBase()
{
    g_MessageRouter = nullptr;
}

// Retail: 0x06f058d0
CContentMessageRouter::CContentMessageRouter()
    : m_TimerID(g_ContentNextUniqueID++)
    , m_LastHandlerID(0)
{
}

// The handlers themselves are not deleted.
// Retail: 0x06f05990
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

// A delay of zero or less delivers now. Otherwise (greater or unordered) the router queues a
// clone and arms a timer.
// Retail: 0x06f05a70
void CContentMessageRouter::RouteMessage(CStateMachineMessage* msg, float delay,
                                         unsigned int target, unsigned int sender, int scope)
{
    if (delay <= 0.0f)
    {
        msg->SetDeliveryOptions(0.0f, sender, target, scope);
        CMessageHandler* handler = LookupHandlerByID(msg->Receiver);
        if (handler == nullptr)
            return;
        msg->Delivered = 1;
        handler->ReceiveMessage(msg);
        return;
    }

    float deliveryTime = (float)(GetContentGameTime() + delay);

    // Insert before the first queued message whose time is greater.
    std::list<CStateMachineMessage*>::iterator where = m_PendingMessages.begin();
    for (; where != m_PendingMessages.end(); ++where)
    {
        if ((*where)->DeliveryTime > deliveryTime)
            break;
    }

    CStateMachineMessage* copy = msg->Clone();
    copy->SetDeliveryOptions(deliveryTime, sender, target, scope);
    m_PendingMessages.insert(where, copy);

    pub::Controller::TimerExpired timer;
    timer.TimerID = m_TimerID;
    timer.UserData = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
}

// Retail: 0x06f05c00
unsigned int CContentMessageRouter::RegisterHandler(CMessageHandler* handler)
{
    m_Handlers.push_back(handler);
    ++m_LastHandlerID;
    return m_LastHandlerID;
}

// Retail: 0x06f05c50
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

// Retail: 0x06f05ca0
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

// Only the timer armed by this router is handled: the earliest queued message is delivered
// like an immediate one, then deleted. As in the original, the first node is taken without an
// emptiness test: every queued message arms exactly one timer.
// Retail: 0x06f05b90
void CContentMessageRouter::OnTimerExpired(pub::Controller::TimerExpired const* timer)
{
    if (timer->TimerID != m_TimerID)
        return;

    std::list<CStateMachineMessage*>::iterator first = m_PendingMessages.begin();
    CStateMachineMessage* msg = *first;
    CMessageHandler* handler = LookupHandlerByID(msg->Receiver);
    if (handler != nullptr)
    {
        msg->Delivered = 1;
        handler->ReceiveMessage(msg);
    }
    if (msg != nullptr)
        delete msg;
    m_PendingMessages.erase(first);
}
