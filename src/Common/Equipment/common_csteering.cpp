// The steering equipment classes: CPhysControllerEquip (the base) and the physics controllers
// CSteering, CNudgeEngine and CStrafeEngine.
//
// Each one holds a ship's axis throttle, nudge vector or strafe direction and applies it in
// its do_simulation_controller callback. The classes are declared in common_cequip.h; shared
// helpers are in common_cequip_internal.h (namespace CmnCequip).
//
// Retail: Common.dll; CStrafeEngine is Common\CStrafeEngine.cpp.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"  // AnimDB::Add/Rem (common_animdb.cpp)

#include "Common/Object.h"
#include "Common/Csys.h"     // Acquire3DMathEngine (MatrixToQuaternionViaMathEngine)
#include "Common/Fuse.h"    // WeaponModDBGetShieldMod (CEShield::GetWeaponModifier)
#include "Common/IObjInspectImpl.h"    // EquipStatus, EquipStatusFlag* (CEquip::GetStatus)
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"     // ComputeExplosiveImpulses (CAttachedEquip::Disconnect)
#include "Common/PhySys.h"
#include "Common/Spatial.h"  // ISpatialPartition (ScanList::add_in_range bucket query)
#include "Common/Timing.h"   // Timing::GetGlobalTime (CEShieldGenerator / CEShield)
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"  // IVP_Event_Sim (do_simulation_controller)

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Equipment/common_cequip_internal.h"

using namespace CmnCequip;

// ============================================================
// CPhysControllerEquip — base equipment physics controller
// ============================================================

// The .text descriptions in this file give retail offsets. The port's PhySys::CController base
// leaves out retail's unused +0x0c, so from there on every member of these classes sits 4 lower.

// .text:06286e40: Controller(), then [this+0x10] = 0. Nothing past +0x10 -- the base ends there.
CPhysControllerEquip::CPhysControllerEquip()
    : m_ControllerEnabled(false)
{
}

// .text:06286e70: Controller's three dwords (+4/+8/+0xc), then the +0x10 byte.
CPhysControllerEquip::CPhysControllerEquip(CPhysControllerEquip const& other)
    : PhySys::CController(other)
    , m_ControllerEnabled(other.m_ControllerEnabled)
{
}

// .text:06287870 (one body for the CPhysControllerEquip, CSteering, CNudgeEngine and
// CStrafeEngine destructors): a direct DisableController call when the controller is
// registered, then ~Controller.
CPhysControllerEquip::~CPhysControllerEquip()
{
    if (m_ControllerEnabled)
    {
        CPhysControllerEquip::DisableController();
    }
}

CPhysControllerEquip& CPhysControllerEquip::operator=(CPhysControllerEquip const& other)
{
    // 0x06280ad0 (ICF-folded with PhyCollisionStateManager::operator=); no self test.
    PhySys::CController::operator=(other);
    m_ControllerEnabled = other.m_ControllerEnabled;
    return *this;
}

bool CPhysControllerEquip::ControlObject(CObject* object)
{
    // Ghidra @ 0x3b090
    if (!m_ControllerEnabled)
    {
        m_ControllerEnabled = true;
        PhySys::CController::Register(this, object);
        Wakeup();
    }
    return m_ControllerEnabled;
}

bool CPhysControllerEquip::DisableController()
{
    // Ghidra @ 0x3b0c0
    if (m_ControllerEnabled)
    {
        m_ControllerEnabled = false;
        PhySys::CController::UnRegister(this);
    }
    return m_ControllerEnabled;
}

bool CPhysControllerEquip::IsControllerEnabled() const
{
    // 0x26e60 (ICF-shared with CEquip::IsActive).
    return m_ControllerEnabled;
}

// ============================================================
// CSteering — ship steering controller
// ============================================================

float const CSteering::AXIS_CHANGE_THRESHOLD = 1e-6f; // retail DAT_0639ecc8 = 0.000001, not 1e-12

// .text:062bb5e0: base (+0x10 = 0), then +0x14 OwnerShip, +0x18 bActive, +0x1c..+0x24 zeroed.
CSteering::CSteering()
    : m_OwnerShip(nullptr)
    , m_Active(false)
{
    m_AxisThrottle.x = 0.0f;
    m_AxisThrottle.y = 0.0f;
    m_AxisThrottle.z = 0.0f;
}

