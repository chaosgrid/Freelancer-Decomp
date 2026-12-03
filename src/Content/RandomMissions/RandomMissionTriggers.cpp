// The trigger state machines and the machine group of the random-mission runtime, declared in
// RandomMissionRuntime.h.
//
// Retail: Content.dll, TU57.

#include "Core/StaticIDs.h"       // TU57's 16 static-init thunks

#include "RandomMissions/RandomMissionRuntime.h"

#include "NPCs/ContentShipBase.h"           // CContentShipBase (CContentPlayerShip's base)
#include "Core/ContentInternal.h"        // GetContentGameTime, GetContentTimeDistance
#include "Core/ContentMessageRouter.h"   // g_MessageRouter (DAT_06fcf254)
#include "Core/ContentPlayerState.h"     // CContentPlayerState, CContentPlayerShip
#include "NPCs/ContentSpaceObj.h"                // CContentSpaceObj::GetPosition
#include "Universe/SystemInfo.h"             // CSystemInfo::SystemId
#include "Common/CmnMisc.h"            // SMM_TIMEOUT
#include "Common/Net.h"

#include <algorithm>

// LAB_06f70fd0: StateMachineMessage::GenerateUniqueMessageType inlined.
unsigned int const RM_MSG_TRIGGER_FIRED = CStateMachineMessage::GenerateUniqueMessageType();

namespace
{
    bool RmTriggerIsForCurrentState(CStateMachine const* machine, CStateMachineMessage const* message)
    {
        return message->m_DeliveryState == -1 || machine->GetState() == message->m_DeliveryState;
    }

    // The inline squared distance of both proximity triggers, summed in retail's order on the
    // FPU.
    double RmTriggerDistanceSq(CContentPlayerState const* player, Vector const& center)
    {
        Vector position;
        player->m_ShipObject->GetPosition(&position);
        double const dx = (double)position.x - (double)center.x;
        double const dy = (double)position.y - (double)center.y;
        double const dz = (double)position.z - (double)center.z;
        return dz * dz + dx * dx + dy * dy;
    }
}

// =======================================================================================
// CRmTriggerFiredMessage
// =======================================================================================

// Inlined in LAB_06f71240.
CRmTriggerFiredMessage::CRmTriggerFiredMessage(unsigned int inCookie, bool inFinal,
                                               unsigned int inActivator)
    : CStateMachineMessage(RM_MSG_TRIGGER_FIRED)
    , m_Cookie(inCookie)
    , m_Final(inFinal)
    , m_Activator(inActivator)
{
}

// FUN_06f71840.
CStateMachineMessage* CRmTriggerFiredMessage::Clone() const
{
    return new CRmTriggerFiredMessage(*this);
}

// =======================================================================================
// CRmTrigger
// =======================================================================================

// FUN_06f70ff0. +0x30 is not written (only read after Fire stores it).
CRmTrigger::CRmTrigger(unsigned int inCookie, unsigned int inOwnerID, bool inOneShot,
                       float inRearmDelay)
    : CStateMachineMessageHandler(g_MessageRouter)
    , m_OwnerID(inOwnerID)
    , m_OneShot(inOneShot)
    , m_RearmDelay(inRearmDelay)
    , m_Cookie(inCookie)
{
}

// LAB_06f71090: the slot's result is dropped.
bool CRmTrigger::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
        return false;
    if (state == RM_TRIGGER_IDLE)
        OnIdle(event, state);
    else if (state == RM_TRIGGER_ARMED)
        OnArmed(event, state);
    else if (state == RM_TRIGGER_FIRED)
        OnFired(event, state);
    else if (state == RM_TRIGGER_REARM_WAIT)
        OnRearmWait(event, state);
    else if (state == RM_TRIGGER_DONE)
        OnDone(event, state);
    return false;
}

// FUN_06f71080 (ICF with every other +0x20 setter).
void CRmTrigger::SetActivator(unsigned int inActivator)
{
    m_Activator = inActivator;
}

// LAB_06f71100.
bool CRmTrigger::OnIdle(CSMEventData const* event, int const& state)
{
    if (state == RM_TRIGGER_IDLE && event->GetEventType() < SMET_CONTROLLER &&
        event->GetEventType() == SMET_ENTER)
    {
        SetState(RM_TRIGGER_ARMED);
        return true;
    }
    return false;
}

