// The state machine family: CStateMachine, CStateMachineGroup and CMessageHandler, with the
// messages and event records they exchange.
//
// Implemented in Core/StateMachine.cpp.
//
// Retail: Common.dll, classes StateMachine, StateMachineMessage and MessageHandler.

#pragma once

#include "Exports.h"
#include "MarshalBuffer.h"

#include <cstddef>
#include <list>

// ---------------------------------------------------------------------------
// StateMachineEventType enum
// ---------------------------------------------------------------------------

// Enter goes to the new state after a change (and from Start / AddStateMachine), Exit to
// the old state before it; Message is CSMMessage's type, Controller CSMControllerEvent's.
// IsUserEvent() is type >= 4.
enum StateMachineEventType  // retail: STATE_MACHINE_EVENT_TYPE
{
    SMET_NONE           = 0,
    SMET_ENTER          = 1,
    SMET_EXIT           = 2,
    SMET_MESSAGE        = 3,
    SMET_CONTROLLER     = 4,
};

// ---------------------------------------------------------------------------
// State machine family. Retail exports these classes member by member: no vftable, no
// compiler-generated copy/assignment and no destructor it did not declare is exported, so
// COMMON_API sits on the members retail exports, not on the classes.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// CSMEventData — base event passed to the state machine's Process(). Its one virtual function
// is GetEventType; there is no virtual destructor.
// ---------------------------------------------------------------------------

struct CSMEventData  // retail: SMEventData
{
    COMMON_API CSMEventData(StateMachineEventType type);

    COMMON_API virtual StateMachineEventType GetEventType() const;  // retail: get_event_type

    // retail: is_sm_event
    COMMON_API bool IsSmEvent() const;
    // retail: is_user_event
    COMMON_API bool IsUserEvent() const;

public:
    void SetEventType(StateMachineEventType value) { m_EventType = value; }

private:
    StateMachineEventType m_EventType;
};

// ---------------------------------------------------------------------------
// CSMControllerEvent — controller-type event (SMET_CONTROLLER)
// ---------------------------------------------------------------------------

struct CSMControllerEvent : CSMEventData  // retail: SMControllerEvent
{
    int         ControllerID;
    const void* DataPtr;

    COMMON_API CSMControllerEvent(int id, const void* data);
};

// ---------------------------------------------------------------------------
// CSMMessage — wraps a CStateMachineMessage* as an event (SMET_MESSAGE)
// ---------------------------------------------------------------------------

class CStateMachineMessage; // forward

struct CSMMessage : CSMEventData  // retail: SMMessage
{
    CStateMachineMessage* Message;

    COMMON_API CSMMessage(CStateMachineMessage* msg);
};

// ---------------------------------------------------------------------------
// SmMessageScope enum
// ---------------------------------------------------------------------------

enum SmMessageScope  // retail: SM_MESSAGE_SCOPE
{
    SMMS_BROADCAST  = 0,
    SMMS_SELF       = 1,
    SMMS_TARGET     = 2,
};

// ---------------------------------------------------------------------------
// CStateMachineMessage — network/delayed message base class. DeliveryState starts at -1.
// ---------------------------------------------------------------------------

class CStateMachineMessage  // retail: StateMachineMessage
{
public:
    COMMON_API CStateMachineMessage();
    COMMON_API CStateMachineMessage(unsigned int type);
    // Sets MessageType, Sender, Receiver, DeliveryState and DeliveryTime; Delivered = 0
    // unconditionally.
    COMMON_API CStateMachineMessage(float deliveryTime, unsigned int type, unsigned int sender,
                                   unsigned int receiver, int state);
    COMMON_API CStateMachineMessage(const CStateMachineMessage& other);
    COMMON_API virtual ~CStateMachineMessage();
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const;

    // Plain msvcrt malloc and free. noexcept: a VC6 new-expression tests the result for null
    // before constructing (Clone returns null on a failed malloc); a non-throwing allocation
    // function gives the same test.
    COMMON_API static void* operator new(size_t size) noexcept;
    COMMON_API static void operator delete(void* ptr);

    // Field accessors.
    // retail: get_message_type
    COMMON_API unsigned int GetMessageType() const;
    // retail: set_message_type
    COMMON_API void SetMessageType(unsigned int type);
    // retail: get_sender
    COMMON_API unsigned int GetSender() const;
    // retail: set_sender
    COMMON_API void SetSender(unsigned int inSender);
    // retail: get_receiver
    COMMON_API unsigned int GetReceiver() const;
    // retail: set_receiver
    COMMON_API void SetReceiver(unsigned int inReceiver);
    // retail: get_delivery_state
    COMMON_API int GetDeliveryState() const;
    // retail: set_delivery_state
    COMMON_API void SetDeliveryState(int state);
    // retail: get_delivery_time
    COMMON_API float GetDeliveryTime() const;
    // retail: set_delivery_time
    COMMON_API void SetDeliveryTime(float time);
    // retail: is_delivered
    COMMON_API bool IsDelivered() const;
    // retail: set_delivered
    COMMON_API void SetDelivered(bool inDelivered);
    // retail: set_delivery_options
    COMMON_API void SetDeliveryOptions(float time, unsigned int inSender,
                                         unsigned int inReceiver, int state);

    COMMON_API static unsigned int GenerateUniqueMessageType();

    unsigned int  MessageType;
    unsigned int  Sender;
    unsigned int  Receiver;
    int           DeliveryState;
    float         DeliveryTime;
    unsigned char Delivered;

private:
    // retail: s_unique_message_type_generator
    COMMON_API static unsigned int s_UniqueMessageTypeGenerator;
};

