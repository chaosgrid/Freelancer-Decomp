// The FreeFlight behavior: a GotoBehavior with no real destination, flown along a steering axis
// and throttle that are set from outside.
//
// The class is declared in FreeFlightBehavior.h; only the constructor and a few slots
// differ from GotoBehavior. Obstacle avoidance follows ThrustManager's auto-avoidance flag.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#include "FreeFlightBehavior.h"
#include "Common/SystemManager.h"  // SystemManager::Thrust (ThrustManager::m_AutoAvoidance)

// FUN_062c6d10. m_Flag3fc is not written by retail; it is value-initialised here and OnEngage
// clears it before anything could read it.
CFreeFlightBehavior::CFreeFlightBehavior(int inTypeID)
    : CGotoBehavior(inTypeID)
    , m_Flag3fc(0)
{
    m_Flag2eb = 1;
}

// FUN_062c6df0 (scalar deleting FUN_062c6dd0): only the ~GotoBehavior chain.
CFreeFlightBehavior::~CFreeFlightBehavior()
{
}

// Slot 3, FUN_062c6ee0.
void CFreeFlightBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_CruiseRangePending = 1;
    m_Flag3fc = 0;
    m_Move.SetAngle38(3.14159274f);                             // 0x40490fdb
    m_ArrivalRange = 0.0f;
    m_Move.SetRange3c(0.0f);
    m_Move.SetField58(false);                                   // FUN_062d5a10
    m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                                       // FUN_062d88b0
    // The lock value is ThrustManager::m_AutoAvoidance, read through the ICF fold named
    // EquipDesc::get_temporary.
    SystemManager* const sys = m_SysMgr;
    SetAvoidanceAllowed(sys->Thrust.GetAutoAvoidance(), AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                   // FUN_062d21d0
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

// Slot 4, LAB_062c6fc0: jumps to Behavior's slot 4, bypassing GotoBehavior::OnDisengage.
void CFreeFlightBehavior::OnDisengage()
{
    CBehavior::OnDisengage();
}

// Slot 6, LAB_062d1730 (ICF-shared with CruiseBehavior's slot 6 and NullBehavior's slot 5).
EvaluateResult CFreeFlightBehavior::Evaluate(unsigned int context)
{
    (void)context;
    return EVAL_BLOCKED;
}

// Slot 10, LAB_062c6fd0 (argument unread; the op is not copied).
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

// Slot 15, LAB_062c7000.
void CFreeFlightBehavior::EngageEngine(bool on)
{
    m_UserEngineOn = on ? 1 : 0;
    m_UserCruise = 0;
}
