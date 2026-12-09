// State machines: SMEventData and its events, StateMachineMessage and SMMChangeState,
// StateMachine, MessageHandler, StateMachineMessageHandler and StateMachineGroup.
//
// The classes are declared in StateMachine.h.
//
// Retail: Common.dll.

#include "Common/StateMachine.h"
#include "Common/CmnMisc.h" // SMM_CHANGE_STATE (SMMChangeState's message-type id)

#include <cstdlib>
#include <cstring>
#include <new>

// ===========================================================================
// SMEventData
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

bool CSMEventData::IsSmEvent() const
{
    // 0x06333060, through the virtual get_event_type.
    return GetEventType() < 4;
}

// Retail: 0x06333070
bool CSMEventData::IsUserEvent() const
{
    return GetEventType() >= 4;
}

// ===========================================================================
// SMControllerEvent
// ===========================================================================

// Retail: 0x06333180
CSMControllerEvent::CSMControllerEvent(int id, const void* data)
    : CSMEventData(SMET_CONTROLLER)
    , ControllerID(id)
    , DataPtr(data)
{
}

// ===========================================================================
// SMMessage
// ===========================================================================

// Retail: 0x06333160
CSMMessage::CSMMessage(CStateMachineMessage* msg)
    : CSMEventData(SMET_MESSAGE)
    , Message(msg)
{
}

// ===========================================================================
// StateMachineMessage
// ===========================================================================

unsigned int CStateMachineMessage::s_UniqueMessageTypeGenerator = 0;

CStateMachineMessage::CStateMachineMessage()
    : MessageType(0)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(-1)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

CStateMachineMessage::CStateMachineMessage(unsigned int type)
    : MessageType(type)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(-1)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

CStateMachineMessage::CStateMachineMessage(float time, unsigned int type, unsigned int inSender,
                                         unsigned int inReceiver, int state)
    : MessageType(type)
    , Sender(inSender)
    , Receiver(inReceiver)
    , DeliveryState(state)
    , DeliveryTime(time)
    , Delivered(0)
{
    // RVA 0xd32f0. Retail hardcodes delivered = 0 (there is no Delivered parameter).
}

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
    // RVA 0xd2ef0 (class operator new, i.e. malloc(0x1c), and the copy ctor inlined).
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

void* CStateMachineMessage::operator new(size_t size) noexcept
{
    // 0x062fd560: msvcrt malloc
    return malloc(size);
}

void CStateMachineMessage::operator delete(void* ptr)
{
    // 0x062fd570: msvcrt free
    free(ptr);
}

// The accessors below are ICF-shared one-line bodies.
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

