// The InstantTradeLane behavior: the state machine that puts an NPC ship into a trade lane at
// its entrance ring and takes it out at the exit ring.
//
// The class is declared in InstantTradeLaneBehavior.h; it calls GoTradelane on the owner and
// RequestExitTradelane on the ship.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#include "InstantTradeLaneBehavior.h"
#include "Common/Object.h"
#include "Common/SystemManager.h"

// The original leaves the fields unset; here they start at zero.
// Retail: 0x062cee50
CInstantTradeLaneBehavior::CInstantTradeLaneBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_LaneState(ITL_STATE_START)
    , m_EntranceRing(nullptr)
    , m_ExitRing(nullptr)
    , m_LaneStart()
    , m_LaneEnd()
    , m_InTradeLane(0)
    , m_Flag55(0)
    , m_LaneRequestActive(0)
    , m_LaneSpeed(0)
{
}

// Only chains to ~CBehavior; this class owns no watchers.
CInstantTradeLaneBehavior::~CInstantTradeLaneBehavior()
{
}

// The fields are cleared only when BindContext succeeds.
// Retail: 0x062cee70
bool CInstantTradeLaneBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const installed = BindContext(owner, manager, sys);

    if (!installed)
        return installed;

    m_Flag55 = 0;
    m_LaneRequestActive = 0;
    m_InTradeLane = 0;
    m_EntranceRing = nullptr;
    m_ExitRing = nullptr;
    m_LaneSpeed = 0;

    return installed;
}

// Retail: 0x062cef10
void CInstantTradeLaneBehavior::TurnOff()
{
    if (m_OwnerContext == nullptr)
        return;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_LaneState = ITL_STATE_START;
    CBehavior::OnEngage();
    m_SysMgr->Thrust.EngageCruise(false);
}

// Retail: 0x062cef40
void CInstantTradeLaneBehavior::RequestExitTradeLane()
{
    // The null test gates the whole body, tail included.
    if (m_OwnerContext == nullptr)
        return;

    bool const wasStatusSet = (m_InTradeLane != 0);
    m_Flag55 = 0;
    m_LaneRequestActive = 0;
    m_StateFlags |= BEHAVIOR_FLAG_DISENGAGE_REQUESTED;

    if (wasStatusSet)
    {
        m_InTradeLane = 0;

        CObject const* const obj = m_OwnerContext->Cobject();

        CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

        // The original calls CShip::RequestExitTradelane even when the owner is no ship, with a
        // null `this`; here it is called only for a ship, as
        // CBaseFollowerBehavior::OnDisengage does.
        if (ship != nullptr)
            ship->RequestExitTradelane();
    }

    CBehavior::OnDisengage();
    m_EntranceRing = nullptr;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
}

// Retail: 0x062ceeb0
int CInstantTradeLaneBehavior::UpdateMode()
{
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    if (m_OwnerContext != nullptr)
    {
        if (m_InTradeLane != 0)
            mode = BEHAVIOR_READINESS_WEIGHTED;

        if (m_EntranceRing != nullptr)
        {
            // The type is tested through the out-parameter; GetType's return value is
            // discarded.
            unsigned subObjectType = 0;
            m_EntranceRing->GetType(subObjectType);
            if ((subObjectType & OBJ_TRADELANE_RING) != 0)
                mode = BEHAVIOR_READINESS_WEIGHTED;
        }
    }

    if (m_Disabled != 0)
        mode = BEHAVIOR_READINESS_DISABLED;

    m_Readiness = mode;
    return mode;
}

