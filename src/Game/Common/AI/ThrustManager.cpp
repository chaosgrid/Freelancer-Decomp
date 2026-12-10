// ThrustManager, the AI's control of a ship's engines: throttle, axis
// throttle, cruise, engine and thruster switches, nudge and strafe.
//
// The class is declared in SystemManager.h.
//
// Retail: Common.dll, class ThrustManager.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Behavior.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/CmnMisc.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "AITargetList.h"
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>
#include "AISteerInternal.h"  // the free AI geometry functions

// The squared per-axis change below which SetAxisThrottle and the nudge commit leave the ship
// alone; the float just above 1e-6.
constexpr float THRUST_CHANGE_EPSILON = 1.00000011e-06f;

// The ThrustManager part of SystemManager's setup.
void ThrustManager::Init(SystemManager* owner)
{
    Owner = owner;
    MaxThrottle = 5.0f;
    AxisThrottle.x = 0.0f;
    AxisThrottle.y = 0.0f;
    AxisThrottle.z = 0.0f;
    CruiseEngaged = 0;
    CruiseUnobstructed = 1;
    EngineActive = 0;
    AutoLevel = 1;
    AutoAvoidance = 1;

    // A player ship gets no auto-avoidance.
    IObjRW* const target =
        owner->OwnerObject();
    if (target != nullptr && target->IsPlayer())
        AutoAvoidance = 0;
}

// A disengage always runs the body, an engage only while CruiseUnobstructed.
// Retail: 0x062e90a0
void ThrustManager::EngageCruise(bool engage)
{
    unsigned char const engageByte = engage ? 1 : 0;

    if (engageByte == 1 && CruiseUnobstructed == 0)
        return;

    // No Owner test, as in retail.
    SetEngineActive(true);

    // The owner ship is not null-tested, as in retail.
    bool cruiseActive = false;
    bool tradeLaneActive = false;  // never read
    (void)Owner->OwnerObject()->IsCruiseActive(cruiseActive, tradeLaneActive);

    unsigned char const activeByte = cruiseActive ? 1 : 0;
    if (activeByte == engageByte && CruiseEngaged == engageByte)
        return;

    ObjAffectOf(Owner->OwnerObject())->ToggleCruise(engageByte != 0, false, -1);

    CruiseEngaged = engageByte;
}

// Retail: 0x062e92d0
void ThrustManager::SetSteeringFallbackFlag(unsigned char value)
{
    AutoLevel = value;
}

// Called from UpdateCurrentBehaviorAutoAvoidance; writes AutoAvoidance and returns the
// argument.
// Retail: 0x06263bd0
bool ThrustManager::SetAutoAvoidance(bool on)
{
    AutoAvoidance = on ? 1 : 0;
    return on;
}

// No null tests anywhere, as in retail.
// Retail: 0x062e92e0
bool ThrustManager::CheckSteeringGate()
{
    if (Owner->Owner->GetCameraLevelStatus())
        return true;

    if (Owner->SelfTarget.Iface->IsPlayer())
    {
        int const behaviorIndex = Owner->Owner->GetCurrentBehaviorIndex();
        if (behaviorIndex == BEHAVIOR_FORMATION || behaviorIndex == BEHAVIOR_DOCK)
            return true;
    }

    return AutoLevel != 0;
}

// ============================================================================
// The throttle / nudge / engine / thruster setters. Each re-resolves the owner ship before
// every interface call, as retail does; none null-tests it beyond the entry gates noted.
// ============================================================================

// Retail: 0x062e91d0
void ThrustManager::SetEngineActive(bool active)
{
    if (Owner->OwnerObject() == nullptr)
        return;

    // A non-player whose cached byte already equals active returns.
    bool const player = Owner->SelfTarget.Iface->IsPlayer();
    if (!player && EngineActive == (unsigned char)active)
        return;

    unsigned short id = SUBOBJ_ID_NONE;
    Owner->OwnerObject()->FindEquipment(&id, 1, EQUIP_TYPE_ENGINE);

    if (id != SUBOBJ_ID_NONE)
    {
        EquipStatus status{};
        Owner->OwnerObject()->GetEquipmentStatus(status, id);
        unsigned char const statusByte = status.Flags;

        // Gate on the status byte just written (not the active argument): not
        // destroyed and the active bit differs from the request.
        if ((statusByte & EQUIP_STATUS_FLAG_DESTROYED) == 0 &&
            ((statusByte & EQUIP_STATUS_FLAG_ACTIVE) != 0) != active)
        {
            ObjAffectOf(Owner->OwnerObject())->ToggleItem(&id, active, -1);
        }
    }

    EngineActive = (unsigned char)active;
}

