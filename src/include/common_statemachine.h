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
enum STATE_MACHINE_EVENT_TYPE
{
    SMET_None           = 0,
    SMET_Enter          = 1,
    SMET_Exit           = 2,
    SMET_Message        = 3,
    SMET_Controller     = 4,
};

// ---------------------------------------------------------------------------
// State machine family. Retail exports these classes member by member: no vftable, no
// compiler-generated copy/assignment and no destructor it did not declare is exported, so
// COMMON_API sits on the members retail exports, not on the classes.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// SMEventData — base event passed to state machine process()
// Layout: vtable+0, EventType+4 → sizeof == 8. The vtable (.rdata:063a4998) has one slot,
// get_event_type -- no virtual destructor. SMMessage (063a49f8) and SMControllerEvent
// (063a4a00) have their own one-slot tables holding the same body.
// ---------------------------------------------------------------------------

struct SMEventData
{
    COMMON_API SMEventData(STATE_MACHINE_EVENT_TYPE Type);             // 0x06333040

    // Slot 0. 0x062d1ad0 (ICF-shared): MOV EAX,[this+4].
    COMMON_API virtual STATE_MACHINE_EVENT_TYPE get_event_type() const;

    COMMON_API bool is_sm_event() const;                               // 0x06333060
    COMMON_API bool is_user_event() const;                             // 0x06333070

    STATE_MACHINE_EVENT_TYPE EventType;  // +0x04
};

static_assert(sizeof(SMEventData) == 0x08, "SMEventData size");

// ---------------------------------------------------------------------------
// SMControllerEvent — controller-type event (type==4)
// Layout: vtable+0, type(4)+4, ControllerId+8, DataPtr+0xC → sizeof == 0x10
// ---------------------------------------------------------------------------

struct SMControllerEvent : SMEventData
{
    int         ControllerId;   // +0x08
    const void* DataPtr;        // +0x0C

    COMMON_API SMControllerEvent(int Id, const void* Data);           // 0x06333180
};

static_assert(sizeof(SMControllerEvent) == 0x10, "SMControllerEvent size");

// ---------------------------------------------------------------------------
// SMMessage — wraps a StateMachineMessage* as an event (type==3)
// Layout: vtable+0, type(3)+4, MessagePtr+8 → sizeof == 0x0C
// ---------------------------------------------------------------------------

class StateMachineMessage; // forward

struct SMMessage : SMEventData
{
    StateMachineMessage* Message;  // +0x08

    COMMON_API SMMessage(StateMachineMessage* Msg);                    // 0x06333160
};

static_assert(sizeof(SMMessage) == 0x0C, "SMMessage size");

// ---------------------------------------------------------------------------
// SM_MESSAGE_SCOPE enum
// ---------------------------------------------------------------------------

enum SM_MESSAGE_SCOPE
{
    SMMS_Broadcast  = 0,
    SMMS_Self       = 1,
    SMMS_Target     = 2,
};

// ---------------------------------------------------------------------------
// StateMachineMessage — network/delayed message base class
// Layout from clone() which allocates 0x1c and copies offsets 4..0x18:
//   +0x00  vtable  (.rdata:063a4980: [0] scalar deleting dtor, [1] clone)
//   +0x04  MessageType      (unsigned int)
//   +0x08  Sender           (unsigned int)
//   +0x0C  Receiver         (unsigned int)
//   +0x10  DeliveryState    (int, default -1)
//   +0x14  DeliveryTime     (float)
//   +0x18  bDelivered       (bool/byte)
// sizeof == 0x1C
// ---------------------------------------------------------------------------

class StateMachineMessage
{
public:
    COMMON_API StateMachineMessage();                                   // 0x06333290
    COMMON_API StateMachineMessage(unsigned int Type);                  // 0x063332c0
    // 0x063332f0 (??0StateMachineMessage@@QAE@MIIIH@Z -- float,uint,uint,uint,int).
    // +0x04 = Type, +0x08 = Sender, +0x0C = Receiver, +0x10 = State, +0x14 = Time, and
    // bDelivered = 0 unconditionally.
    COMMON_API StateMachineMessage(float DeliveryTime, unsigned int Type, unsigned int Sender,
                                   unsigned int Receiver, int State);    // 0x063332f0
    COMMON_API StateMachineMessage(const StateMachineMessage& Other);   // 0x06333330
    COMMON_API virtual ~StateMachineMessage();                          // 0x06332ee0
    COMMON_API virtual StateMachineMessage* clone() const;              // 0x06332ef0

