// The InstantTradeLane behavior: the state machine that puts an NPC ship into a trade lane at
// its entrance ring and takes it out at the exit ring.
//
// The class is declared in InstantTradeLaneBehavior.h; it calls go_tradelane and
// request_exit_tradelane on the ship.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#include "InstantTradeLaneBehavior.h"
#include "Common/Object.h"  // CObject::m_ObjectClass
#include "Common/SystemManager.h"  // SystemManager::Thrust -- TurnOff

// FUN_062cee50. Behavior's ctor FUN_062d2020 runs first. Deviation: retail then installs the
// two vtables and writes nothing else; the port zero-initialises every field.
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

// Scalar deleting FUN_062c7090 (ICF-shared) only chains to ~Behavior; this class owns no
// watchers.
CInstantTradeLaneBehavior::~CInstantTradeLaneBehavior()
{
}

// Slot 1, LAB_062cee70. The fields are cleared only when BindContext (FUN_062d2090) succeeds.
bool CInstantTradeLaneBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    bool const installed = BindContext(param1, param2, param3);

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

// Slot 3, FUN_062cef10.
void CInstantTradeLaneBehavior::TurnOff()
{
    if (m_OwnerContext == nullptr)
        return;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                                    // FUN_062d21d0
    m_LaneState = ITL_STATE_START;
    CBehavior::OnEngage();
    m_SysMgr->m_Thrust.EngageCruise(false);
}

// Slot 4, FUN_062cef40.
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

        // Retail calls CShip::request_exit_tradelane on both paths, i.e. with a null `this`
        // whenever cobject() is null or fails the class test (a fault, 062cef87); the port
        // calls it only for a ship, as OnDisengage of the base follower does (062cb627).
        if (ship != nullptr)
            ship->RequestExitTradelane();
    }

    CBehavior::OnDisengage();
    m_EntranceRing = nullptr;
    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
}

// Slot 5, LAB_062ceeb0.
int CInstantTradeLaneBehavior::UpdateMode()
{
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    if (m_OwnerContext != nullptr)
    {
        if (m_InTradeLane != 0)
            mode = BEHAVIOR_READINESS_WEIGHTED;

        if (m_EntranceRing != nullptr)
        {
            // Retail tests only the sign bit of the out-parameter's low byte (`TEST AL,AL;
            // JNS`); get_type's return value is discarded.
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

// Slot 7, LAB_062cefb0: a 7-way switch on m_LaneState.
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

    // States above 6 join case 1. The vtable calls below are on m_OwnerContext (ECX is never
    // reloaded after the guard), not on this object.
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
        // IObjAffect slot 25 on m_OwnerContext+4.
        int const affectResult = m_OwnerContext->GoTradelane(m_EntranceRing, m_ExitRing, true, m_LaneSpeed);

        // Zero is success; the failure path still returns 1.
        if (affectResult != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            m_LaneState = ITL_STATE_FAILED;
            return BEHAVIOR_UPDATE_RUNNING;
        }

        // FUN_062d4520 with Extra 0 and Duration 0.0f: m_OwnerContext's formation followers get
        // notification 0 at once. No null test on the manager.
        m_BehaviorMgr->QueueNotification(m_OwnerContext, FORMATION_NOTIFY_UPDATE_FORMATION, 0.0f);

        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        m_InTradeLane = 1;
        m_LaneState = ITL_STATE_IN_LANE;
        return BEHAVIOR_UPDATE_BUSY;
    }

    case ITL_STATE_LEFT_LANE:
    case ITL_STATE_FAILED:
    {
        // Retail picks the constant at the case label, before the virtual OnDisengage call,
        // so it must not be re-derived from m_LaneState afterwards.
        pub::AI::DirectiveResult const directiveResult = (m_LaneState == ITL_STATE_FAILED)
                                                             ? pub::AI::DIRECTIVE_RESULT_FAILED
                                                             : pub::AI::DIRECTIVE_RESULT_COMPLETED;

        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        OnDisengage();
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_INSTANT_TRADE_LANE, directiveResult);    // FUN_062d29a0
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

// Slot 10, LAB_062cf0f0. Both lookups (FUN_062e74a0) go through the m_SysMgr (+0x24), not
// the manager at +0x20.
bool CInstantTradeLaneBehavior::AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op)
{
    m_StateFlags &= ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED;

    SystemManagerTimerTable const* const lookupThis = &m_SysMgr->m_Timers;

    m_EntranceRing = lookupThis->FindVerifiedObject(&op->m_TradeLaneID);
    m_ExitRing = lookupThis->FindVerifiedObject(reinterpret_cast<unsigned const*>(&op->m_ExitRingID));

    m_LaneSpeed = *reinterpret_cast<float const*>(&op->m_LaneSpeed);   // float bits

    if (m_EntranceRing != nullptr)
        m_StateFlags |= BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;
    else
        m_StateFlags &= ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;

    return m_EntranceRing != nullptr;
}

// Slot 22, LAB_062cf1d0. Proceeds only for Tag 4 with a zero first payload byte.
void CInstantTradeLaneBehavior::HandleTargetEvent(BehaviorManagerEvent const* event)
{
    if (event->type != BehaviorManagerEvent::EVENT_TRADELANE ||
        static_cast<BehaviorTradelaneEvent const*>(event->data)->enteringLane != 0)                         // no null test
        return;

    if (m_OwnerContext->GetID() != static_cast<BehaviorTradelaneEvent const*>(event->data)->shipID)
        return;

    // Set regardless of m_EntranceRing; its null test gates only the cancel below.
    m_LaneState = ITL_STATE_LEFT_LANE;

    if (m_EntranceRing == nullptr)
        return;

    // Retail uses its own incoming parameter slot as the id scratch.
    unsigned savedID = m_EntranceRing->GetID();
    (void)m_OwnerContext->RequestCancel(REQUEST_EVENT_TRADELANE, &savedID, 0);
}

// IObjAffect::RequestCB override, the secondary vtable's single slot (LAB_062cf150); retail
// recovers the outer object from the adjusted `this`.
bool CInstantTradeLaneBehavior::OnResult(int /*Param1*/, int /*Param2*/, int param3)
{
    m_Flag55 = 0;

    if (param3 != -1)
    {
        m_LaneRequestActive = 1;
        m_LaneState = ITL_STATE_ENTER;
        return false;
    }

    m_LaneState = ITL_STATE_FAILED;

    // Retail also re-tests m_Flag55 here, which is dead since it was just zeroed; only m_LaneRequestActive
    // gates the block.
    if (m_LaneRequestActive != 0)
    {
        // Same (2, &SavedId, 0) shape as HandleTargetEvent; both calls unguarded in retail.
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
