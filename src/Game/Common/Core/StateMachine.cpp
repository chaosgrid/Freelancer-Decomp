// State machines: CSMEventData and its events, CStateMachineMessage and CSMMChangeState,
// CStateMachine, CMessageHandler, CStateMachineMessageHandler and CStateMachineGroup.
//
// The classes are declared in StateMachine.h.
//
// Retail: Common.dll.

#include "Common/StateMachine.h"
#include "Common/CmnMisc.h" // SMM_CHANGE_STATE (CSMMChangeState's message-type id)

#include <cstdlib>
#include <cstring>
#include <new>

// ===========================================================================
// CSMEventData
// ===========================================================================

// Retail: 0x06333040
CSMEventData::CSMEventData(StateMachineEventType type)
    : m_EventType(type)
{
}

// Retail: 0x062d1ad0
StateMachineEventType CSMEventData::GetEventType() const
{
    return m_EventType;
}

// Through the virtual GetEventType.
// Retail: 0x06333060
bool CSMEventData::IsSmEvent() const
{
    return GetEventType() < 4;
}

// Retail: 0x06333070
bool CSMEventData::IsUserEvent() const
{
    return GetEventType() >= 4;
}

// ===========================================================================
// CSMControllerEvent
// ===========================================================================

// Retail: 0x06333180
CSMControllerEvent::CSMControllerEvent(int id, const void* data)
    : CSMEventData(SMET_CONTROLLER)
    , ControllerID(id)
    , DataPtr(data)
{
}

// ===========================================================================
// CSMMessage
// ===========================================================================

// Retail: 0x06333160
CSMMessage::CSMMessage(CStateMachineMessage* msg)
    : CSMEventData(SMET_MESSAGE)
    , Message(msg)
{
}

// ===========================================================================
// CStateMachineMessage
// ===========================================================================

unsigned int CStateMachineMessage::s_UniqueMessageTypeGenerator = 0;

// Retail: 0x06333290
CStateMachineMessage::CStateMachineMessage()
    : MessageType(0)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(-1)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

// Retail: 0x063332c0
CStateMachineMessage::CStateMachineMessage(unsigned int type)
    : MessageType(type)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(-1)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

// Delivered is always 0 (there is no Delivered parameter).
// Retail: 0x063332f0
CStateMachineMessage::CStateMachineMessage(float time, unsigned int type, unsigned int inSender,
                                         unsigned int inReceiver, int state)
    : MessageType(type)
    , Sender(inSender)
    , Receiver(inReceiver)
    , DeliveryState(state)
    , DeliveryTime(time)
    , Delivered(0)
{
}

// Retail: 0x06333330
CStateMachineMessage::CStateMachineMessage(const CStateMachineMessage& other)
    : MessageType(other.MessageType)
    , Sender(other.Sender)
    , Receiver(other.Receiver)
    , DeliveryState(other.DeliveryState)
    , DeliveryTime(other.DeliveryTime)
    , Delivered(other.Delivered)
{
}

// Retail: 0x06332ee0
CStateMachineMessage::~CStateMachineMessage()
{
}

// Retail: 0x06332ef0
CStateMachineMessage* CStateMachineMessage::Clone() const
{
    return new CStateMachineMessage(*this);
}

// Retail: 0x06333370
void CStateMachineMessage::SetDeliveryOptions(float time, unsigned int inSender,
                                              unsigned int inReceiver, int state)
{
    DeliveryTime  = time;
    Sender        = inSender;
    Receiver      = inReceiver;
    DeliveryState = state;
    Delivered    = 0;
}

// Retail: 0x062fd560
void* CStateMachineMessage::operator new(size_t size) noexcept
{
    return malloc(size);
}

// Retail: 0x062fd570
void CStateMachineMessage::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x062d1ad0
unsigned int CStateMachineMessage::GetMessageType() const
{
    return MessageType;
}

// Retail: 0x06309b30
void CStateMachineMessage::SetMessageType(unsigned int type)
{
    MessageType = type;
}

// Retail: 0x062a66a0
unsigned int CStateMachineMessage::GetSender() const
{
    return Sender;
}

// Retail: 0x0631d940
void CStateMachineMessage::SetSender(unsigned int inSender)
{
    Sender = inSender;
}

// Retail: 0x0629fb90
unsigned int CStateMachineMessage::GetReceiver() const
{
    return Receiver;
}

// Retail: 0x06332f40
void CStateMachineMessage::SetReceiver(unsigned int inReceiver)
{
    Receiver = inReceiver;
}

