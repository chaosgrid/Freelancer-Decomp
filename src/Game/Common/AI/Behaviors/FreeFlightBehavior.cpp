// The FreeFlight behavior: a GotoBehavior with no real destination, flown along a steering axis
// and throttle that are set from outside.
//
// The class is declared in FreeFlightBehavior.h; only the constructor and a few slots
// differ from GotoBehavior. Obstacle avoidance follows ThrustManager's auto-avoidance flag.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#include "FreeFlightBehavior.h"
#include "Common/SystemManager.h"

// The original leaves m_Flag3fc unset; here it starts at zero, and OnEngage clears it before
// anything could read it.
// Retail: 0x062c6d10
CFreeFlightBehavior::CFreeFlightBehavior(int inTypeID)
    : CGotoBehavior(inTypeID)
    , m_Flag3fc(0)
{
    m_Flag2eb = 1;
}

// Only the ~CGotoBehavior chain.
// Retail: 0x062c6df0
CFreeFlightBehavior::~CFreeFlightBehavior()
{
}

// Retail: 0x062c6ee0
void CFreeFlightBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_CruiseRangePending = 1;
    m_Flag3fc = 0;
    m_Move.SetMaxThrustBearing(3.14159274f);
    m_ArrivalRange = 0.0f;
    m_Move.SetArrivalRange(0.0f);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    // Avoidance follows ThrustManager::AutoAvoidance.
    SystemManager* const sys = m_SysMgr;
    SetAvoidanceAllowed(sys->Thrust.AutoAvoidance, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoKind = GOTO_KIND_POINT;
    m_SteerAxisSet = 1;
    m_SteerAxis.x = 0.0f;
    m_SteerAxis.y = 0.0f;
    m_SteerAxis.z = 0.0f;
    m_OwnerContext->GetThrottle(m_UserThrottle);
    m_OwnerContext->IsCruiseActive(reinterpret_cast<bool&>(m_UserCruise));
    // Unordered keeps the throttle.
    if (m_UserThrottle < 0.0f)
    {
        m_UserThrottle = 1.0f;
        m_BrakeReverse = 1;
    }
    else
    {
        m_BrakeReverse = 0;
    }
    m_Destination.x = 1000000.0f;
    m_Destination.y = 1000000.0f;
    m_Destination.z = 1000000.0f;
}

// Calls CBehavior::OnDisengage, bypassing CGotoBehavior::OnDisengage.
// Retail: 0x062c6fc0
void CFreeFlightBehavior::OnDisengage()
{
    CBehavior::OnDisengage();
}

// Retail: 0x062d1730
EvaluateResult CFreeFlightBehavior::Evaluate(unsigned int context)
{
    (void)context;
    return EVAL_BLOCKED;
}

// The argument is unread; the op is not copied.
// Retail: 0x062c6fd0
bool CFreeFlightBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxis.x = 0.0f;
    m_SteerAxis.y = 0.0f;
    m_SteerAxis.z = 0.0f;
    m_UserThrottle = 0.0f;
    m_UserCruise = 0;
    return true;
}

// Retail: 0x062c7000
void CFreeFlightBehavior::EngageEngine(bool on)
{
    m_UserEngineOn = on ? 1 : 0;
    m_UserCruise = 0;
}