// ---------------------------------------------------------------------------
// CSMMChangeState — change-state message (extends CStateMachineMessage); adds NewState. Its
// destructor is implicit and not exported.
// ---------------------------------------------------------------------------

class CSMMChangeState : public CStateMachineMessage  // retail: SMMChangeState
{
public:
    COMMON_API CSMMChangeState(int newStateVal);
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const override;

    int NewState;
};

// ---------------------------------------------------------------------------
// IMessageRouter — abstract message routing interface. Nothing of it is exported and nothing
// in Common.dll implements it; the class only stores the pointer and calls through it.
// There is no virtual destructor. The callers:
//   RouteMessage       CMessageHandler's Send* functions
//   RegisterHandler    the CMessageHandler constructor; the result is the handler's id
//   UnregisterHandler  the CMessageHandler destructor
//   LookupHandlerByID  CStateMachineGroup::RemoveStateMachine(id); the result is the
//                      registered CMessageHandler sub-object
// The handler passed to and returned from the last three is always the CMessageHandler
// (sub-)object that registered itself. Method names are this port's own.
// ---------------------------------------------------------------------------

class CMessageHandler;

class IMessageRouter
{
public:
    virtual void RouteMessage(CStateMachineMessage* msg, float delay,
                              unsigned int target, unsigned int sender,
                              int scope) = 0;
    virtual unsigned int RegisterHandler(CMessageHandler* handler) = 0;
    virtual void UnregisterHandler(CMessageHandler* handler) = 0;
    virtual CMessageHandler* LookupHandlerByID(unsigned int id) = 0;
};

// ---------------------------------------------------------------------------
// CMessageHandler — sends messages via IMessageRouter. ReceiveMessage is pure; the class is
// abstract in the original too.
// ---------------------------------------------------------------------------

class CMessageHandler  // retail: MessageHandler
{
public:
    COMMON_API virtual ~CMessageHandler();
    virtual void ReceiveMessage(CStateMachineMessage* msg) = 0;

    COMMON_API CMessageHandler(IMessageRouter* router);

    COMMON_API unsigned int GetID() const;  // retail: get_id

protected:
    // retail: send_immediate_message
    COMMON_API virtual void SendImmediateMessage(CStateMachineMessage* msg, unsigned int target);
    // retail: send_delayed_message
    COMMON_API virtual void SendDelayedMessage(CStateMachineMessage* msg, float delay, unsigned int target);
    // retail: send_delayed_message_to_me
    COMMON_API virtual void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay, int scope);

    IMessageRouter* m_Router;
    unsigned int    m_HandlerID;
};

// ---------------------------------------------------------------------------
// CStateMachine — simple two-state FSM
// ---------------------------------------------------------------------------

class CStateMachine  // retail: StateMachine
{
public:
    COMMON_API virtual ~CStateMachine();
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event);

    // Pure in CStateMachine and in both derived classes, as in the original; concrete
    // machines in other modules supply it. Common.dll never implements it, so there is
    // nothing to name it from. Its shape comes from the calls in Process and
    // HandleStateChange: (event, a state -- m_CurrentState, or the -1 "any state"), returning
    // a bool that Process tests. The second argument is taken as a const reference.
    virtual bool OnStateEvent(const CSMEventData* event, int const& state) = 0;

    COMMON_API CStateMachine();

    // retail: get_state
    COMMON_API int GetState() const;
    COMMON_API void Start();                                            // retail: start
    COMMON_API void Reset();                                            // retail: reset

protected:
    // retail: handle_state_change
    COMMON_API virtual void HandleStateChange();
    // retail: set_state
    COMMON_API void SetState(int newState);

    int           m_CurrentState;
    int           m_PendingState;
    unsigned char m_PendingChange;
    unsigned char m_Processing;
};

// ---------------------------------------------------------------------------
// CStateMachineMessageHandler — receives messages, extends CMessageHandler
//
// Multiple inheritance: CStateMachine first, then CMessageHandler, and no fields of its own.
// The destructor is implicit (not exported). CStateMachine is the first base, so a
// CStateMachineMessageHandler* converts to CStateMachine* with no adjustment, and
// CStateMachineGroup calls handler->Process(event) directly.
// ---------------------------------------------------------------------------

// retail: StateMachineMessageHandler
class CStateMachineMessageHandler : public CStateMachine, public CMessageHandler
{
public:
    COMMON_API CStateMachineMessageHandler(IMessageRouter* router);

    // retail: receive_message
    COMMON_API virtual void ReceiveMessage(CStateMachineMessage* msg) override;

protected:
    // Not virtual, as in the original.
    // retail: send_delayed_message_to_me
    COMMON_API void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay,
                                               SmMessageScope scope, int targetID);
};

// ---------------------------------------------------------------------------
// CStateMachineGroup — manages multiple CStateMachineMessageHandlers (single inheritance from
// CStateMachineMessageHandler).
// MSVC lays out overloaded virtuals in reverse declaration order, hence the pointer overload
// is declared first.
// Two lists: the machines, and the machines marked for removal, held as iterators into the
// first list.
// ---------------------------------------------------------------------------

class CStateMachineGroup : public CStateMachineMessageHandler  // retail: StateMachineGroup
{
public:
    COMMON_API virtual ~CStateMachineGroup();

    COMMON_API CStateMachineGroup(IMessageRouter* router);

    // retail: add_state_machine
    COMMON_API virtual void AddStateMachine(CStateMachineMessageHandler* handler);
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(const CStateMachineMessageHandler* handler);
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(unsigned int id);

protected:
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event) override;
    // retail: remove_dying_machines
    COMMON_API void RemoveDyingMachines();

    typedef std::list<CStateMachineMessageHandler*> MachineList;

    MachineList                     m_Machines;
    std::list<MachineList::iterator> m_DyingMachines;
};