    // ??2/??3StateMachineMessage: a bare jump to msvcrt malloc / free (0x062fd560 /
    // 0x062fd570, ICF-shared with Async::Action, GoodDesc, IAction, FmtStr::Val).
    // noexcept: a VC6 new-expression tests the result for null before constructing
    // (clone 06332f00 / 06332fe0 return null on a failed malloc); a non-throwing allocation
    // function gives the same test.
    COMMON_API static void* operator new(size_t Size) noexcept;
    COMMON_API static void operator delete(void* Ptr);

    // Field accessors. Most bodies are ICF-shared one-liners elsewhere in the image.
    COMMON_API unsigned int get_message_type() const;                   // 0x062d1ad0  [+0x04]
    COMMON_API void set_message_type(unsigned int Type);                // 0x06309b30
    COMMON_API unsigned int get_sender() const;                         // 0x062a66a0  [+0x08]
    COMMON_API void set_sender(unsigned int InSender);                  // 0x0631d940
    COMMON_API unsigned int get_receiver() const;                       // 0x0629fb90  [+0x0C]
    COMMON_API void set_receiver(unsigned int InReceiver);              // 0x06332f40
    COMMON_API int get_delivery_state() const;                          // 0x06263a70  [+0x10]
    COMMON_API void set_delivery_state(int State);                      // 0x06332f50
    COMMON_API float get_delivery_time() const;                         // 0x06332f60  [+0x14]
    COMMON_API void set_delivery_time(float Time);                      // 0x0633bad0
    COMMON_API bool is_delivered() const;                               // 0x06263bc0  [+0x18]
    COMMON_API void set_delivered(bool bInDelivered);                   // 0x06263bd0
    COMMON_API void set_delivery_options(float Time, unsigned int InSender,
                                         unsigned int InReceiver, int State); // 0x06333370

    COMMON_API static unsigned int GenerateUniqueMessageType();         // 0x06332f70

    unsigned int  MessageType;      // +0x04
    unsigned int  Sender;           // +0x08
    unsigned int  Receiver;         // +0x0C
    int           DeliveryState;    // +0x10
    float         DeliveryTime;     // +0x14
    unsigned char bDelivered;       // +0x18

private:
    // Retail: ?s_unique_message_type_generator@StateMachineMessage@@0IA (0 = private static).
    COMMON_API static unsigned int s_unique_message_type_generator;
};

static_assert(sizeof(StateMachineMessage) == 0x1C, "StateMachineMessage size");

// ---------------------------------------------------------------------------
// SMMChangeState — change-state message (extends StateMachineMessage)
// Adds NewState at +0x1C → sizeof == 0x20. Vtable .rdata:063a498c: [0] scalar deleting dtor
// (implicit, not exported), [1] clone.
// ---------------------------------------------------------------------------

class SMMChangeState : public StateMachineMessage
{
public:
    COMMON_API SMMChangeState(int NewStateVal);                         // 0x06332fa0
    COMMON_API virtual StateMachineMessage* clone() const override;     // 0x06332fd0

    int NewState;   // +0x1C
};

static_assert(sizeof(SMMChangeState) == 0x20, "SMMChangeState size");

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

class MessageHandler;

class IMessageRouter
{
public:
    virtual void RouteMessage(StateMachineMessage* Msg, float Delay,
                              unsigned int Target, unsigned int Sender,
                              int Scope) = 0;                       // +0x00
    virtual unsigned int RegisterHandler(MessageHandler* Handler) = 0; // +0x04
    virtual void UnregisterHandler(MessageHandler* Handler) = 0;       // +0x08
    virtual MessageHandler* LookupHandlerById(unsigned int Id) = 0;    // +0x0C
};

// ---------------------------------------------------------------------------
// MessageHandler — sends messages via IMessageRouter
// Layout: vtable+0, Router+4, HandlerId+8 → sizeof == 0x0C
// Vtable .rdata:063a49cc: [0] scalar deleting dtor, [1] receive_message = MSVCRT purecall
// (retail MessageHandler is abstract), [2] send_immediate_message, [3] send_delayed_message,
// [4] send_delayed_message_to_me.
// ---------------------------------------------------------------------------

