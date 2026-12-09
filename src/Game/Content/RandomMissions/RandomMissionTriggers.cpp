// The trigger state machines and the machine group of the random-mission runtime, declared in
// RandomMissionRuntime.h.
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"       // TU57's 16 static-init thunks

#include "RandomMissionRuntime.h"

#include "RandomMissionEvents.h"
#include "NPCs/ContentShipBase.h"           // CContentShipBase (CContentPlayerShip's base)
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"     // CContentPlayerState, CContentPlayerShip
#include "NPCs/ContentSpaceObj.h"                // CContentSpaceObj::GetPosition
#include "Universe/SystemInfo.h"
#include "Common/CmnMisc.h"

#include <algorithm>

// LAB_06f70fd0: StateMachineMessage::GenerateUniqueMessageType inlined.
unsigned int const RM_MSG_TRIGGER_FIRED = CStateMachineMessage::GenerateUniqueMessageType();

// Helpers local to this file.
namespace
{
    // The inline squared distance of both proximity triggers, summed in retail's order on the
    // FPU.
    double RmTriggerDistanceSq(CContentPlayerState const* player, Vector const& center)
    {
        Vector position;
        player->GetShipObject()->GetPosition(&position);
        double const dx = (double)position.x - (double)center.x;
        double const dy = (double)position.y - (double)center.y;
        double const dz = (double)position.z - (double)center.z;
        return dz * dz + dx * dx + dy * dy;
    }
} // namespace

// =======================================================================================
// CRmTriggerFiredMessage
// =======================================================================================

// Inlined in LAB_06f71240.
CRmTriggerFiredMessage::CRmTriggerFiredMessage(unsigned int inCookie, bool inFinal,
                                               unsigned int inActivator)
    : CStateMachineMessage(RM_MSG_TRIGGER_FIRED)
    , Cookie(inCookie)
    , Final(inFinal)
    , Activator(inActivator)
{
}

// Retail: 0x06f71840
CStateMachineMessage* CRmTriggerFiredMessage::Clone() const
{
    return new CRmTriggerFiredMessage(*this);
}

// =======================================================================================
// CRmTrigger
// =======================================================================================

// +0x30 is not written (only read after Fire stores it).
// Retail: 0x06f70ff0
CRmTrigger::CRmTrigger(unsigned int inCookie, unsigned int inOwnerID, bool inOneShot,
                       float inRearmDelay)
    : CStateMachineMessageHandler(g_MessageRouter)
    , m_OwnerID(inOwnerID)
    , m_OneShot(inOneShot)
    , m_RearmDelay(inRearmDelay)
    , m_Cookie(inCookie)
{
}

// The slot's result is dropped.
// Retail: 0x06f71090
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

// Retail: 0x06f71100
bool CRmTrigger::OnIdle(CSMEventData const* event, int const& state)
{
    if (state == RM_TRIGGER_IDLE && RmIsEnterEvent(event))
    {
        SetState(RM_TRIGGER_ARMED);
        return true;
    }
    return false;
}

// An unordered m_RearmDelay re-arms at once.
// Retail: 0x06f71140
bool CRmTrigger::OnFired(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_FIRED || !RmIsEnterEvent(event))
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
    if (state != RM_TRIGGER_REARM_WAIT ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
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

// The final flag is m_OneShot unless the time is the -1.0 sentinel
// (DAT_06fb78f0).
// Retail: 0x06f71240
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

// Retail: 0x06f712e0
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

// The system record is not null-tested. True for every heartbeat in state 1.
// Retail: 0x06f713f0
bool CRmProximityTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
        return false;
    for (std::vector<CContentPlayerState*>::const_iterator it = m_Players->begin();
         it != m_Players->end(); ++it)
    {
        CContentPlayerState* const player = *it;
        if (player->GetShipObject() == nullptr || player->GetSystemRecord()->GetSystemID() != m_SystemID)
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

// Retail: 0x06f714d0
CRmTimerTrigger::CRmTimerTrigger(unsigned int inCookie, unsigned int inOwnerID, float inDelay)
    : CRmTrigger(inCookie, inOwnerID, true, 1.0f)
    , m_Delay(inDelay)
{
}

// Retail: 0x06f71560
bool CRmTimerTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, m_Delay, SMMS_SELF, 0);
        return true;
    }
    if (IsRmMessage(this, event, SMM_TIMEOUT))
    {
        SetState(RM_TRIGGER_FIRED);
        return true;
    }
    return false;
}

// =======================================================================================
// CRmProximityLeaveTrigger
// =======================================================================================

// Retail: 0x06f71660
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

// 1e10 is DAT_06fb781c; unordered distances are neither inside nor kept.
// Retail: 0x06f71740
bool CRmProximityLeaveTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED ||
        !IsRmControllerEvent(event, pub::Controller::Message::HEARTBEAT))
        return false;
    CContentPlayerState* last = nullptr;
    for (std::vector<CContentPlayerState*>::const_iterator it = m_Players->begin();
         it != m_Players->end(); ++it)
    {
        CContentPlayerState* const player = *it;
        if (player->GetShipObject() == nullptr || player->GetSystemRecord()->GetSystemID() != m_SystemID)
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

// Retail: 0x06f718b0
CRmMachineGroup::CRmMachineGroup(IMessageRouter* inRouter)
    : CStateMachineGroup(inRouter)
{
}

// Retail: 0x06f71920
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

// Retail: 0x06f71bd0
void CRmMachineGroup::AddAndRecordStateMachine(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_StateMachines.insert(m_StateMachines.end(), 1, id);
}

// Retail: 0x06f71da0
void CRmMachineGroup::AddMachine(CStateMachineMessageHandler* machine)
{
    AddStateMachine(machine);
    unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
    m_Machines.insert(m_Machines.end(), 1, id);
}

// Retail: 0x06f71af0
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

// The events are stack SMEventData (Content's copy of the table 06fb7620).
// Retail: 0x06f71a30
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
