// The state machine family: StateMachine, StateMachineGroup and MessageHandler, with the
// messages and event records they exchange.
//
// Implemented in Core/common_statemachine.cpp.
//
// Retail: Common.dll, classes StateMachine, StateMachineMessage and MessageHandler.

#pragma once

#include "common_exports.h"
#include "common_marshalbuffer.h" // MarshalBuffer (state machine messages are marshalled)

#include <cstddef>
#include <list>

// ---------------------------------------------------------------------------
// STATE_MACHINE_EVENT_TYPE enum
// ---------------------------------------------------------------------------

// Enter goes to the new state after a change (and from start / add_state_machine), Exit to
// the old state before it; Message is SMMessage's type, Controller SMControllerEvent's.
// is_user_event() is type >= 4.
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
// SMEventData — base event passed to state machine process()
// Layout: vtable+0, m_EventType+4 → sizeof == 8. The vtable (.rdata:063a4998) has one slot,
// get_event_type -- no virtual destructor. SMMessage (063a49f8) and SMControllerEvent
// (063a4a00) have their own one-slot tables holding the same body.
// ---------------------------------------------------------------------------

struct CSMEventData  // retail: SMEventData
{
    COMMON_API CSMEventData(StateMachineEventType type);             // 0x06333040

    // Slot 0. 0x062d1ad0 (ICF-shared): MOV EAX,[this+4].
    COMMON_API virtual StateMachineEventType GetEventType() const;  // retail: get_event_type

    // retail: is_sm_event
    COMMON_API bool IsSmEvent() const;                               // 0x06333060
    // retail: is_user_event
    COMMON_API bool IsUserEvent() const;                             // 0x06333070

    StateMachineEventType m_EventType;  // +0x04
};

static_assert(sizeof(CSMEventData) == 0x08, "CSMEventData size");

// ---------------------------------------------------------------------------
// SMControllerEvent — controller-type event (type==4)
// Layout: vtable+0, type(4)+4, ControllerId+8, DataPtr+0xC → sizeof == 0x10
// ---------------------------------------------------------------------------

struct CSMControllerEvent : CSMEventData  // retail: SMControllerEvent
{
    int         m_ControllerID;   // +0x08
    const void* m_DataPtr;        // +0x0C

    COMMON_API CSMControllerEvent(int id, const void* data);           // 0x06333180
};

static_assert(sizeof(CSMControllerEvent) == 0x10, "CSMControllerEvent size");

// ---------------------------------------------------------------------------
// SMMessage — wraps a StateMachineMessage* as an event (type==3)
// Layout: vtable+0, type(3)+4, MessagePtr+8 → sizeof == 0x0C
// ---------------------------------------------------------------------------

class CStateMachineMessage; // forward

struct CSMMessage : CSMEventData  // retail: SMMessage
{
    CStateMachineMessage* m_Message;  // +0x08

    COMMON_API CSMMessage(CStateMachineMessage* msg);                    // 0x06333160
};

static_assert(sizeof(CSMMessage) == 0x0C, "CSMMessage size");

// ---------------------------------------------------------------------------
// SM_MESSAGE_SCOPE enum
// ---------------------------------------------------------------------------

enum SmMessageScope  // retail: SM_MESSAGE_SCOPE
{
    SMMS_BROADCAST  = 0,
    SMMS_SELF       = 1,
    SMMS_TARGET     = 2,
};

// ---------------------------------------------------------------------------
// StateMachineMessage — network/delayed message base class
// Layout from clone() which allocates 0x1c and copies offsets 4..0x18:
//   +0x00  vtable  (.rdata:063a4980: [0] scalar deleting dtor, [1] clone)
//   +0x04  m_MessageType      (unsigned int)
//   +0x08  Sender           (unsigned int)
//   +0x0C  Receiver         (unsigned int)
//   +0x10  m_DeliveryState    (int, default -1)
//   +0x14  DeliveryTime     (float)
//   +0x18  m_Delivered       (bool/byte)
// sizeof == 0x1C
// ---------------------------------------------------------------------------