// Retail: 0x062e8c20
void ThrustManager::SetAxisThrottle(Vector const& wanted)
{
    if (Owner->OwnerObject() == nullptr)
        return;

    if (Owner->OwnerObject()->GetAxisThrottle(AxisThrottle) != 0)
        return;

    // The squares stay unrounded; greater or unordered counts as moved.
    double const deltaX = (double)wanted.x - AxisThrottle.x;
    double const deltaY = (double)wanted.y - AxisThrottle.y;
    double const deltaZ = (double)wanted.z - AxisThrottle.z;
    if (deltaX * deltaX <= THRUST_CHANGE_EPSILON && deltaY * deltaY <= THRUST_CHANGE_EPSILON &&
        deltaZ * deltaZ <= THRUST_CHANGE_EPSILON)
        return;

    ObjAffectOf(Owner->OwnerObject())->SetAxisThrottle(wanted);

    AxisThrottle = wanted;
}

// Retail: 0x062e9030
void ThrustManager::SetStrafeDir(StrafeDir dir)
{
    SetEngineActive(true);

    StrafeDir current = STRAFE_NONE;
    if (Owner->OwnerObject()->GetStrafeDir(current) != 0)
        return;
    if (current == dir)
        return;

    ObjAffectOf(Owner->OwnerObject())->SetStrafeDir(dir);
}

// Retail: 0x062e9120
void ThrustManager::SetThrustersActive(bool active)
{
    bool cruise = false;
    bool tradeLane = false;
    (void)Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);
    if (cruise && !tradeLane)
        return;

    if (active)
        SetEngineActive(true);

    bool thrusters = false;
    (void)Owner->OwnerObject()->AreThrustersActive(thrusters);
    if (thrusters == active)
        return;

    ObjAffectOf(Owner->OwnerObject())->ToggleThrusters(active, -1);
}

// Retail: 0x062e89a0
bool ThrustManager::SetThrottle(float throttle, int mode)
{
    if (Owner->OwnerObject() == nullptr)
        return false;

    // The original asks IsPlayer and discards the answer.
    (void)Owner->OwnerObject()->IsPlayer();

    float clamped = (throttle > MaxThrottle) ? MaxThrottle : throttle;
    int const effectiveMode = (CruiseUnobstructed == 0 && mode == THROTTLE_MODE_CRUISE) ? THROTTLE_MODE_ENGINE : mode;

    if (effectiveMode != THROTTLE_MODE_ENGINE && effectiveMode != THROTTLE_MODE_CRUISE)
        return true;

    if (effectiveMode == THROTTLE_MODE_CRUISE)
    {
        if (clamped > 1.2f) clamped = 1.2f;
        if (clamped < 0.0f) clamped = 0.0f;

        bool cruise = false;
        bool tradeLane = false;
        (void)Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);

        // Cruising outside a trade lane: the SetThrottle commit moves to the tail.
        bool const deferCommitToTail = (cruise && !tradeLane);
        if (!deferCommitToTail)
            ObjAffectOf(Owner->OwnerObject())->SetThrottle(clamped);

        if (clamped > 0.0f && CruiseUnobstructed != 0)
        {
            SetEngineActive(true);

            bool cruiseNow = false;
            bool tradeLaneNow = false;
            (void)Owner->OwnerObject()->IsCruiseActive(cruiseNow, tradeLaneNow);

            if (!(cruiseNow && CruiseEngaged == 1))
            {
                ObjAffectOf(Owner->OwnerObject())->ToggleCruise(true, false, -1);
                CruiseEngaged = 1;
            }
        }

        if (deferCommitToTail)
            ObjAffectOf(Owner->OwnerObject())->SetThrottle(clamped);
        return true;
    }

    // THROTTLE_MODE_ENGINE: clamped to [-1, 1].
    if (clamped < -1.0f) clamped = -1.0f;
    else if (clamped > 1.0f) clamped = 1.0f;

    SetEngineActive(true);

    bool cruise = false;
    bool tradeLane = false;
    (void)Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);

    if (!(!cruise && CruiseEngaged == 0))
    {
        ObjAffectOf(Owner->OwnerObject())->ToggleCruise(false, false, -1);
        CruiseEngaged = 0;
    }

    SetEngineActive(true);

    ObjAffectOf(Owner->OwnerObject())->SetThrottle(clamped);
    return true;
}