// Retail: 0x06263a70
int CStateMachineMessage::GetDeliveryState() const
{
    return DeliveryState;
}

// Retail: 0x06332f50
void CStateMachineMessage::SetDeliveryState(int state)
{
    DeliveryState = state;
}

// Retail: 0x06332f60
float CStateMachineMessage::GetDeliveryTime() const
{
    return DeliveryTime;
}

// Retail: 0x0633bad0
void CStateMachineMessage::SetDeliveryTime(float time)
{
    DeliveryTime = time;
}

// Retail: 0x06263bc0
bool CStateMachineMessage::IsDelivered() const
{
    return Delivered != 0;
}

// Retail: 0x06263bd0
void CStateMachineMessage::SetDelivered(bool inDelivered)
{
    Delivered = inDelivered ? 1 : 0;
}

// Retail: 0x06332f70
unsigned int CStateMachineMessage::GenerateUniqueMessageType()
{
    s_UniqueMessageTypeGenerator++;
    return s_UniqueMessageTypeGenerator;
}

// ===========================================================================
// CSMMChangeState
// ===========================================================================

// Retail: 0x06332fa0
CSMMChangeState::CSMMChangeState(int newStateVal)
    : CStateMachineMessage()
    , NewState(newStateVal)
{
    // SMM_CHANGE_STATE is a runtime-assigned id (see CmnMisc.cpp), not a literal.
    MessageType = SMM_CHANGE_STATE;
}

// Retail: 0x06332fd0
CStateMachineMessage* CSMMChangeState::Clone() const
{
    return new CSMMChangeState(*this);
}

// ===========================================================================
// CStateMachine
// ===========================================================================

// Retail: 0x063331e0
CStateMachine::CStateMachine()
    : m_CurrentState(0)
    , m_PendingState(0)
    , m_PendingChange(0)
    , m_Processing(0)
{
}

// Retail: 0x06333220
CStateMachine::~CStateMachine()
{
}

// Retail: 0x062d1ad0
int CStateMachine::GetState() const
{
    return m_CurrentState;
}

// Retail: 0x06333230
void CStateMachine::Start()
{
    // A virtual Process() of a stack SMET_ENTER event.
    CSMEventData enterEvent(SMET_ENTER);
    Process(&enterEvent);
}

// Retail: 0x06333260
void CStateMachine::Reset()
{
    m_CurrentState = 0;
    m_PendingState = 0;
}

// Retail: 0x06333270
void CStateMachine::SetState(int newState)
{
    if (newState != m_CurrentState)
    {
        m_PendingState = newState;
        m_PendingChange = 1;
    }
}

// Constants local to this file.
namespace
{
    // The -1 "any state" value Process() offers OnStateEvent when the current state did not
    // take the event.
    const int STATE_MACHINE_ANY_STATE = -1;
} // namespace

// Retail: 0x063339c0
void CStateMachine::Process(const CSMEventData* event)
{
    m_Processing = 1;
    if (!OnStateEvent(event, m_CurrentState))
        OnStateEvent(event, STATE_MACHINE_ANY_STATE);
    HandleStateChange();
    m_Processing = 0;
}

// Exit against the old state, commit, then Enter against the new state. A handler that calls
// SetState again re-arms the loop.
// Retail: 0x06333a00
void CStateMachine::HandleStateChange()
{
    while (m_PendingChange != 0)
    {
        CSMEventData event(SMET_EXIT);
        OnStateEvent(&event, m_CurrentState);
        m_CurrentState = m_PendingState;
        m_PendingChange = 0;
        event.SetEventType(SMET_ENTER);
        OnStateEvent(&event, m_CurrentState);
    }
}

// ===========================================================================
// CMessageHandler
// ===========================================================================

// No null check, as in the original.
// Retail: 0x063333a0
CMessageHandler::CMessageHandler(IMessageRouter* inRouter)
    : m_Router(inRouter)
{
    m_HandlerID = m_Router->RegisterHandler(this);
}

// No null check, as in the original.
// Retail: 0x063333f0
CMessageHandler::~CMessageHandler()
{
    m_Router->UnregisterHandler(this);
}

// Retail: 0x062a66a0
unsigned int CMessageHandler::GetID() const
{
    return m_HandlerID;
}

// Retail: 0x06333410
void CMessageHandler::SendImmediateMessage(CStateMachineMessage* msg, unsigned int target)
{
    m_Router->RouteMessage(msg, 0.0f, target, m_HandlerID, -1);
}

