// Behavior, the base class of the AI behaviors, and the Behavior_* helpers that ask the owner's
// thrust model about speed, throttle, turning and coasting.
//
// Also the two helpers the follower behaviors share, OwnerIsPlayer and ShipOrNull
// (common_behavior_internal.h). The class is declared in common_behavior.h.
//
// Retail: Common.dll, class Behavior.

#include "AI/common_behavior.h"
#include "AI/common_behavior_internal.h" // CmnBehavior:: -- the shared follower helpers defined here
#include "Common/AISteer.h" // GetIfacePositionOrZero, IsWithinInterceptRangeOfIface
#include "Common/SystemManager.h" // SystemManager -- BaseFollowerBehavior::m_SysMgr's real type
#include "Common/Object.h" // CObject::m_ObjectClass, CShip -- CmnBehavior::ShipOrNull
#include "Common/CmnMisc.h" // FastInvSqrt
#include "Common/Csys.h"  // Matrix, Transform, MatrixSetIdentity, Acquire3DMathEngine
#include "Common/IObjInspectImpl.h" // IObjInspect / IObjRW / ObjInspectOf / ObjRwFromWatchable
#include "X86Math/X86Math.h"      // CI3DMathEngine::TransformMatrix (+0x2c), Vector, Matrix
#include "Common/PathfindManager.h" // PathfindManager -- Behavior::OnDisengage / Behavior::SetAvoidanceAllowed

#include <cmath>
#include <cstdint>
#include <cstring>

// FUN_062e5b70. Null-guarded IObjInspect slot 0xd4 (get_projected_throttle) trampoline. See
// common_behavior.h.
float Behavior_GetProjectedThrottle(IObjInspect const* obj, float value, ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408

    return obj->GetProjectedThrottle(value, type);
}

// FUN_062d21c0. See common_behavior.h for the receiver. No null test, as retail: every call
// site has already called through the same pointer.
void CBehavior::ReleaseDirectiveTarget()
{
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
}

// FUN_062e5af0. Same shape as Behavior_GetProjectedThrottle, slot 0xd8 (get_speed).
float Behavior_GetSpeed(IObjInspect const* obj, float value, ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408

    return obj->GetSpeed(value, type);
}

// FUN_062e5950.
float Behavior_GetAngularDistanceTravelled(IObjInspect const* obj, float from, float to, float dt,
                                           float maxSpeed)
{
    if (obj == nullptr)
        return 0.0f;                                   // DAT_06399408
    // Written as `< || ==` so NaN goes on to the call, as retail's flag test does.
    if (maxSpeed < 0.0f || maxSpeed == 0.0f)
        return 0.0f;
    if (static_cast<double>(dt) < 0.001)
        dt = 0.0f;
    return obj->GetAngularDistanceTravelled(from, to, dt, maxSpeed);   // slot 0xec
}

// FUN_062e6010. No null test of its own, as retail: every caller pre-validates Iface.
float Behavior_GetIfaceMaxScalarAttribute(IObjInspect const* iface)
{
    // Slot 0x2c is get_physical_radius(float& Radius, Vector& Center).
    float radius = 1.0f;
    Vector center{ 0.0f, 0.0f, 0.0f };
    iface->GetPhysicalRadius(radius, center);

    float atmosphereRange = 0.0f;
    iface->GetAtmosphereRange(atmosphereRange);

    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// FUN_062e5850. See common_behavior.h.
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408

    // Only a strict less-than clamps (NaN is kept).
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;

    // No vtable call when both are exactly 0.0f.
    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    // Double 0.001 at DAT_0639c9f0.
    if ((double)fromSpeed < 0.001)
        fromSpeed = 0.0f;

    return obj->GetTimeToAccelerate(throttle, fromSpeed, toSpeed, type);
}

// FUN_062e58f0. See common_behavior.h.
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408

    // No vtable call when Time is strictly negative (NaN continues).
    if (time < 0.0f)
        return 0.0f;

    // Double 0.001 at DAT_0639c9f0.
    if ((double)fromSpeed < 0.001)
        fromSpeed = 0.0f;

    return obj->GetDistanceTravelled(throttle, fromSpeed, time, type);
}