// LAB_06f71140. An unordered m_RearmDelay re-arms at once.
bool CRmTrigger::OnFired(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_FIRED || event->GetEventType() >= SMET_CONTROLLER ||
        event->GetEventType() != SMET_ENTER)
        return false;
    Fire();
    if (m_OneShot)
    {
        SetState(RM_TRIGGER_DONE);
        return true;
    }
    if (m_RearmDelay > 0.0f)
        SetState(RM_TRIGGER_REARM_WAIT);
    else
        SetState(RM_TRIGGER_ARMED);
    return true;
}

// FUN_06f711c0 (time distance FUN_06efec20, game time FUN_06efec10); unordered keeps waiting.
// True for every heartbeat in state 3.
bool CRmTrigger::OnRearmWait(CSMEventData const* event, int const& state)
{
    // A type 4 event's int +0x08 is the controller message id, cast back after the type test.
    if (state != RM_TRIGGER_REARM_WAIT || event->GetEventType() != SMET_CONTROLLER ||
        (pub::Controller::Message)(
            static_cast<CSMControllerEvent const*>(event)->m_ControllerID) !=
            pub::Controller::Message::HEARTBEAT)
        return false;
    double const now = GetContentGameTime();
    double const delay = (double)m_RearmDelay;
    if (GetContentTimeDistance(&now, &m_LastFireTime) > delay)
        SetState(RM_TRIGGER_ARMED);
    return true;
}

// LAB_06f9a6f0 (ICF).
bool CRmTrigger::OnDone(CSMEventData const* /*Event*/, int const& /*State*/)
{
    return false;
}

// LAB_06f71240. The final flag is m_OneShot unless the time is the -1.0 sentinel
// (DAT_06fb78f0).
void CRmTrigger::Fire()
{
    m_LastFireTime = GetContentGameTime();
    bool final = false;
    if (m_LastFireTime != -1.0 && m_OneShot)
        final = true;
    CRmTriggerFiredMessage message(m_Cookie, final, m_Activator);
    SendDelayedMessage(&message, 0.01f, m_OwnerID);
}

// =======================================================================================
// CRmProximityTrigger
// =======================================================================================

// FUN_06f712e0.
CRmProximityTrigger::CRmProximityTrigger(unsigned int inCookie, unsigned int inOwnerID,
                                         unsigned int inSystemID, Vector const* inCenter,
                                         float inRadius,
                                         std::vector<CContentPlayerState*> const* inPlayers)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Center(*inCenter)
    , m_RadiusSq(inRadius * inRadius)
    , m_SystemID(inSystemID)
    , m_Players(inPlayers)
{
}

// LAB_06f713f0. The system record is not null-tested. True for every heartbeat in state 1.
bool CRmProximityTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    // A type 4 event's int +0x08 is the controller message id, cast back after the type test.
    if (state != RM_TRIGGER_ARMED || event->GetEventType() != SMET_CONTROLLER ||
        (pub::Controller::Message)(
            static_cast<CSMControllerEvent const*>(event)->m_ControllerID) !=
            pub::Controller::Message::HEARTBEAT)
        return false;
    for (std::vector<CContentPlayerState*>::const_iterator it = m_Players->begin();
         it != m_Players->end(); ++it)
    {
        CContentPlayerState* const player = *it;
        if (player->m_ShipObject == nullptr || player->GetSystemRecord()->m_SystemID != m_SystemID)
            continue;
        if (RmTriggerDistanceSq(player, m_Center) <= (double)m_RadiusSq)
        {
            SetActivator(player->GetShipID());
            SetState(RM_TRIGGER_FIRED);
            return true;
        }
    }
    return true;
}

// =======================================================================================
// CRmTimerTrigger
// =======================================================================================

// FUN_06f714d0.
CRmTimerTrigger::CRmTimerTrigger(unsigned int inCookie, unsigned int inOwnerID, float inDelay)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Delay(inDelay)
{
}

