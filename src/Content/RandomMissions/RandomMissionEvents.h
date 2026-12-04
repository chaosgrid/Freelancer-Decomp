// The event tests of the random-mission state machines (CDestroyMission, the runtime machine
// and its sub-machines, the triggers, the vignette machine): a controller event of one message,
// a state-machine message of one type for the current state, a fired trigger, the enter event.
// Retail writes them inline in every OnStateEvent.
//
// Retail: Content.dll, inline in TU27, TU57 and TU61.

#pragma once

#include "RandomMissionRuntime.h"   // CRmTriggerFiredMessage, RM_MSG_TRIGGER_FIRED
#include "Common/StateMachine.h"
#include "Server/Controller.h"      // pub::Controller::Message

// A message for every state (delivery state -1) or for the machine's current state.
inline bool RmIsForCurrentState(CStateMachine const* machine, CStateMachineMessage const* message)
{
    return message->m_DeliveryState == -1 || machine->GetState() == message->m_DeliveryState;
}

// The wrapped message of a message event (type 3) of the given message type for the current
// state; null for any other event. The tests run in this order: event type, delivery state,
// message type.
inline CStateMachineMessage const* RmMessageOf(CStateMachine const* machine,
                                               CSMEventData const* event, unsigned int type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return nullptr;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
    if (!RmIsForCurrentState(machine, message))
        return nullptr;
    if (message->m_MessageType != type)
        return nullptr;
    return message;
}

// RmMessageOf's tests alone, for a caller that does not read the message.
inline bool IsRmMessage(CStateMachine const* machine, CSMEventData const* event,
                        unsigned int const& type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
    return RmIsForCurrentState(machine, message) && message->m_MessageType == type;
}

// A trigger-fired message (RM_MSG_TRIGGER_FIRED) of the trigger with the given cookie.
inline CRmTriggerFiredMessage const* RmFiredTriggerOf(CStateMachine const* machine,
                                                      CSMEventData const* event,
                                                      unsigned int cookie)
{
    CStateMachineMessage const* message = RmMessageOf(machine, event, RM_MSG_TRIGGER_FIRED);
    if (message == nullptr)
        return nullptr;
    CRmTriggerFiredMessage const* fired = static_cast<CRmTriggerFiredMessage const*>(message);
    if (fired->m_Cookie != cookie)
        return nullptr;
    return fired;
}

// A controller event (type 4) of the given controller message; null for any other event. The
// event's int +0x08 (CSMControllerEvent::m_ControllerID) is the controller message id
// (CRandomMissionObject::HandleMissionMessage), read only after the type test.
inline CSMControllerEvent const* RmControllerOf(CSMEventData const* event,
                                                pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return nullptr;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    if ((pub::Controller::Message)controller->m_ControllerID != messageID)
        return nullptr;
    return controller;
}

// RmControllerOf's tests alone, for a caller that does not read the event.
inline bool IsRmControllerEvent(CSMEventData const* event, pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    return (pub::Controller::Message)static_cast<CSMControllerEvent const*>(event)->m_ControllerID ==
           messageID;
}

// The enter event, tested as retail inlines it: a state-machine event (type below 4), then the
// type itself.
inline bool RmIsEnterEvent(CSMEventData const* event)
{
    return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER;
}