// .text:06287810: base copy (+4..+0x10), then +0x14 dword, +0x18 byte, +0x1c Vector.
CSteering::CSteering(CSteering const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_Active(other.m_Active)
    , m_AxisThrottle(other.m_AxisThrottle)
{
}

CSteering::~CSteering()
{
}

CSteering& CSteering::operator=(CSteering const& other)
{
    // .text:06287950 (ICF-folded with CNudgeEngine::operator=); no self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_Active = other.m_Active;
    m_AxisThrottle = other.m_AxisThrottle;
    return *this;
}

bool CSteering::EnableController()
{
    // 0x4d330, one body shared by CNudgeEngine/CSteering/CStrafeEngine::EnableController
    // (CPhysControllerEquip's own slot is _purecall): an unconditional virtual
    // ControlObject(OwnerShip) (+0x28), with no guard; ControlObject is the idempotency check.
    return ControlObject(m_OwnerShip);
}

bool CSteering::Activate(bool on)
{
    // Ghidra @ 0x3bd0
    m_Active = on;
    return m_Active;
}

bool CSteering::IsActive() const
{
    // .text:062877f0 (one body for CSteering/CNudgeEngine::IsActive): the virtual
    // IsControllerEnabled (vtable +0x24), then bActive.
    return IsControllerEnabled() && m_Active;
}

double CSteering::GetAxisSteeringTorque(unsigned axis, float factor) const
{
    // .text:062bb610. OwnerShip and its archetype (+0x88) are dereferenced without a test; any
    // other axis returns the local 0.0f times Factor. The product stays unrounded in ST0.
    float const zero = 0.0f;
    if (!IsControllerEnabled() || !m_Active)
        return zero;
    Archetype::CShipArchetype const* shipArch = m_OwnerShip->Shiparch();
    if (axis == 0)
        return (double)shipArch->m_SteeringTorqueX * factor;
    if (axis == 1)
        return (double)shipArch->m_SteeringTorqueY * factor;
    if (axis == 2)
        return (double)shipArch->m_SteeringTorqueZ * factor;
    return (double)zero * factor;
}

Vector const& CSteering::GetAxisThrottle() const
{
    return m_AxisThrottle;
}

void CSteering::SetAxisThrottle(Vector const& throttle)
{
    // .text:062bb6a0. Each axis (z, y, x) is clamped to [-1, 1]; a NaN passes through.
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

void CSteering::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // .text:062bb7c0, RET 8. The math engine is acquired lazily (DAT_063fc490); OwnerShip+0x08
    // is the transform; SteeringTorque X/Y/Z are Archetype::Ship +0x114/+0x118/+0x11c.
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
                        m_AxisThrottle); // +0x34

    Archetype::CShipArchetype const* shipArch = m_OwnerShip->Shiparch();
    Vector scaled;
    scaled.x = local.x * shipArch->m_SteeringTorqueX;
    scaled.y = local.y * shipArch->m_SteeringTorqueY;
    scaled.z = local.z * shipArch->m_SteeringTorqueZ;

    math = Acquire3DMathEngine();
    Vector torque;
    math->Rotate(torque, shipXform,
                 scaled); // +0x30
    Rotate(torque, eventSim->delta_time);
}

// ============================================================
// CNudgeEngine — lightweight controller that applies a nudge vector
// ============================================================

float const CNudgeEngine::NUDGE_CHANGE_THRESHOLD = 9.9999997e-05f; // retail DAT_0639e518 = ~1e-4, not 1e-8

// .text:062ad220: same shape as CSteering's ctor -- OwnerShip (+0x14) is this class's own.
CNudgeEngine::CNudgeEngine()
    : m_OwnerShip(nullptr)
    , m_Active(false)
{
    m_CurrentNudge.x = 0.0f;
    m_CurrentNudge.y = 0.0f;
    m_CurrentNudge.z = 0.0f;
}