class CStateMachineMessage  // retail: StateMachineMessage
{
public:
    COMMON_API CStateMachineMessage();                                   // 0x06333290
    COMMON_API CStateMachineMessage(unsigned int type);                  // 0x063332c0
    // 0x063332f0 (??0StateMachineMessage@@QAE@MIIIH@Z -- float,uint,uint,uint,int).
    // +0x04 = Type, +0x08 = Sender, +0x0C = Receiver, +0x10 = State, +0x14 = Time, and
    // m_Delivered = 0 unconditionally.
    COMMON_API CStateMachineMessage(float deliveryTime, unsigned int type, unsigned int sender,
                                   unsigned int receiver, int state);    // 0x063332f0
    COMMON_API CStateMachineMessage(const CStateMachineMessage& other);   // 0x06333330
    COMMON_API virtual ~CStateMachineMessage();                          // 0x06332ee0
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const;              // 0x06332ef0

    // ??2/??3StateMachineMessage: a bare jump to msvcrt malloc / free (0x062fd560 /
    // 0x062fd570, ICF-shared with Async::Action, GoodDesc, IAction, FmtStr::Val).
    // noexcept: a VC6 new-expression tests the result for null before constructing
    // (clone 06332f00 / 06332fe0 return null on a failed malloc); a non-throwing allocation
    // function gives the same test.
    COMMON_API static void* operator new(size_t size) noexcept;
    COMMON_API static void operator delete(void* ptr);

    // Field accessors. Most bodies are ICF-shared one-liners elsewhere in the image.
    // retail: get_message_type
    COMMON_API unsigned int GetMessageType() const;                   // 0x062d1ad0  [+0x04]
    // retail: set_message_type
    COMMON_API void SetMessageType(unsigned int type);                // 0x06309b30
    // retail: get_sender
    COMMON_API unsigned int GetSender() const;                         // 0x062a66a0  [+0x08]
    // retail: set_sender
    COMMON_API void SetSender(unsigned int inSender);                  // 0x0631d940
    // retail: get_receiver
    COMMON_API unsigned int GetReceiver() const;                       // 0x0629fb90  [+0x0C]
    // retail: set_receiver
    COMMON_API void SetReceiver(unsigned int inReceiver);              // 0x06332f40
    // retail: get_delivery_state
    COMMON_API int GetDeliveryState() const;                          // 0x06263a70  [+0x10]
    // retail: set_delivery_state
    COMMON_API void SetDeliveryState(int state);                      // 0x06332f50
    // retail: get_delivery_time
    COMMON_API float GetDeliveryTime() const;                         // 0x06332f60  [+0x14]
    // retail: set_delivery_time
    COMMON_API void SetDeliveryTime(float time);                      // 0x0633bad0
    // retail: is_delivered
    COMMON_API bool IsDelivered() const;                               // 0x06263bc0  [+0x18]
    // retail: set_delivered
    COMMON_API void SetDelivered(bool inDelivered);                   // 0x06263bd0
    // retail: set_delivery_options
    COMMON_API void SetDeliveryOptions(float time, unsigned int inSender,
                                         unsigned int inReceiver, int state); // 0x06333370

    COMMON_API static unsigned int GenerateUniqueMessageType();         // 0x06332f70

    unsigned int  m_MessageType;      // +0x04
    unsigned int  m_Sender;           // +0x08
    unsigned int  m_Receiver;         // +0x0C
    int           m_DeliveryState;    // +0x10
    float         m_DeliveryTime;     // +0x14
    unsigned char m_Delivered;       // +0x18

private:
    // Retail: ?s_unique_message_type_generator@StateMachineMessage@@0IA (0 = private static).
    // retail: s_unique_message_type_generator
    COMMON_API static unsigned int s_UniqueMessageTypeGenerator;
};

static_assert(sizeof(CStateMachineMessage) == 0x1C, "CStateMachineMessage size");

// ---------------------------------------------------------------------------
// SMMChangeState — change-state message (extends StateMachineMessage)
// Adds NewState at +0x1C → sizeof == 0x20. Vtable .rdata:063a498c: [0] scalar deleting dtor
// (implicit, not exported), [1] clone.
// ---------------------------------------------------------------------------

class CSMMChangeState : public CStateMachineMessage  // retail: SMMChangeState
{
public:
    COMMON_API CSMMChangeState(int newStateVal);                         // 0x06332fa0
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const override;     // 0x06332fd0

    int m_NewState;   // +0x1C
};

static_assert(sizeof(CSMMChangeState) == 0x20, "CSMMChangeState size");

