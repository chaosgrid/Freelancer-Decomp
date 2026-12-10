// The steering equipment classes: CPhysControllerEquip (the base) and the physics controllers
// CSteering, CNudgeEngine and CStrafeEngine.
//
// Each one holds a ship's axis throttle, nudge vector or strafe direction and applies it in
// its do_simulation_controller callback. The classes are declared in Steering.h; shared
// helpers are in EquipInternal.h (namespace CmnCequip).
//
// Retail: Common.dll, Common\CStrafeEngine.cpp (class CStrafeEngine).

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// ============================================================
// CPhysControllerEquip — base equipment physics controller
// ============================================================

// Retail: 0x06286e40
CPhysControllerEquip::CPhysControllerEquip()
    : m_ControllerEnabled(false)
{
}

// Retail: 0x06286e70
CPhysControllerEquip::CPhysControllerEquip(CPhysControllerEquip const& other)
    : PhySys::CController(other)
    , m_ControllerEnabled(other.m_ControllerEnabled)
{
}

// A direct DisableController call when the controller is registered, then ~CController.
// Retail: 0x06287870
CPhysControllerEquip::~CPhysControllerEquip()
{
    if (m_ControllerEnabled)
    {
        DisableController();
    }
}

// Retail: 0x06280ad0
CPhysControllerEquip& CPhysControllerEquip::operator=(CPhysControllerEquip const& other)
{
    // No self test.
    PhySys::CController::operator=(other);
    m_ControllerEnabled = other.m_ControllerEnabled;
    return *this;
}

// Retail: 0x0629b090
bool CPhysControllerEquip::ControlObject(CObject* object)
{
    if (!m_ControllerEnabled)
    {
        m_ControllerEnabled = true;
        PhySys::CController::Register(this, object);
        Wakeup();
    }
    return m_ControllerEnabled;
}

// Retail: 0x0629b0c0
bool CPhysControllerEquip::DisableController()
{
    if (m_ControllerEnabled)
    {
        m_ControllerEnabled = false;
        PhySys::CController::UnRegister(this);
    }
    return m_ControllerEnabled;
}

// Retail: 0x06286e60
bool CPhysControllerEquip::IsControllerEnabled() const
{
    return m_ControllerEnabled;
}

// ============================================================
// CSteering — ship steering controller
// ============================================================

float const CSteering::AXIS_CHANGE_THRESHOLD = 1e-6f;

// Retail: 0x062bb5e0
CSteering::CSteering()
    : m_OwnerShip(nullptr)
    , m_Active(false)
{
    m_AxisThrottle.x = 0.0f;
    m_AxisThrottle.y = 0.0f;
    m_AxisThrottle.z = 0.0f;
}

