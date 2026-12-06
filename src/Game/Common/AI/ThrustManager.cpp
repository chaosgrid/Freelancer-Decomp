// ThrustManager, the AI's control of a ship's engines (SystemManager+0x18): throttle, axis
// throttle, cruise, engine and thruster switches, nudge and strafe.
//
// The class is declared in SystemManager.h.
//
// Retail: Common.dll, class ThrustManager.

#include "Common/SystemManager.h"
#include "Port/BitCast.h"  // BitCast
#include "Common/AISteer.h"   // SustainedThresholdTimer, RefreshWeaponFireControlConfig
#include "Behavior.h"  // Behavior_GetTransform (FUN_062e61f0)
#include "Common/Csys.h"      // Transform, Acquire3DMathEngine
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransposeTransform / TransformMatrix, Vector, Matrix
#include "Common/CmnMisc.h"      // SUBOBJ_ID_NONE
#include "Common/IObjInspectImpl.h"     // IBehaviorManager::Pathfind, IObjInspect, ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager::IsCruiseUnobstructed (FUN_062de160)
#include "AITargetList.h" // ClearAITargetVector, SystemManagerTimerTable::BuildAITargetList (ScanGunGroupTargets)
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"     // IObjDB::FindByID (SystemManagerTimerTable::AppendTimerListEntry)
#include "DACOM/DACOM.h"             // DACOM_API

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>
#include "AISteerInternal.h"  // the free AI geometry functions

// ============================================================================
// ThrustManager -- SystemManager+0x18. See SystemManager.h for the
// layout derivation.
// ============================================================================

// FUN_062e6490's ThrustManager initialiser block.
void InitThrustManager(ThrustManager* self, SystemManager* owner)
{
    self->m_Owner = owner;
    self->m_MaxThrottle = 5.0f;
    self->m_AxisThrottle.x = 0.0f;
    self->m_AxisThrottle.y = 0.0f;
    self->m_AxisThrottle.z = 0.0f;
    self->m_CruiseEngaged = 0;
    self->m_CruiseUnobstructed = 1;
    self->m_EngineActive = 0;
    self->m_AutoLevel = 1;
    self->m_AutoAvoidance = 1;

    // A player ship gets no auto-avoidance.
    IObjRW* const target =
        owner->OwnerObject();
    if (target != nullptr && target->IsPlayer())
        self->m_AutoAvoidance = 0;
}

// ThrustManager::engage_cruise, .text:062e90a0 (`?engage_cruise@ThrustManager@@QAEX_N@Z`).
// A disengage always runs the body, an engage only while m_CruiseUnobstructed. Retail passes
// its own argument slot as is_cruise_active's first out-param (harmless: the argument was
// already copied to EBX); an explicit local here.
void ThrustManager::EngageCruise(bool engage)
{
    unsigned char const engageByte = engage ? 1 : 0;

    if (engageByte == 1 && m_CruiseUnobstructed == 0)
        return;

    // FUN_062e91d0. No Owner test, as in retail.
    SetEngineActive(true);

    // The owner ship is not null-tested, as in retail.
    bool cruiseActive = false;
    bool tradeLaneActive = false;  // retail's `local_1` scratch byte, never read again
    (void)m_Owner->OwnerObject()->IsCruiseActive(cruiseActive, tradeLaneActive);

    unsigned char const activeByte = cruiseActive ? 1 : 0;
    if (activeByte == engageByte && m_CruiseEngaged == engageByte)
        return;

    ObjAffectOf(m_Owner->OwnerObject())->ToggleCruise(engageByte != 0, false, -1);

    m_CruiseEngaged = engageByte;
}

// FUN_062e92d0
void ThrustManager::SetSteeringFallbackFlag(unsigned char value)
{
    m_AutoLevel = value;
}

// 0x06263bd0, an ICF fold shared by CNudgeEngine::Activate and three unrelated setters; on a
// ThrustManager receiver (from update_current_behavior_auto_avoidance) it writes
// m_AutoAvoidance and returns the argument.
bool ThrustManager::SetAutoAvoidance(bool on)
{
    m_AutoAvoidance = on ? 1 : 0;
    return on;
}

// FUN_062e92e0. No null tests anywhere, as in retail.
bool ThrustManager::CheckSteeringGate()
{
    if (m_Owner->m_Owner->GetCameraLevelStatus())
        return true;

    if (m_Owner->m_SelfTarget.m_Iface->IsPlayer())
    {
        int const behaviorIndex = m_Owner->m_Owner->GetCurrentBehaviorIndex();
        if (behaviorIndex == BEHAVIOR_FORMATION || behaviorIndex == BEHAVIOR_DOCK)
            return true;
    }

    return m_AutoLevel != 0;
}