// FUN_062e59b0. Retail inlines the slot calls of Behavior_GetSpeed / GetTimeToAccelerate / GetDistanceTravelled
// (their null tests and the 0/0 early-out drop away because the arguments are known);
// the clamps that remain are reproduced in retail's order.
float Behavior_QueryChainedRadiusEffect(IObjInspect const* obj, float radius, int selector)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408

    IObjInspect const* const inspect = obj;
    ThrustEquipType const type = (ThrustEquipType)selector;

    // Value stays on the FPU.
    double value = (double)inspect->GetSpeed(1.0f, type) - 1.0;           // slot 0xd8
    if (value < 0.0)
        value = 0.0;
    if (value < radius)
        return 0.0f;

    // The parameter itself snaps here.
    if ((double)radius < 0.001)
        radius = 0.0f;

    // GetTimeToAccelerate's clamps on the inlined arguments.
    float radiusCopy = radius;
    float falloff = (float)value;
    if (radiusCopy < 0.0f)
        radiusCopy = 0.0f;
    if (value < 0.0)
        falloff = 0.0f;
    if ((double)radiusCopy < 0.001)
        radiusCopy = 0.0f;

    float const radiusResult = inspect->GetTimeToAccelerate(1.0f, radiusCopy, falloff, type);
    return inspect->GetDistanceTravelled(1.0f, radius, radiusResult, type);
}

// FUN_062e5ab0. See common_behavior.h.
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408
    if (speed < 0.001f) // DAT_0639e6c8
        return 0.0f;

    // Throttle 0, 1000 s (DAT_063a0760); thrust type fixed to literal 1.
    return Behavior_GetDistanceTravelled(obj, 0.0f, speed, 1000.0f, THRUST_EQUIP_ENGINE);
}

// FUN_062e5bc0. Slot 0xdc (get_initial_speed_to_coast_distance). See common_behavior.h.
float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408
    if (value == 0.0f)
        return 0.0f;

    return obj->GetInitialSpeedToCoastDistance(value, true);
}

// FUN_062e5b20. See common_behavior.h.
float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed)
{
    if (obj == nullptr)
        return 0.0f; // DAT_06399408
    return obj->GetAngularSpeedXY(speed, maxSpeed);
}

// FUN_062e5b50, cdecl: IObjInspect::get_angular_speed_Z (slot 0xf4) or 0.0f for a null object.
float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetAngularSpeedZ(speed);
}

// FUN_062e5ba0, cdecl: IObjInspect::get_projected_axis_throttle_XY (slot 0xf8) or 0.0f.
float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value)
{
    if (obj == nullptr)
        return 0.0f;
    return obj->GetProjectedAxisThrottleXY(value);
}

// FUN_062e61f0: a `Node->vtbl[0xc](Node)` tail-thunk, no null test. Slot 0xc is
// get_transform(); slots 3 and 4 are COMDAT-folded onto one address, so the pointer this hands
// back is equally the object's orientation Matrix (common_iface.h).
Transform const* Behavior_GetTransform(IObjInspect const* node)
{
    return &node->GetTransform();
}

// ============================================================================
// Behavior -- the base class's own members (+0x04..+0x29, common_behavior.h).
// ============================================================================

// FUN_062d2020, the vptr store aside; stores in retail order. Retail leaves m_BehaviorMgr and
// bits 2..7 of StateFlags as operator new left them; the port zeroes them first.
CBehavior::CBehavior(int inTypeID)
    : m_BehaviorMgr(nullptr)
    , m_StateFlags(0)
{
    m_TypeID = inTypeID;
    m_OwnerID = 0;
    m_OwnerContext = nullptr;
    m_SysMgr = nullptr;
    m_ObjectDB = nullptr;
    m_DeltaTime = 0.0f;
    m_Disabled = 0;
    m_StateFlags = (unsigned char)(m_StateFlags & ~(BEHAVIOR_FLAG_DISENGAGE_REQUESTED | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED));
    m_Readiness = 2;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
}

// Vtable slot 2 (+0x08), 0x0629afd0.
void CBehavior::SetObjectDB(IObjDB* inObjectDB)
{
    m_ObjectDB = inObjectDB;
}

// Vtable slot 23 (+0x5c), LAB_062c2f50, shared by all 21 Behavior vtables. Called from
// IBehaviorManager::set_current_directive.
void CBehavior::CancelNotify()
{
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
}