// Retail: 0x06287810
CSteering::CSteering(CSteering const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_Active(other.m_Active)
    , m_AxisThrottle(other.m_AxisThrottle)
{
}

// Retail: 0x06287870
CSteering::~CSteering()
{
}

// Retail: 0x06287950
CSteering& CSteering::operator=(CSteering const& other)
{
    // No self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_Active = other.m_Active;
    m_AxisThrottle = other.m_AxisThrottle;
    return *this;
}

// Retail: 0x062ad330
bool CSteering::EnableController()
{
    // An unconditional virtual ControlObject(m_OwnerShip), with no guard; ControlObject is the
    // idempotency check.
    return ControlObject(m_OwnerShip);
}

bool CSteering::Activate(bool on)
{
    m_Active = on;
    return m_Active;
}

// Retail: 0x062877f0
bool CSteering::IsActive() const
{
    // The virtual IsControllerEnabled, then m_Active.
    return IsControllerEnabled() && m_Active;
}

// Retail: 0x062bb610
double CSteering::GetAxisSteeringTorque(unsigned axis, float factor) const
{
    // m_OwnerShip and its archetype are dereferenced without a test; any other axis returns the
    // local 0.0f times factor. The product stays unrounded (x87).
    float const zero = 0.0f;
    if (!IsControllerEnabled() || !m_Active)
        return zero;
    Archetype::CShipArchetype const* shipArch = m_OwnerShip->Shiparch();
    if (axis == 0)
        return (double)shipArch->SteeringTorqueX * factor;
    if (axis == 1)
        return (double)shipArch->SteeringTorqueY * factor;
    if (axis == 2)
        return (double)shipArch->SteeringTorqueZ * factor;
    return (double)zero * factor;
}

Vector const& CSteering::GetAxisThrottle() const
{
    return m_AxisThrottle;
}

// Retail: 0x062bb6a0
void CSteering::SetAxisThrottle(Vector const& throttle)
{
    // Each axis (z, y, x) is clamped to [-1, 1]; a NaN passes through.
    float const clampedZ = throttle.z < -1.0f ? -1.0f : (throttle.z > 1.0f ? 1.0f : throttle.z);
    float const clampedY = throttle.y < -1.0f ? -1.0f : (throttle.y > 1.0f ? 1.0f : throttle.y);
    float const clampedX = throttle.x < -1.0f ? -1.0f : (throttle.x > 1.0f ? 1.0f : throttle.x);

    // The threshold is squared and stored as a float.
    float const thresholdSq = AXIS_CHANGE_THRESHOLD * AXIS_CHANGE_THRESHOLD;

    // Squared differences stay on the FPU; greater or unordered on any axis updates.
    double const dx = (double)m_AxisThrottle.x - clampedX;
    double const dy = (double)m_AxisThrottle.y - clampedY;
    double const dz = (double)m_AxisThrottle.z - clampedZ;
    if (dx * dx <= thresholdSq && dy * dy <= thresholdSq && dz * dz <= thresholdSq)
        return;

    m_AxisThrottle.x = clampedX;
    m_AxisThrottle.y = clampedY;
    m_AxisThrottle.z = clampedZ;
    Wakeup();
}

void CSteering::SetOwner(CShip* ship)
{
    m_OwnerShip = ship;
}

// Retail: 0x062bb7c0
void CSteering::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // The math engine is acquired lazily.
    (void)coreList;
    if (!IsControllerEnabled())
        return;
    if (!m_Active)
        return;
    // Unrounded; a NaN does not return.
    double const lenSq = ((double)m_AxisThrottle.x * m_AxisThrottle.x + (double)m_AxisThrottle.y * m_AxisThrottle.y) +
                         (double)m_AxisThrottle.z * m_AxisThrottle.z;
    if (lenSq == 0.0)
        return;

    Transform const& shipXform = m_OwnerShip->GetTransform();
    CI3DMathEngine* math = Acquire3DMathEngine();
    Vector local;
    math->InverseRotate(local, shipXform,
                        m_AxisThrottle);

    Archetype::CShipArchetype const* shipArch = m_OwnerShip->Shiparch();
    Vector scaled;
    scaled.x = local.x * shipArch->SteeringTorqueX;
    scaled.y = local.y * shipArch->SteeringTorqueY;
    scaled.z = local.z * shipArch->SteeringTorqueZ;

    math = Acquire3DMathEngine();
    Vector torque;
    math->Rotate(torque, shipXform,
                 scaled);
    Rotate(torque, eventSim->delta_time);
}

// ============================================================
// CNudgeEngine — lightweight controller that applies a nudge vector
// ============================================================

float const CNudgeEngine::NUDGE_CHANGE_THRESHOLD = 9.9999997e-05f;

// Same shape as CSteering's ctor; m_OwnerShip is this class's own.
// Retail: 0x062ad220
CNudgeEngine::CNudgeEngine()
    : m_OwnerShip(nullptr)
    , m_Active(false)
{
    m_CurrentNudge.x = 0.0f;
    m_CurrentNudge.y = 0.0f;
    m_CurrentNudge.z = 0.0f;
}

// Retail: 0x062878f0
CNudgeEngine::CNudgeEngine(CNudgeEngine const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_Active(other.m_Active)
    , m_CurrentNudge(other.m_CurrentNudge)
{
}

// Retail: 0x06287870
CNudgeEngine::~CNudgeEngine()
{
}

// Retail: 0x06287950
CNudgeEngine& CNudgeEngine::operator=(CNudgeEngine const& other)
{
    // No self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_Active = other.m_Active;
    m_CurrentNudge = other.m_CurrentNudge;
    return *this;
}

// Retail: 0x062ad330
bool CNudgeEngine::EnableController()
{
    return ControlObject(m_OwnerShip);
}

bool CNudgeEngine::Activate(bool on)
{
    m_Active = on;
    return m_Active;
}

// Retail: 0x062877f0
bool CNudgeEngine::IsActive() const
{
    // The virtual IsControllerEnabled, then m_Active.
    return IsControllerEnabled() && m_Active;
}

// Retail: 0x062878d0
Vector CNudgeEngine::GetNudgeVec() const
{
    return m_CurrentNudge;
}

// Retail: 0x062ad250
void CNudgeEngine::SetNudgeVec(Vector const& vec)
{
    // Same change test as CSteering::SetAxisThrottle.
    float const thresholdSq = NUDGE_CHANGE_THRESHOLD * NUDGE_CHANGE_THRESHOLD;
    double const diffX = (double)m_CurrentNudge.x - vec.x;
    double const diffY = (double)m_CurrentNudge.y - vec.y;
    double const diffZ = (double)m_CurrentNudge.z - vec.z;
    if (diffX * diffX <= thresholdSq && diffY * diffY <= thresholdSq && diffZ * diffZ <= thresholdSq)
        return;

    // Wakeup() comes before m_CurrentNudge is written, as in the original.
    Wakeup();

    // Only an ordered length > 1 normalises, by the unrounded reciprocal.
    double const len = sqrt(((double)vec.z * vec.z + (double)vec.y * vec.y) + (double)vec.x * vec.x);
    m_CurrentNudge = vec;
    if (!(len > 1.0))
        return;

    double const inv = 1.0 / len;
    m_CurrentNudge.x = (float)(inv * m_CurrentNudge.x);
    m_CurrentNudge.y = (float)(inv * m_CurrentNudge.y);
    m_CurrentNudge.z = (float)(inv * m_CurrentNudge.z);
}

void CNudgeEngine::SetOwner(CShip* ship)
{
    m_OwnerShip = ship;
}

// Retail: 0x062ad340
void CNudgeEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // The math engine is acquired lazily.
    (void)coreList;
    if (!IsControllerEnabled())
        return;
    if (!m_Active)
        return;
    // The gate is exactly 0.0, not NUDGE_CHANGE_THRESHOLD; a NaN does not return.
    double const lenSq = ((double)m_CurrentNudge.x * m_CurrentNudge.x + (double)m_CurrentNudge.y * m_CurrentNudge.y) +
                         (double)m_CurrentNudge.z * m_CurrentNudge.z;
    if (lenSq == 0.0)
        return;

    CI3DMathEngine* math = Acquire3DMathEngine();
    Vector world;
    math->Rotate(world,
                 m_OwnerShip->GetTransform(),
                 m_CurrentNudge);

    float const scale = m_OwnerShip->Shiparch()->NudgeForce;
    Vector force;
    force.x = world.x * scale;
    force.y = world.y * scale;
    force.z = world.z * scale;
    Push(force, eventSim->delta_time);
}