void CStateMachineMessage::SetDeliveryTime(float time)
{
    // 0x0633bad0 (raw dword copy)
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
// SMMChangeState
// ===========================================================================

// Retail: 0x06332fa0
CSMMChangeState::CSMMChangeState(int newStateVal)
    : CStateMachineMessage()
    , NewState(newStateVal)
{
    // Retail loads the global SMM_CHANGE_STATE (a runtime-assigned id, see CmnMisc.cpp),
    // not a literal.
    MessageType = SMM_CHANGE_STATE;
}

// Retail: 0x06332fd0
CStateMachineMessage* CSMMChangeState::Clone() const
{
    // RVA 0xd2fd0 (malloc(0x20) and the copy ctor inlined).
    return new CSMMChangeState(*this);
}

// ===========================================================================
// StateMachine
// ===========================================================================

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
    // RVA 0xd3230: a virtual process() of a stack SMET_ENTER event. Vtable: 0 dtor,
    // 1 process, 2 pure (OnStateEvent), 3 handle_state_change.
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
    // .rdata:063a4978 -- the -1 "any state" value process() offers slot 2 when the current state
    // did not take the event.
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

void CStateMachine::HandleStateChange()
{
    // FUN_06333a00: Exit against the old state, commit, then Enter against the new state. A
    // handler that calls set_state again re-arms the loop.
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
// MessageHandler
// ===========================================================================

CMessageHandler::CMessageHandler(IMessageRouter* inRouter)
    : m_Router(inRouter)
{
    // FUN_063333a0. No null check in retail.
    m_HandlerID = m_Router->RegisterHandler(this);
}

CMessageHandler::~CMessageHandler()
{
    // FUN_063333f0. No null check in retail.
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
// StateMachineMessageHandler
// ===========================================================================

// Retail: 0x06333080
CStateMachineMessageHandler::CStateMachineMessageHandler(IMessageRouter* inRouter)
    : CStateMachine()
    , CMessageHandler(inRouter)
{
    // RVA 0xd3080: the MessageHandler sub-object (+0x10) registers itself in its own ctor.
}

// Retail: 0x06333480
void CStateMachineMessageHandler::ReceiveMessage(CStateMachineMessage* msg)
{
    // RVA 0xd3480: a stack SMMessage through the virtual process(). No null check on Msg.
    CSMMessage event(msg);
    Process(&event);
}

void CStateMachineMessageHandler::SendDelayedMessageToMe(
    CStateMachineMessage* msg, float delay, SmMessageScope scope, int targetID)
{
    // FUN_063334b0. No null check on the router; a scope outside 0..2 does nothing.
    switch (scope)
    {
    case SMMS_SELF:
        // The StateMachine base's m_CurrentState.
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
// StateMachineGroup
// ===========================================================================

CStateMachineGroup::CStateMachineGroup(IMessageRouter* inRouter)
    : CStateMachineMessageHandler(inRouter)
{
    // FUN_06333530: the base, then two empty std::lists. The 1 / 2 bytes stored near them are
    // the lists' allocator bytes (from the EH state counter's stack slots), not fields.
}

CStateMachineGroup::~CStateMachineGroup()
{
    // FUN_06333610: front to back, delete each machine (null-tested) and erase its node; then
    // the members and the MessageHandler base (which unregisters).
    MachineList::iterator it = m_Machines.begin();
    while (it != m_Machines.end())
    {
        delete *it;
        it = m_Machines.erase(it);
    }
}

void CStateMachineGroup::Process(const CSMEventData* event)
{
    // FUN_06333840: StateMachine::process inlined, a dying-machine pass, then -- unless the
    // event is a user event -- every machine processes it and a second pass follows. No null
    // checks on the event or the machines.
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

void CStateMachineGroup::AddStateMachine(CStateMachineMessageHandler* handler)
{
    // FUN_06333730. No null test of Handler.
    m_Machines.push_back(handler);
    CSMEventData enterEvent(SMET_ENTER);
    handler->Process(&enterEvent);
}

void CStateMachineGroup::RemoveStateMachine(const CStateMachineMessageHandler* handler)
{
    // FUN_063337a0: only marks the machine; remove_dying_machines deletes it, so a marked
    // machine can still run in this tick's pass.
    for (MachineList::iterator it = m_Machines.begin(); it != m_Machines.end(); ++it)
    {
        if (*it == handler)
        {
            m_DyingMachines.push_back(it);
            return;
        }
    }
}

void CStateMachineGroup::RemoveStateMachine(unsigned int id)
{
    // FUN_06333800: the null-preserving down-cast from the MessageHandler sub-object (+0x10);
    // the virtual call is made even for null. No null test of the router.
    CMessageHandler* const registered = m_Router->LookupHandlerByID(id);
    RemoveStateMachine(static_cast<const CStateMachineMessageHandler*>(registered));
}

void CStateMachineGroup::RemoveDyingMachines()
{
    // FUN_06333950, also inlined twice in process.
    std::list<MachineList::iterator>::iterator it = m_DyingMachines.begin();
    while (it != m_DyingMachines.end())
    {
        delete **it;
        m_Machines.erase(*it);
        it = m_DyingMachines.erase(it);
    }
}