// LAB_06f71560.
bool CRmTimerTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER)
    {
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, m_Delay, SMMS_SELF, 0);
        return true;
    }
    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
    if (RmTriggerIsForCurrentState(this, message) && message->m_MessageType == SMM_TIMEOUT)
    {
        SetState(RM_TRIGGER_FIRED);
        return true;
    }
    return false;
}

// =======================================================================================
// CRmProximityLeaveTrigger
// =======================================================================================

// FUN_06f71660.
CRmProximityLeaveTrigger::CRmProximityLeaveTrigger(
    unsigned int inCookie, unsigned int inOwnerID, unsigned int inSystemID,
    Vector const* inCenter, float inRadius, std::vector<CContentPlayerState*> const* inPlayers)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Center(*inCenter)
    , m_RadiusSq(inRadius * inRadius)
    , m_SystemID(inSystemID)
    , m_Players(inPlayers)
{
}

// LAB_06f71740. 1e10 is DAT_06fb781c; unordered distances are neither inside nor kept.
bool CRmProximityLeaveTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    // A type 4 event's int +0x08 is the controller message id, cast back after the type test.
    if (state != RM_TRIGGER_ARMED || event->GetEventType() != SMET_CONTROLLER ||
        (pub::Controller::Message)(
            static_cast<CSMControllerEvent const*>(event)->m_ControllerID) !=
            pub::Controller::Message::HEARTBEAT)
        return false;
    CContentPlayerState* last = nullptr;
    for (std::vector<CContentPlayerState*>::const_iterator it = m_Players->begin();
         it != m_Players->end(); ++it)
    {
        CContentPlayerState* const player = *it;
        if (player->m_ShipObject == nullptr || player->GetSystemRecord()->m_SystemID != m_SystemID)
            continue;
        double const distanceSq = RmTriggerDistanceSq(player, m_Center);
        if (distanceSq <= (double)m_RadiusSq)
            return true;
        if (distanceSq < 1.0e10)
            last = player;
    }
    if (last != nullptr)
        SetActivator(last->GetShipID());
    SetState(RM_TRIGGER_FIRED);
    return true;
}

// =======================================================================================
// CRmMachineGroup
// =======================================================================================

// FUN_06f718b0.
CRmMachineGroup::CRmMachineGroup(IMessageRouter* inRouter)
    : CStateMachineGroup(inRouter)
{
}

// FUN_06f71920.
CRmMachineGroup::~CRmMachineGroup()
{
    while (!m_Machines.empty())
    {
        RemoveStateMachine(m_Machines.front());
        m_Machines.erase(m_Machines.begin());
    }
    while (!m_StateMachines.empty())
    {
        RemoveStateMachine(m_StateMachines.front());
        m_StateMachines.erase(m_StateMachines.begin());
    }
}

// FUN_06f71bd0.
void CRmMachineGroup::AddAndRecordStateMachine(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_StateMachines.insert(m_StateMachines.end(), 1, id);
}

// FUN_06f71da0.
void CRmMachineGroup::AddMachine(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_Machines.insert(m_Machines.end(), 1, id);
}

// FUN_06f71af0.
void CRmMachineGroup::RemoveMachine(unsigned int id)
{
    RemoveStateMachine(id);
    std::vector<unsigned int>::iterator const newEnd =
        std::remove(m_StateMachines.begin(), m_StateMachines.end(), id);
    if (newEnd != m_StateMachines.end())
    {
        m_StateMachines.erase(newEnd, m_StateMachines.end());
        return;
    }
    m_Machines.erase(std::remove(m_Machines.begin(), m_Machines.end(), id), m_Machines.end());
}

// LAB_06f71a30. The events are stack SMEventData (Content's copy of the table 06fb7620).
void CRmMachineGroup::HandleStateChange()
{
    while (m_PendingChange)
    {
        CSMEventData exit(SMET_EXIT);
        OnStateEvent(&exit, m_CurrentState);
        while (!m_StateMachines.empty())
        {
            RemoveStateMachine(m_StateMachines.front());
            m_StateMachines.erase(m_StateMachines.begin());
        }
        m_CurrentState = m_PendingState;
        m_PendingChange = 0;
        CSMEventData enter(SMET_ENTER);
        OnStateEvent(&enter, m_CurrentState);
    }
}