// A 7-way switch on m_LaneState.
// Retail: 0x062cefb0
int CInstantTradeLaneBehavior::Update()
{
    // The exit-tradelane bit is already set.
    if (m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return m_UpdateResult;
    }

    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    // States above ITL_STATE_FAILED run like state 1.
    switch (m_LaneState)
    {
    case ITL_STATE_START:
    {
        if (m_ExitRing == nullptr)
        {
            IObjInspect const* outLane = nullptr;
            int const laneResult = m_OwnerContext->GetLaneStart(
                m_EntranceRing, outLane, m_LaneStart, m_LaneEnd);

            // Zero is success.
            if (laneResult != 0)
            {
                m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                return BEHAVIOR_UPDATE_ABORTED;
            }
            m_ExitRing = outLane;
        }

        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        m_LaneState = ITL_STATE_ENTER;
        m_LaneRequestActive = 1;
        m_Flag55 = 0;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    case ITL_STATE_ENTER:
    {
        int const affectResult = m_OwnerContext->GoTradelane(m_EntranceRing, m_ExitRing, true, m_LaneSpeed);

        // Zero is success; the failure path still returns BEHAVIOR_UPDATE_RUNNING.
        if (affectResult != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            m_LaneState = ITL_STATE_FAILED;
            return BEHAVIOR_UPDATE_RUNNING;
        }

        // With a zero delay the owner's formation followers get the notification at once. No
        // null test on the manager.
        m_BehaviorMgr->QueueNotification(m_OwnerContext, FORMATION_NOTIFY_UPDATE_FORMATION, 0.0f);

        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        m_InTradeLane = 1;
        m_LaneState = ITL_STATE_IN_LANE;
        return BEHAVIOR_UPDATE_BUSY;
    }

    case ITL_STATE_LEFT_LANE:
    case ITL_STATE_FAILED:
    {
        // The result is picked before the virtual OnDisengage call and is not re-derived from
        // m_LaneState afterwards.
        pub::AI::DirectiveResult const directiveResult = (m_LaneState == ITL_STATE_FAILED)
                                                             ? pub::AI::DIRECTIVE_RESULT_FAILED
                                                             : pub::AI::DIRECTIVE_RESULT_COMPLETED;

        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        OnDisengage();
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_INSTANT_TRADE_LANE, directiveResult);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    case 1:
    case 2:
    case ITL_STATE_IN_LANE:
    default:
        // Still running.
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }
}

// Both lookups go through m_SysMgr's timer table.
// Retail: 0x062cf0f0
bool CInstantTradeLaneBehavior::AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op)
{
    m_StateFlags &= ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED;

    SystemManagerTimerTable const* const lookupThis = &m_SysMgr->Timers;

    m_EntranceRing = lookupThis->FindVerifiedObject(&op->TradeLaneID);
    m_ExitRing = lookupThis->FindVerifiedObject(reinterpret_cast<unsigned const*>(&op->ExitRingID));

    m_LaneSpeed = *reinterpret_cast<float const*>(&op->LaneSpeed);   // float bits

    if (m_EntranceRing != nullptr)
        m_StateFlags |= BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;
    else
        m_StateFlags &= ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;

    return m_EntranceRing != nullptr;
}

// Acts only on an EVENT_TRADELANE event whose EnteringLane is zero (the ship left a lane).
// Retail: 0x062cf1d0
void CInstantTradeLaneBehavior::HandleTargetEvent(BehaviorManagerEvent const* event)
{
    if (event->EventType != BehaviorManagerEvent::EVENT_TRADELANE ||
        static_cast<BehaviorTradelaneEvent const*>(event->Data)->EnteringLane != 0)                         // no null test
        return;

    if (m_OwnerContext->GetID() != static_cast<BehaviorTradelaneEvent const*>(event->Data)->ShipID)
        return;

    // Set regardless of m_EntranceRing; its null test gates only the cancel below.
    m_LaneState = ITL_STATE_LEFT_LANE;

    if (m_EntranceRing == nullptr)
        return;

    unsigned savedID = m_EntranceRing->GetID();
    (void)m_OwnerContext->RequestCancel(REQUEST_EVENT_TRADELANE, &savedID, 0);
}

// IObjAffect::CRequestCB override: the answer to the lane request.
// Retail: 0x062cf150
bool CInstantTradeLaneBehavior::OnResult(int /*requestType*/, int /*response*/, int arg3)
{
    m_Flag55 = 0;

    if (arg3 != -1)
    {
        m_LaneRequestActive = 1;
        m_LaneState = ITL_STATE_ENTER;
        return false;
    }

    m_LaneState = ITL_STATE_FAILED;

    // The original also tests m_Flag55 here, which is always zero at this point; only
    // m_LaneRequestActive gates the block.
    if (m_LaneRequestActive != 0)
    {
        // The same cancel as in HandleTargetEvent; no null test on m_EntranceRing, as in the
        // original.
        unsigned savedID = m_EntranceRing->GetID();
        (void)m_OwnerContext->RequestCancel(REQUEST_EVENT_TRADELANE, &savedID, 0);

        m_Flag55 = 0;
        m_LaneRequestActive = 0;
    }

    if (m_InTradeLane != 0)
    {
        m_InTradeLane = 0;
        m_LaneState = ITL_STATE_FAILED;
    }

    return false;
}