// Retail: 0x06333430
void CMessageHandler::SendDelayedMessage(CStateMachineMessage* msg, float delay, unsigned int target)
{
    m_Router->RouteMessage(msg, delay, target, m_HandlerID, -1);
}

// Retail: 0x06333460
void CMessageHandler::SendDelayedMessageToMe(CStateMachineMessage* msg, float delay, int scope)
{
    m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, scope);
}

// ===========================================================================
// CStateMachineMessageHandler
// ===========================================================================

// Retail: 0x06333080
CStateMachineMessageHandler::CStateMachineMessageHandler(IMessageRouter* inRouter)
    : CStateMachine()
    , CMessageHandler(inRouter)
{
    // The CMessageHandler sub-object registers itself in its own ctor.
}

// Retail: 0x06333480
void CStateMachineMessageHandler::ReceiveMessage(CStateMachineMessage* msg)
{
    // A stack CSMMessage through the virtual Process(). No null check on msg.
    CSMMessage event(msg);
    Process(&event);
}

// No null check on the router; a scope outside 0..2 does nothing.
// Retail: 0x063334b0
void CStateMachineMessageHandler::SendDelayedMessageToMe(
    CStateMachineMessage* msg, float delay, SmMessageScope scope, int targetID)
{
    switch (scope)
    {
    case SMMS_SELF:
        // The CStateMachine base's m_CurrentState.
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, m_CurrentState);
        break;
    case SMMS_BROADCAST:
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, -1);
        break;
    case SMMS_TARGET:
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, targetID);
        break;
    }
}

// ===========================================================================
// CStateMachineGroup
// ===========================================================================

// The base, then two empty lists.
// Retail: 0x06333530
CStateMachineGroup::CStateMachineGroup(IMessageRouter* inRouter)
    : CStateMachineMessageHandler(inRouter)
{
}

// Front to back, delete each machine (null-tested) and erase its node; then the members and
// the CMessageHandler base (which unregisters).
// Retail: 0x06333610
CStateMachineGroup::~CStateMachineGroup()
{
    MachineList::iterator it = m_Machines.begin();
    while (it != m_Machines.end())
    {
        delete *it;
        it = m_Machines.erase(it);
    }
}

// CStateMachine::Process written out, a dying-machine pass, then -- unless the event is an
// SMET_MESSAGE -- every machine processes it and a second pass follows. No null checks on the
// event or the machines.
// Retail: 0x06333840
void CStateMachineGroup::Process(const CSMEventData* event)
{
    m_Processing = 1;
    if (!OnStateEvent(event, m_CurrentState))
        OnStateEvent(event, STATE_MACHINE_ANY_STATE);
    HandleStateChange();
    m_Processing = 0;

    RemoveDyingMachines();

    if (event->GetEventType() == SMET_MESSAGE)
        return;

    for (MachineList::iterator it = m_Machines.begin(); it != m_Machines.end(); ++it)
        (*it)->Process(event);

    RemoveDyingMachines();
}

// No null test of handler.
// Retail: 0x06333730
void CStateMachineGroup::AddStateMachine(CStateMachineMessageHandler* handler)
{
    m_Machines.push_back(handler);
    CSMEventData enterEvent(SMET_ENTER);
    handler->Process(&enterEvent);
}

// Only marks the machine; RemoveDyingMachines deletes it, so a marked machine can still run in
// this tick's pass.
// Retail: 0x063337a0
void CStateMachineGroup::RemoveStateMachine(const CStateMachineMessageHandler* handler)
{
    for (MachineList::iterator it = m_Machines.begin(); it != m_Machines.end(); ++it)
    {
        if (*it == handler)
        {
            m_DyingMachines.push_back(it);
            return;
        }
    }
}

// The null-preserving down-cast from the CMessageHandler sub-object; the virtual call is made
// even for null. No null test of the router.
// Retail: 0x06333800
void CStateMachineGroup::RemoveStateMachine(unsigned int id)
{
    CMessageHandler* const registered = m_Router->LookupHandlerByID(id);
    RemoveStateMachine(static_cast<const CStateMachineMessageHandler*>(registered));
}

// Retail: 0x06333950
void CStateMachineGroup::RemoveDyingMachines()
{
    std::list<MachineList::iterator>::iterator it = m_DyingMachines.begin();
    while (it != m_DyingMachines.end())
    {
        delete **it;
        m_Machines.erase(*it);
        it = m_DyingMachines.erase(it);
    }
}