// Retail: 0x062e8ce0
void ThrustManager::SetNudgeDirection(Vector const& worldDir)
{
    SetEngineActive(true);

    // Normalised only when longer than 1 (unordered is kept).
    Vector local = worldDir;
    if ((double)local.y * local.y + (double)local.z * local.z + (double)local.x * local.x > 1.0)
    {
        Vector normalized;
        local = *VecNormalize3(&local, &normalized);
    }

    // local into ship space -- the nudge vector to apply.
    Transform const* const frame = Behavior_GetTransform(Owner->OwnerObject());
    Vector nudge;
    Acquire3DMathEngine()->TransposeTransform(nudge, frame->rotation, local);

    // A failed query returns without committing.
    Vector current;
    if (Owner->OwnerObject()->GetNudgeVec(current) != 0)
        return;

    // Commit when any squared axis difference exceeds THRUST_CHANGE_EPSILON; unordered commits.
    double const deltaX = (double)nudge.x - current.x;
    double const deltaY = (double)nudge.y - current.y;
    double const deltaZ = (double)nudge.z - current.z;
    if (!(deltaX * deltaX <= THRUST_CHANGE_EPSILON) || !(deltaY * deltaY <= THRUST_CHANGE_EPSILON) ||
        !(deltaZ * deltaZ <= THRUST_CHANGE_EPSILON))
    {
        ObjAffectOf(Owner->OwnerObject())->SetNudgeVec(nudge);
    }
}


// Constants local to this file.
namespace
{
    // Writable in the original, but only ever read (three times, all here).
    float const NUDGE_BLEND_SCALE = 1.5f;

    float const NUDGE_ALIGNMENT_THRESHOLD = 0.99f;
} // namespace

// Retail: 0x062e8e60
void ThrustManager::BlendNudgeDirection(Vector const& worldDir, float deltaTime)
{
    Vector working = worldDir;

    // No null test on the owner ship, as in retail.
    Vector nudgeLocal;
    Owner->OwnerObject()->GetNudgeVec(nudgeLocal);

    // The nudge into world space by the own ship's transform.
    Vector nudgeWorld;
    {
        Matrix const& orientation = Owner->SelfTarget.Iface->GetTransform().rotation;
        Acquire3DMathEngine()->TransformMatrix(nudgeWorld, orientation, nudgeLocal);
    }

    // A current nudge not aligned with the wanted direction (dot < 0.99f) is dropped.
    {
        Vector normWorking;
        Vector normNudge;
        VecNormalize3(&working, &normWorking);
        VecNormalize3(&nudgeWorld, &normNudge);
        if (ClampedDot3(normNudge, normWorking) < (double)NUDGE_ALIGNMENT_THRESHOLD)
            nudgeWorld = Vector{ 0.0f, 0.0f, 0.0f };
    }

    // Both lengths stay unrounded in retail's sum order; blend only when |working| > |nudgeWorld|.
    double const lenWorking = std::sqrt(((double)working.y * working.y +
                                         (double)working.x * working.x) +
                                        (double)working.z * working.z);
    double const lenNudge = std::sqrt(((double)nudgeWorld.y * nudgeWorld.y +
                                       (double)nudgeWorld.z * nudgeWorld.z) +
                                      (double)nudgeWorld.x * nudgeWorld.x);
    if (lenWorking > lenNudge)
    {
        // Roundings exactly where retail stores to float (they differ per axis).
        double const k = NUDGE_BLEND_SCALE;
        float const xScaled = (float)((k * working.x) * deltaTime);
        float const xTerm = (float)(xScaled * lenWorking);
        float const yTerm = (float)(((k * working.y) * deltaTime) * lenWorking);
        float const zScaled = (float)(k * working.z);
        double const zTerm = ((double)zScaled * deltaTime) * lenWorking;
        working.x = (float)((double)xTerm + nudgeWorld.x);
        working.y = (float)((double)nudgeWorld.y + yTerm);
        working.z = (float)((double)nudgeWorld.z + zTerm);
    }

    SetNudgeDirection(working);
}