// ============================================================================
// The throttle / nudge / engine / thruster setters. Each re-resolves the owner ship before
// every interface call, as retail does; none null-tests it beyond the entry gates noted.
// ============================================================================

// FUN_062e91d0, RET 4.
void ThrustManager::SetEngineActive(bool active)
{
    if (m_Owner->OwnerObject() == nullptr)
        return;

    // A non-player whose cached byte already equals bActive returns.
    bool const player = m_Owner->m_SelfTarget.m_Iface->IsPlayer();
    if (!player && m_EngineActive == (unsigned char)active)
        return;

    // SUBOBJ_ID_NONE is .rdata:063a4aa4.
    unsigned short id = SUBOBJ_ID_NONE;
    m_Owner->OwnerObject()->FindEquipment(&id, 1, EQUIP_TYPE_ENGINE);

    if (id != SUBOBJ_ID_NONE)
    {
        EquipStatus status{};
        m_Owner->OwnerObject()->GetEquipmentStatus(status, id);
        unsigned char const statusByte = status.flags;

        // Gate on the status byte just written (not the bActive argument): not
        // destroyed and the active bit differs from the request.
        if ((statusByte & EQUIP_STATUS_FLAG_DESTROYED) == 0 &&
            ((statusByte & EQUIP_STATUS_FLAG_ACTIVE) != 0) != active)
        {
            ObjAffectOf(m_Owner->OwnerObject())->ToggleItem(&id, active, -1);
        }
    }

    m_EngineActive = (unsigned char)active;
}

// FUN_062e8c20, RET 4.
void ThrustManager::SetAxisThrottle(Vector const& wanted)
{
    if (m_Owner->OwnerObject() == nullptr)
        return;

    if (m_Owner->OwnerObject()->GetAxisThrottle(m_AxisThrottle) != 0)
        return;

    // Epsilon = DAT_063a07e4 raw bits (~1.049e-6f).
    float const epsilon = BitCast<float>(0x358637BEu);

    // The squares stay unrounded; greater or unordered counts as moved.
    double const deltaX = (double)wanted.x - m_AxisThrottle.x;
    double const deltaY = (double)wanted.y - m_AxisThrottle.y;
    double const deltaZ = (double)wanted.z - m_AxisThrottle.z;
    if (deltaX * deltaX <= epsilon && deltaY * deltaY <= epsilon && deltaZ * deltaZ <= epsilon)
        return;

    ObjAffectOf(m_Owner->OwnerObject())->SetAxisThrottle(wanted);

    m_AxisThrottle = wanted;
}

// FUN_062e9030, RET 4.
void ThrustManager::SetStrafeDir(StrafeDir dir)
{
    SetEngineActive(true);

    StrafeDir current = STRAFE_NONE;
    if (m_Owner->OwnerObject()->GetStrafeDir(current) != 0)
        return;
    if (current == dir)
        return;

    ObjAffectOf(m_Owner->OwnerObject())->SetStrafeDir(dir);
}

// FUN_062e9120, RET 4.
void ThrustManager::SetThrustersActive(bool active)
{
    bool cruise = false;
    bool tradeLane = false;
    (void)m_Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);
    if (cruise && !tradeLane)
        return;

    if (active)
        SetEngineActive(true);

    bool thrusters = false;
    (void)m_Owner->OwnerObject()->AreThrustersActive(thrusters);
    if (thrusters == active)
        return;

    ObjAffectOf(m_Owner->OwnerObject())->ToggleThrusters(active, -1);
}