// .text:062878f0: base copy, then +0x14 OwnerShip, +0x18 bActive, +0x1c m_CurrentNudge.
CNudgeEngine::CNudgeEngine(CNudgeEngine const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_Active(other.m_Active)
    , m_CurrentNudge(other.m_CurrentNudge)
{
}

CNudgeEngine::~CNudgeEngine()
{
}

CNudgeEngine& CNudgeEngine::operator=(CNudgeEngine const& other)
{
    // .text:06287950 (ICF-folded with CSteering::operator=); no self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_Active = other.m_Active;
    m_CurrentNudge = other.m_CurrentNudge;
    return *this;
}

bool CNudgeEngine::EnableController()
{
    // 0x4d330, shared; see CSteering::EnableController.
    return ControlObject(m_OwnerShip);
}

bool CNudgeEngine::Activate(bool on)
{
    m_Active = on;
    return m_Active;
}

bool CNudgeEngine::IsActive() const
{
    // .text:062877f0: the virtual IsControllerEnabled (vtable +0x24), then bActive.
    return IsControllerEnabled() && m_Active;
}

Vector CNudgeEngine::GetNudgeVec() const
{
    return m_CurrentNudge;
}

void CNudgeEngine::SetNudgeVec(Vector const& vec)
{
    // .text:062ad250. Same change test as CSteering::SetAxisThrottle.
    float const thresholdSq = NUDGE_CHANGE_THRESHOLD * NUDGE_CHANGE_THRESHOLD;
    double const diffX = (double)m_CurrentNudge.x - vec.x;
    double const diffY = (double)m_CurrentNudge.y - vec.y;
    double const diffZ = (double)m_CurrentNudge.z - vec.z;
    if (diffX * diffX <= thresholdSq && diffY * diffY <= thresholdSq && diffZ * diffZ <= thresholdSq)
        return;

    // wakeup() comes before m_CurrentNudge is written, as in retail.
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

void CNudgeEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // .text:062ad340, RET 8. The math engine is acquired lazily (DAT_063fc324); m_NudgeForce is
    // Archetype::Ship +0x120.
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
                 m_CurrentNudge); // +0x30

    float const scale = m_OwnerShip->Shiparch()->m_NudgeForce;
    Vector force;
    force.x = world.x * scale;
    force.y = world.y * scale;
    force.z = world.z * scale;
    Push(force, eventSim->delta_time);
}

// ============================================================
// CStrafeEngine — strafe thruster controller
// ============================================================

// .text:062bb920: base (+0x10 = 0), then +0x14 OwnerShip and +0x18 m_CurrentStrafe zeroed.
CStrafeEngine::CStrafeEngine()
    : m_OwnerShip(nullptr)
    , m_CurrentStrafe(STRAFE_NONE)
{
}

// .text:06287a00: base copy, then +0x14 OwnerShip and +0x18 m_CurrentStrafe.
CStrafeEngine::CStrafeEngine(CStrafeEngine const& other)
    : CPhysControllerEquip(other)
    , m_OwnerShip(other.m_OwnerShip)
    , m_CurrentStrafe(other.m_CurrentStrafe)
{
}

CStrafeEngine::~CStrafeEngine()
{
}

CStrafeEngine& CStrafeEngine::operator=(CStrafeEngine const& other)
{
    // .text:06287a50; no self test.
    CPhysControllerEquip::operator=(other);
    m_OwnerShip = other.m_OwnerShip;
    m_CurrentStrafe = other.m_CurrentStrafe;
    return *this;
}

bool CStrafeEngine::EnableController()
{
    // 0x4d330, shared; see CSteering::EnableController.
    return ControlObject(m_OwnerShip);
}

StrafeDir CStrafeEngine::GetStrafe() const
{
    return m_CurrentStrafe;
}

void CStrafeEngine::SetStrafe(StrafeDir dir)
{
    // Ghidra @ 0x5b940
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

void CStrafeEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // .text:062bb960, RET 8. m_StrafePowerUsage is Archetype::Ship +0x128, StrafeForce +0x124;
    // jump table at 062bbae0. An unknown direction returns after the power has been drained.
    (void)coreList;
    if (m_CurrentStrafe == STRAFE_NONE)
        return;

    // Cost stays unrounded; a cost above the pool (or unordered) cancels the strafe.
    double const cost = (double)m_OwnerShip->Shiparch()->m_StrafePowerUsage * eventSim->delta_time;
    double const pool = m_OwnerShip->GetThrustPower();
    if (!(cost <= pool))
    {
        m_CurrentStrafe = STRAFE_NONE;
        return;
    }
    m_OwnerShip->SetThrustPower((float)(pool - cost));

    Matrix const& ori = m_OwnerShip->m_Orientation;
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

    float const strafeForce = m_OwnerShip->Shiparch()->m_StrafeForce;
    Vector force;
    force.x = dir.x * strafeForce;
    force.y = dir.y * strafeForce;
    force.z = dir.z * strafeForce;
    Push(force, eventSim->delta_time);
}