// ============================================================
// CStrafeEngine — strafe thruster controller
// ============================================================

// Retail: 0x062bb920
CStrafeEngine::CStrafeEngine()
    : m_OwnerShip(nullptr)
    , m_CurrentStrafe(STRAFE_NONE)
{
}

// Retail: 0x06287a00
CStrafeEngine::CStrafeEngine(CStrafeEngine const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_CurrentStrafe(other.m_CurrentStrafe)
{
}

// Retail: 0x06287870
CStrafeEngine::~CStrafeEngine()
{
}

// Retail: 0x06287a50
CStrafeEngine& CStrafeEngine::operator=(CStrafeEngine const& other)
{
    // No self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_CurrentStrafe = other.m_CurrentStrafe;
    return *this;
}

// Retail: 0x062ad330
bool CStrafeEngine::EnableController()
{
    return ControlObject(m_OwnerShip);
}

StrafeDir CStrafeEngine::GetStrafe() const
{
    return m_CurrentStrafe;
}

// Retail: 0x062bb940
void CStrafeEngine::SetStrafe(StrafeDir dir)
{
    if (dir == m_CurrentStrafe)
        return;

    m_CurrentStrafe = dir;
    if (dir != STRAFE_NONE)
    {
        Wakeup();
    }
}

void CStrafeEngine::SetOwner(CShip* ship)
{
    m_OwnerShip = ship;
}

// Retail: 0x062bb960
void CStrafeEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // An unknown direction returns after the power has been drained.
    (void)coreList;
    if (m_CurrentStrafe == STRAFE_NONE)
        return;

    // Cost stays unrounded; a cost above the pool (or unordered) cancels the strafe.
    double const cost = (double)m_OwnerShip->Shiparch()->StrafePowerUsage * eventSim->delta_time;
    double const pool = m_OwnerShip->GetThrustPower();
    if (!(cost <= pool))
    {
        m_CurrentStrafe = STRAFE_NONE;
        return;
    }
    m_OwnerShip->SetThrustPower((float)(pool - cost));

    Matrix const& ori = m_OwnerShip->GetOrientation();
    Vector dir;
    switch (m_CurrentStrafe)
    {
    case STRAFE_LEFT:
        dir.x = -ori.e[0][0];
        dir.y = -ori.e[1][0];
        dir.z = -ori.e[2][0];
        break;
    case STRAFE_RIGHT:
        dir.x = ori.e[0][0];
        dir.y = ori.e[1][0];
        dir.z = ori.e[2][0];
        break;
    case STRAFE_UP:
        dir.x = ori.e[0][1];
        dir.y = ori.e[1][1];
        dir.z = ori.e[2][1];
        break;
    case STRAFE_DOWN:
        dir.x = -ori.e[0][1];
        dir.y = -ori.e[1][1];
        dir.z = -ori.e[2][1];
        break;
    default:
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Common\\CStrafeEngine.cpp", 0x4d,
              "No strafe direction!");
        return;
    }

    float const strafeForce = m_OwnerShip->Shiparch()->StrafeForce;
    Vector force;
    force.x = dir.x * strafeForce;
    force.y = dir.y * strafeForce;
    force.z = dir.z * strafeForce;
    Push(force, eventSim->delta_time);
}