// FUN_062e89a0, RET 8.
bool ThrustManager::SetThrottle(float throttle, int mode)
{
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    // Retail asks is_player and discards the answer.
    (void)m_Owner->OwnerObject()->IsPlayer();

    float clamped = (throttle > m_MaxThrottle) ? m_MaxThrottle : throttle;
    int const effectiveMode = (m_CruiseUnobstructed == 0 && mode == THROTTLE_MODE_CRUISE) ? THROTTLE_MODE_ENGINE : mode;

    if (effectiveMode != THROTTLE_MODE_ENGINE && effectiveMode != THROTTLE_MODE_CRUISE)
        return true;

    if (effectiveMode == THROTTLE_MODE_CRUISE)
    {
        // DAT_063a07a0 / DAT_06399408.
        if (clamped > 1.2f) clamped = 1.2f;
        if (clamped < 0.0f) clamped = 0.0f;

        bool cruise = false;
        bool tradeLane = false;
        (void)m_Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);

        // Cruising outside a trade lane: the set_throttle commit moves to the tail.
        bool const deferCommitToTail = (cruise && !tradeLane);
        if (!deferCommitToTail)
            ObjAffectOf(m_Owner->OwnerObject())->SetThrottle(clamped);

        if (clamped > 0.0f && m_CruiseUnobstructed != 0)
        {
            SetEngineActive(true);

            bool cruiseNow = false;
            bool tradeLaneNow = false;
            (void)m_Owner->OwnerObject()->IsCruiseActive(cruiseNow, tradeLaneNow);

            if (!(cruiseNow && m_CruiseEngaged == 1))
            {
                ObjAffectOf(m_Owner->OwnerObject())->ToggleCruise(true, false, -1);
                m_CruiseEngaged = 1;
            }
        }

        if (deferCommitToTail)
            ObjAffectOf(m_Owner->OwnerObject())->SetThrottle(clamped);
        return true;
    }

    // Mode 0: DAT_063a03f0 / DAT_06399410.
    if (clamped < -1.0f) clamped = -1.0f;
    else if (clamped > 1.0f) clamped = 1.0f;

    SetEngineActive(true);

    bool cruise = false;
    bool tradeLane = false;
    (void)m_Owner->OwnerObject()->IsCruiseActive(cruise, tradeLane);

    if (!(!cruise && m_CruiseEngaged == 0))
    {
        ObjAffectOf(m_Owner->OwnerObject())->ToggleCruise(false, false, -1);
        m_CruiseEngaged = 0;
    }

    SetEngineActive(true);

    ObjAffectOf(m_Owner->OwnerObject())->SetThrottle(clamped);
    return true;
}

// FUN_062e8ce0, RET 4.
void ThrustManager::SetNudgeDirection(Vector const& worldDir)
{
    SetEngineActive(true);

    // Normalised (FUN_062e1680) only when longer than 1 (unordered is kept).
    Vector local = worldDir;
    if ((double)local.y * local.y + (double)local.z * local.z + (double)local.x * local.x > 1.0)
    {
        Vector normalized;
        local = *VecNormalize3(&local, &normalized);
    }

    // Local into ship space (FUN_062e61f0 for the frame; DAT_063fca58 is this function's
    // engine cache) -- the nudge vector to apply.
    Transform const* const frame = Behavior_GetTransform(m_Owner->OwnerObject());
    Vector nudge;
    Acquire3DMathEngine()->TransposeTransform(nudge, frame->rotation, local);

    // A failed query returns without committing.
    Vector current;
    if (m_Owner->OwnerObject()->GetNudgeVec(current) != 0)
        return;

    // Commit when any axis differs by more than 1e-6f (DAT_063a07e4) squared; unordered
    // commits.
    double const deltaX = (double)nudge.x - current.x;
    double const deltaY = (double)nudge.y - current.y;
    double const deltaZ = (double)nudge.z - current.z;
    float const epsilon = 1.0000001111620804e-06f;                  // 0x358637be
    if (!(deltaX * deltaX <= epsilon) || !(deltaY * deltaY <= epsilon) || !(deltaZ * deltaZ <= epsilon))
    {
        ObjAffectOf(m_Owner->OwnerObject())->SetNudgeVec(nudge);
    }
}

// FUN_062e8e60.

// Constants local to this file.
namespace
{
    // .data:063ec6ac: in .data, but only ever read (three times, all here) -- a fixed tuning
    // constant.
    float const NUDGE_BLEND_SCALE = 1.5f;

    // .rdata:0639e6cc
    float const NUDGE_ALIGNMENT_THRESHOLD = 0.99f;
} // namespace

void ThrustManager::BlendNudgeDirection(Vector const& worldDir, float deltaTime)
{
    Vector working = worldDir;

    // No null test on the owner ship, as in retail.
    Vector nudgeLocal;
    m_Owner->OwnerObject()->GetNudgeVec(nudgeLocal);

    // The nudge into world space by the own ship's transform (DAT_063fca58 engine cache).
    Vector nudgeWorld;
    {
        Matrix const& orientation = m_Owner->m_SelfTarget.m_Iface->GetTransform().rotation;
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

    // Both lengths stay unrounded in retail's sum order; blend only when |Working| > |Nudge|.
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