// Vtable slot 3 (+0x0c), FUN_062d20d0.
void CBehavior::OnEngage()
{
    m_Readiness = 1;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_DeltaTime = 0.0f;
}

// Vtable slot 4 (+0x10), FUN_062d20f0. The manager pointer itself is not null-tested.
void CBehavior::OnDisengage()
{
    PathfindManager* const pathfind = m_BehaviorMgr->m_Pathfind;
    if (pathfind != nullptr)
        pathfind->m_AvoidExcludeID = 0;
    m_Disabled = 0;
}

// FUN_062d2090, RET 0xc. get_id is IObjInspect slot 0x20.
bool CBehavior::BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (owner == nullptr || sys == nullptr)
        return false;
    m_OwnerContext = owner;
    unsigned int const id = m_OwnerContext->GetID();
    m_SysMgr = sys;
    m_OwnerID = id;
    m_BehaviorMgr = manager;
    return true;
}

// Vtable slot 9 (+0x24).
int CBehavior::GetStatus()
{
    return m_UpdateResult;
}

// FUN_062d21d0: tail-jump to FUN_062dd3d0 (PathfindManager::SetAvoidanceAllowed); no null tests.
void CBehavior::SetAvoidanceAllowed(int value, int mask)
{
    m_BehaviorMgr->m_Pathfind->SetAvoidanceAllowed(value, (unsigned int)mask);
}

// ----------------------------------------------------------------------------
// Behavior vtable slot 16 (+0x40) -- FUN_062d2110.
//
// Queries is_cruise_active (slot 0x5c) on the object m_SysMgr->Watcher (+0x8) watches (its
// Watchable, -8 adjusted); does nothing while cruising outside a trade lane. Otherwise toggles
// ThrustManager (m_SysMgr+0x18) thrusters and sets throttle 1.0f, mode 2 in a trade lane,
// mode 0 otherwise.
//
// Retail dereferences m_SysMgr with no null test, and with a null list head it calls
// through a null receiver; both are reproduced as written.
//
// NAME CAVEAT: `SetAfterburner` is this slot's inherited positional name and was not
// re-derived. The body is a cruise/throttle-gate poke, not an afterburner write, so the name
// is worth re-checking against the pub::AI interface; renaming slot 16 touches
// IBehaviorManager and every subclass.
void CBehavior::SetAfterburner(bool on)
{
    CWatchable* const head = const_cast<CWatchable*>(m_SysMgr->m_Watcher.Target());
    bool cruise = false;
    bool tradeLane = false;
    (void)ObjRwFromWatchable(head)->IsCruiseActive(cruise, tradeLane);

    if (cruise && !tradeLane)
        return;

    ThrustManager* const thrust = &m_SysMgr->m_Thrust;

    if (!on)
    {
        thrust->SetThrustersActive(false);
        return;
    }

    thrust->SetThrustersActive(true);

    thrust->SetThrottle(1.0f, tradeLane ? THROTTLE_MODE_CRUISE : THROTTLE_MODE_ENGINE);
}

// ----------------------------------------------------------------------------
// Behavior vtable slot 17 (+0x44) -- FUN_062d21b0: a tail JMP to FUN_062e9030,
// ThrustManager::SetStrafeDir, on m_SysMgr+0x18. The argument is one dword.
void CBehavior::SlideStrafeBurst(StrafeDir dir)
{
    m_SysMgr->m_Thrust.SetStrafeDir(dir);
}

// ============================================================================
// Shared follower helpers (common_behavior_internal.h, namespace CmnBehavior). Neither is a
// retail function: both are inlined instruction sequences, on the SystemManager and on a
// CObject.
// ============================================================================

// Sys+0x1580 (m_SelfTarget.Iface, the owner) -> IObjInspect::is_player (slot 0xbc). Retail
// tests neither pointer (e.g. .text:062ecb23, 062cb76a).
bool CmnBehavior::OwnerIsPlayer(SystemManager* sys)
{
    return sys->m_SelfTarget.m_Iface->IsPlayer();
}

// The `(m_ObjectClass & CLASS_SHIP) == CLASS_SHIP` test (0x503 on [obj+0x4c]). Used at
// .text:062cb7bd and 062cb7e2 to reduce a cobject() result to "a ship, else null".
CShip const* CmnBehavior::ShipOrNull(CObject const* object)
{
    return ObjectCast<CShip>(object, CObject::CLASS_SHIP);
}