class MessageHandler
{
public:
    COMMON_API virtual ~MessageHandler();                               // 0x063333f0
    virtual void receive_message(StateMachineMessage* Msg) = 0;         // slot 1, pure

    COMMON_API MessageHandler(IMessageRouter* Router);                  // 0x063333a0

    // 0x062a66a0 (ICF-shared): MOV EAX,[this+8].
    COMMON_API unsigned int get_id() const;

protected:
    COMMON_API virtual void send_immediate_message(StateMachineMessage* Msg, unsigned int Target);          // 0x06333410
    COMMON_API virtual void send_delayed_message(StateMachineMessage* Msg, float Delay, unsigned int Target); // 0x06333430
    COMMON_API virtual void send_delayed_message_to_me(StateMachineMessage* Msg, float Delay, int Scope);  // 0x06333460

    IMessageRouter* Router;         // +0x04
    unsigned int    HandlerId;      // +0x08
};

static_assert(sizeof(MessageHandler) == 0x0C, "MessageHandler size");

// ---------------------------------------------------------------------------
// StateMachine — simple two-state FSM
// Layout: vtable+0, CurrentState+4, PendingState+8, bPendingChange+0xC, bProcessing+0xD
// sizeof == 0x10 (with alignment padding)
// ---------------------------------------------------------------------------

class StateMachine
{
public:
    COMMON_API virtual ~StateMachine();                                 // slot 0, 0x06333220
    COMMON_API virtual void process(const SMEventData* Event);          // slot 1, 0x063339c0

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
    // (event, pointer to a state -- &CurrentState, or the .rdata -1 "any state"), returning
    // a bool that process tests. The second argument is taken as a const reference.
    virtual bool OnStateEvent(const SMEventData* Event, int const& State) = 0;

    COMMON_API StateMachine();                                          // 0x063331e0

    COMMON_API int get_state() const;                                   // 0x062d1ad0 [+0x04]
    COMMON_API void start();                                            // 0x06333230
    COMMON_API void reset();                                            // 0x06333260

protected:
    COMMON_API virtual void handle_state_change();                      // slot 3, 0x06333a00
    COMMON_API void set_state(int NewState);                            // 0x06333270

    int           CurrentState;     // +0x04
    int           PendingState;     // +0x08
    unsigned char bPendingChange;   // +0x0C
    unsigned char bProcessing;      // +0x0D
};

static_assert(sizeof(StateMachine) == 0x10, "StateMachine size");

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

class StateMachineMessageHandler : public StateMachine, public MessageHandler
{
public:
    COMMON_API StateMachineMessageHandler(IMessageRouter* Router);     // 0x06333080

    COMMON_API virtual void receive_message(StateMachineMessage* Msg) override; // 0x06333480

protected:
    // Not virtual: ?send_delayed_message_to_me@StateMachineMessageHandler@@IAEX... (IAE).
    COMMON_API void send_delayed_message_to_me(StateMachineMessage* Msg, float Delay,
                                               SM_MESSAGE_SCOPE Scope, int TargetId); // 0x063334b0
};

static_assert(sizeof(StateMachineMessageHandler) == 0x1C, "StateMachineMessageHandler size");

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

class StateMachineGroup : public StateMachineMessageHandler
{
public:
    COMMON_API virtual ~StateMachineGroup();                            // 0x06333610

    COMMON_API StateMachineGroup(IMessageRouter* Router);              // 0x06333530

    COMMON_API virtual void add_state_machine(StateMachineMessageHandler* Handler);          // 0x06333730
    COMMON_API virtual void remove_state_machine(const StateMachineMessageHandler* Handler); // 0x063337a0
    COMMON_API virtual void remove_state_machine(unsigned int Id);                          // 0x06333800

protected:
    COMMON_API virtual void process(const SMEventData* Event) override; // 0x06333840
    COMMON_API void remove_dying_machines();                            // 0x06333950

    typedef std::list<StateMachineMessageHandler*> FMachineList;

    FMachineList                     Machines;      // +0x1C (retail)
    std::list<FMachineList::iterator> DyingMachines; // +0x28 (retail)
};