// ---------------------------------------------------------------------------
// IMessageRouter — abstract message routing interface. Nothing of it is exported and nothing
// in Common.dll implements it; the class only stores the pointer and calls through it.
// Slots from the call sites -- there is NO virtual destructor in front of them:
//   +0x00  MessageHandler::send_immediate_message 0x06333429 `CALL [EDX]` (5 args)
//   +0x04  MessageHandler::MessageHandler         0x063333ad `CALL [EAX+0x4]`, result = id
//   +0x08  MessageHandler::~MessageHandler        0x063333fe `CALL [EDX+0x8]`
//   +0x0C  StateMachineGroup::remove_state_machine 0x0633380d `CALL [EAX+0xc]`(Id), result
//          is the registered MessageHandler sub-object (the group subtracts 0x10)
// The handler passed to and returned from slots 1-3 is always the MessageHandler (sub-)object
// that registered itself. Method names are this port's own.
// ---------------------------------------------------------------------------

class CMessageHandler;

class IMessageRouter
{
public:
    virtual void RouteMessage(CStateMachineMessage* msg, float delay,
                              unsigned int target, unsigned int sender,
                              int scope) = 0;                       // +0x00
    virtual unsigned int RegisterHandler(CMessageHandler* handler) = 0; // +0x04
    virtual void UnregisterHandler(CMessageHandler* handler) = 0;       // +0x08
    virtual CMessageHandler* LookupHandlerByID(unsigned int id) = 0;    // +0x0C
};

// ---------------------------------------------------------------------------
// MessageHandler — sends messages via IMessageRouter
// Layout: vtable+0, Router+4, m_HandlerID+8 → sizeof == 0x0C
// Vtable .rdata:063a49cc: [0] scalar deleting dtor, [1] receive_message = MSVCRT purecall
// (retail MessageHandler is abstract), [2] send_immediate_message, [3] send_delayed_message,
// [4] send_delayed_message_to_me.
// ---------------------------------------------------------------------------

class CMessageHandler  // retail: MessageHandler
{
public:
    COMMON_API virtual ~CMessageHandler();                               // 0x063333f0
    virtual void ReceiveMessage(CStateMachineMessage* msg) = 0;         // slot 1, pure

    COMMON_API CMessageHandler(IMessageRouter* router);                  // 0x063333a0

    // 0x062a66a0 (ICF-shared): MOV EAX,[this+8].
    COMMON_API unsigned int GetID() const;  // retail: get_id

protected:
    // retail: send_immediate_message
    COMMON_API virtual void SendImmediateMessage(CStateMachineMessage* msg, unsigned int target);          // 0x06333410
    // retail: send_delayed_message
    COMMON_API virtual void SendDelayedMessage(CStateMachineMessage* msg, float delay, unsigned int target); // 0x06333430
    // retail: send_delayed_message_to_me
    COMMON_API virtual void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay, int scope);  // 0x06333460

    IMessageRouter* m_Router;         // +0x04
    unsigned int    m_HandlerID;      // +0x08
};

static_assert(sizeof(CMessageHandler) == 0x0C, "MessageHandler size");

// ---------------------------------------------------------------------------
// StateMachine — simple two-state FSM
// Layout: vtable+0, m_CurrentState+4, m_PendingState+8, m_PendingChange+0xC, m_Processing+0xD
// sizeof == 0x10 (with alignment padding)
// ---------------------------------------------------------------------------

class CStateMachine  // retail: StateMachine
{
public:
    COMMON_API virtual ~CStateMachine();                                 // slot 0, 0x06333220
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event);          // slot 1, 0x063339c0

    // Retail vtable slot 2, read out of StateMachine's own vtable at .rdata:0x063a49e4:
    //     063a49e4  LAB_06333200                      <- slot 0, scalar deleting dtor
    //     063a49e8  StateMachine::process             <- slot 1
    //     063a49ec  LAB_06391fb0                      <- slot 2, MSVCRT purecall
    //     063a49f0  StateMachine::handle_state_change <- slot 3
    // The same purecall entry is still present in both derived tables
    // (StateMachineMessageHandler 0x063a49a8, StateMachineGroup 0x063a4a10), so all three are
    // abstract in retail; concrete machines in other modules supply it. Common.dll never
    // implements it, so there is nothing to name it from. Its shape comes from the calls in
    // process (0x063339d5 / 063339e6) and handle_state_change (06333a2d / 06333a4f):
    // (event, pointer to a state -- &m_CurrentState, or the .rdata -1 "any state"), returning
    // a bool that process tests. The second argument is taken as a const reference.
    virtual bool OnStateEvent(const CSMEventData* event, int const& state) = 0;

    COMMON_API CStateMachine();                                          // 0x063331e0

    // retail: get_state
    COMMON_API int GetState() const;                                   // 0x062d1ad0 [+0x04]
    COMMON_API void Start();                                            // 0x06333230; retail: start
    COMMON_API void Reset();                                            // 0x06333260; retail: reset

