// The FreeFlight behavior: a GotoBehavior with no real destination, flown along a steering axis
// and throttle that are set from outside.
//
// The class is declared in common_freeflightbehavior.h; only the constructor and a few slots
// differ from GotoBehavior. Obstacle avoidance follows ThrustManager's auto-avoidance flag.
//
// Retail: Common.dll, class FreeFlightBehavior.

#include "AI/Behaviors/common_freeflightbehavior.h"
#include "common_systemmanager.h"  // SystemManager::Thrust (ThrustManager::bAutoAvoidance)

// FUN_062c6d10. Flag3fc is not written by retail; it is value-initialised here and OnEngage
// clears it before anything could read it.
FreeFlightBehavior::FreeFlightBehavior(int InTypeId)
    : GotoBehavior(InTypeId)
    , Flag3fc(0)
    , Pad3fd{}
{
    Flag2eb = 1;
}

// FUN_062c6df0 (scalar deleting FUN_062c6dd0): only the ~GotoBehavior chain.
FreeFlightBehavior::~FreeFlightBehavior()
{
}

// Slot 3, FUN_062c6ee0.
void FreeFlightBehavior::OnEngage()
{
    Behavior::OnEngage();
    StateFlags = static_cast<unsigned char>(StateFlags | kBehaviorFlagDirectiveAccepted);
    bCruiseRangePending = 1;
    Flag3fc = 0;
    Move.SetAngle38(3.14159274f);                             // 0x40490fdb
    ArrivalRange = 0.0f;
    Move.SetRange3c(0.0f);
    Move.SetField58(false);                                   // FUN_062d5a10
    Move.SetField44(kMoveStopFlyThrough);                                       // FUN_062d88b0
    // The lock value is ThrustManager::bAutoAvoidance, read through the ICF fold named
    // EquipDesc::get_temporary.
    SystemManager* const Sys = SysMgr;
    SetAvoidanceAllowed(Sys->Thrust.bAutoAvoidance, kAvoidanceObstacleNudge | kAvoidancePoint);                   // FUN_062d21d0
    GotoKind = kGotoKindPoint;
    bSteerAxisSet = 1;
    SteerAxis.x = 0.0f;
    SteerAxis.y = 0.0f;
    SteerAxis.z = 0.0f;
    OwnerContext->get_throttle(UserThrottle);
    OwnerContext->is_cruise_active(reinterpret_cast<bool&>(bUserCruise));
    // Unordered keeps the throttle.
    if (UserThrottle < 0.0f)
    {
        UserThrottle = 1.0f;
        bBrakeReverse = 1;
    }
    else
    {
        bBrakeReverse = 0;
    }
    Destination.x = 1000000.0f;
    Destination.y = 1000000.0f;
    Destination.z = 1000000.0f;
}

// Slot 4, LAB_062c6fc0: jumps to Behavior's slot 4, bypassing GotoBehavior::OnDisengage.
void FreeFlightBehavior::OnDisengage()
{
    Behavior::OnDisengage();
}

// Slot 6, LAB_062d1730 (ICF-shared with CruiseBehavior's slot 6 and NullBehavior's slot 5).
EvaluateResult FreeFlightBehavior::evaluate(unsigned int Context)
{
    (void)Context;
    return EvalBlocked;
}

// Slot 10, LAB_062c6fd0 (argument unread; the op is not copied).
bool FreeFlightBehavior::OnApplyDirective(void* DirectiveOp)
{
    (void)DirectiveOp;
    StateFlags = static_cast<unsigned char>((StateFlags & ~kBehaviorFlagDisengageRequested) | kBehaviorFlagDirectiveAccepted);
    SteerAxis.x = 0.0f;
    SteerAxis.y = 0.0f;
    SteerAxis.z = 0.0f;
    UserThrottle = 0.0f;
    bUserCruise = 0;
    return true;
}

// Slot 15, LAB_062c7000.
void FreeFlightBehavior::engage_engine(bool bOn)
{
    bUserEngineOn = bOn ? 1 : 0;
    bUserCruise = 0;
}