protected:
    // retail: handle_state_change
    COMMON_API virtual void HandleStateChange();                      // slot 3, 0x06333a00
    // retail: set_state
    COMMON_API void SetState(int newState);                            // 0x06333270

    int           m_CurrentState;     // +0x04
    int           m_PendingState;     // +0x08
    unsigned char m_PendingChange;   // +0x0C
    unsigned char m_Processing;      // +0x0D
};

static_assert(sizeof(CStateMachine) == 0x10, "CStateMachine size");

// ---------------------------------------------------------------------------
// StateMachineMessageHandler — receives messages, extends MessageHandler
//
// From retail's vtables (0x063a49a0 / 0x063a49b4) and the ctor (0x06333080): this is
// multiple inheritance,
// StateMachine first (offset 0x00, its vtable) then MessageHandler second
// (offset 0x10, its own vtable) — sizeof 0x10 + 0x0C == 0x1C matches exactly,
// and no other fields are needed. The destructor is implicit (not exported).
//
// This is also why every "Handler->vtable[1](event)" call site elsewhere
// (StateMachineGroup::add_state_machine, ::process's machine-iteration loop) is
// really just `Handler->process(Event)`: StateMachine is the first base, so a
// StateMachineMessageHandler* converts to StateMachine* with no adjustment.
// ---------------------------------------------------------------------------

// retail: StateMachineMessageHandler
class CStateMachineMessageHandler : public CStateMachine, public CMessageHandler
{
public:
    COMMON_API CStateMachineMessageHandler(IMessageRouter* router);     // 0x06333080

    // retail: receive_message
    COMMON_API virtual void ReceiveMessage(CStateMachineMessage* msg) override; // 0x06333480

protected:
    // Not virtual: ?send_delayed_message_to_me@StateMachineMessageHandler@@IAEX... (IAE).
    // retail: send_delayed_message_to_me
    COMMON_API void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay,
                                               SmMessageScope scope, int targetID); // 0x063334b0
};

static_assert(sizeof(CStateMachineMessageHandler) == 0x1C, "CStateMachineMessageHandler size");

// ---------------------------------------------------------------------------
// StateMachineGroup — manages multiple StateMachineMessageHandlers
//
// Confirmed via retail's ctor (Common.dll.c @0xd3530): it performs the exact
// same base-construction vtable sequence as StateMachineMessageHandler's own
// ctor before patching in its own final vtables — i.e. StateMachineGroup
// inherits StateMachineMessageHandler (single inheritance).
// Vtable .rdata:063a4a08: [0] dtor, [1] process, [2] purecall, [3] handle_state_change,
// [4] add_state_machine, [5] remove_state_machine(unsigned), [6] remove_state_machine(const*).
// MSVC lays out overloaded virtuals in reverse declaration order, hence the pointer overload
// is declared first.
// Layout: StateMachineMessageHandler (0x1C), then two VC6 std::lists (allocator byte, head
// node, size; nodes are {next, prev, value}): +0x1C the machines, +0x28 the machines marked
// for removal, held as iterators into the first list (remove_state_machine 0x063337a0 stores
// the found node). Retail sizeof 0x34; the port's lists are the current CRT's, so this class
// is smaller here and nothing reaches its fields by offset.
// ---------------------------------------------------------------------------

class CStateMachineGroup : public CStateMachineMessageHandler  // retail: StateMachineGroup
{
public:
    COMMON_API virtual ~CStateMachineGroup();                            // 0x06333610

    COMMON_API CStateMachineGroup(IMessageRouter* router);              // 0x06333530

    // retail: add_state_machine
    COMMON_API virtual void AddStateMachine(CStateMachineMessageHandler* handler);          // 0x06333730
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(const CStateMachineMessageHandler* handler); // 0x063337a0
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(unsigned int id);                          // 0x06333800

protected:
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event) override; // 0x06333840
    // retail: remove_dying_machines
    COMMON_API void RemoveDyingMachines();                            // 0x06333950

    typedef std::list<CStateMachineMessageHandler*> MachineList;

    MachineList                     m_Machines;      // +0x1C (retail)
    std::list<MachineList::iterator> m_DyingMachines; // +0x28 (retail)
};
