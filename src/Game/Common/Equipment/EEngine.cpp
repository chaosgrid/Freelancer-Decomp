// CEEngine: the engine equipment, an internal equipment that is also a physics controller.
//
// Declared in EngineEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, class CEEngine.

#include "Common/Equip.h"
#include "Common/Constants.h"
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
#include "ivp_physics/ivp_controller.h"  // IVP_Event_Sim (do_simulation_controller)

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

CEEngine::CEEngine(CShip* ownerObj, unsigned short equipID, Archetype::CEngineArchetype const* archObj,
                   bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_ENGINE, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    // FUN_06295c40. Deviation: retail leaves m_Opaque48 (retail +0x48) unwritten; the port zeroes it.
    m_LastWakeThrottle = 0.0f;
    memset(m_Opaque48, 0, sizeof(m_Opaque48));
    m_CruiseRampElapsed = 0.0f;
    m_CruiseChargeTimeElapsed = 0.0f;
    m_CruiseActive = 0;

    // One ExhaustNozzleInfo per resolving "HpEngine0<N>" hardpoint, N = 1..m_NumExhaustNozzles.
    // The scratch name and handle are reset once, before the loop; the owner's archetype is
    // read with no null test.
    CacheString hpName;
    hpName.Clear();
    long hpHandle = -1;
    HardpointInfo info;
    Archetype::CShipArchetype* shipArch = static_cast<Archetype::CShipArchetype*>(ownerObj->m_Archetype);
    int const numNozzles = shipArch->m_NumExhaustNozzles;
    for (int index = 1; index <= numNozzles; ++index)
    {
        BuildNozzleHPName(index, hpName);
        if (!FindHardpointOS(m_Owner->m_EngineInstanceID, hpName.m_Value, hpHandle, info))
            continue;

        unsigned short subObjID = ownerObj->InstToSubobjID(hpHandle);

        // FUN_06296640 (vector insert), then the new element is filled in place.
        m_Nozzles.insert(m_Nozzles.end(), 1, ExhaustNozzleInfo());
        ExhaustNozzleInfo& newRecord = m_Nozzles.back();
        newRecord.m_SubObjID = subObjID;
        newRecord.m_Index = index;
        newRecord.m_ParentInstance = hpHandle;
        newRecord.m_Offset.rotation = info.orient;
        newRecord.m_Offset.translation = info.position;
    }

    // CEquip::Activate, not CEEngine::Activate.
    if (CEquip::Activate(true))
        EnableController();
    else
        DisableController();
}

// RVA 0x35a40: the bases' copies and the VC6 vector copy (exact-fit) inlined.
CEEngine::CEEngine(CEEngine const& other)
    : CInternalEquip(other)
    , CPhysControllerEquip(other)
    , m_Nozzles(other.m_Nozzles)
{
    m_LastWakeThrottle = other.m_LastWakeThrottle;
    memcpy(m_Opaque48, other.m_Opaque48, sizeof(m_Opaque48));
    m_CruiseRampElapsed = other.m_CruiseRampElapsed;
    m_CruiseChargeTimeElapsed = other.m_CruiseChargeTimeElapsed;
    m_CruiseActive = other.m_CruiseActive;
}

CEEngine::~CEEngine()
{
    // FUN_06295e40: Destroy(), then the member and base destructors (~CPhysControllerEquip
    // disables the controller when enabled).
    Destroy();
}

CEEngine* __cdecl CEEngine::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ENGINE)
        return nullptr;
    return static_cast<CEEngine*>(equip);
}

CEEngine const* __cdecl CEEngine::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

void __cdecl CEEngine::BuildNozzleHPName(int index, CacheString& out)
{
    // FUN_06296600 -> FUN_06295e00 (vsprintf into a 0x100-byte buffer).
    char scratch[0x100];
    sprintf(scratch, "HpEngine0%d", index);
    out.m_Value = StringAlloc(scratch, false);
}

// RVA 0x35ee0: with no nozzles left the engine works only when indestructible.
bool CEEngine::IsFunctioning() const
{
    bool hasNozzleOrIndestructible;
    if (!m_Nozzles.empty())
    {
        hasNozzleOrIndestructible = true;
    }
    else
    {
        Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(m_Arch);
        hasNozzleOrIndestructible = engineArch->m_Indestructible;
    }
    return IsActive() && !IsDisabled() && !IsDestroyed() && IsControllerEnabled() &&
           hasNozzleOrIndestructible;
}

// RVA 0x35f60
bool CEEngine::Activate(bool on)
{
    if (!on)
    {
        EngageCruise(false, false);
    }
    if (CEquip::Activate(on))
    {
        EnableController();
        return true;
    }
    DisableController();
    return false;
}

// FUN_062961a0
bool CEEngine::EnableController()
{
    if (!IsActive())
        return false;
    return ControlObject(m_Owner);
}

// FUN_062961c0 (this-adjusting thunk).
bool CEEngine::DisableController()
{
    return CPhysControllerEquip::DisableController();
}

// Helpers local to this file.
namespace
{
    // The ship cast retail inlines before every CShip call in this file; callers use the result
    // without a null test.
    CShip* OwnerShipOrNull(CEqObj* owner)
    {
        return ObjectCast<CShip>(owner, CObject::CLASS_SHIP);
    }
} // namespace

bool CEEngine::Update(float dt, unsigned flags)
{
    // FUN_06295fa0. The compares below use the unrounded sums (x87); NaN takes the
    // not-less branches.
    if (IsFunctioning())
    {
        Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
        if (m_CruiseActive)
        {
            if (m_CruiseChargeTimeElapsed < engineArch->m_CruiseChargeTime)
            {
                float const prev = m_CruiseChargeTimeElapsed;
                double const next = (double)(dt) + prev;
                m_CruiseChargeTimeElapsed = (float)(next);
                if (prev < 0.0f)
                {
                    // Leaving the disrupted state: 2 (charging), or 3 for an instant charge.
                    if (next >= 0.0)
                    {
                        int code = 2;
                        if (!(engineArch->m_CruiseChargeTime > 0.0f))
                            code = 3;
                        Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
                    }
                }
                else
                {
                    // Crossing the charge time: 3 (charged).
                    if (prev < engineArch->m_CruiseChargeTime &&
                        next >= (double)(engineArch->m_CruiseChargeTime))
                    {
                        int code = 3;
                        Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
                    }
                }
            }
        }
        else
        {
            // A disruption timer recovers towards 0.
            if (m_CruiseChargeTimeElapsed < 0.0f)
            {
                double const next = (double)(dt) + m_CruiseChargeTimeElapsed;
                m_CruiseChargeTimeElapsed = (next < 0.0) ? (float)(next) : 0.0f;
            }
        }

        // A changed, non-zero throttle wakes the controller.
        if ((CObject::NO_DYNAMICS & flags) == 0)
        {
            float const throttle = OwnerShipOrNull(m_Owner)->GetThrottle();
            if (throttle != m_LastWakeThrottle && throttle != 0.0f)
            {
                Wakeup();
                m_LastWakeThrottle = throttle;
            }
        }
    }
    return CEquip::Update(dt, flags);
}

bool CEEngine::EngageCruise(bool engage, bool instant)
{
    // FUN_06296250
    if (!IsActive() || (bool)(m_CruiseActive) == engage)
        return m_CruiseActive != 0;
    m_CruiseActive = engage;

    Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    if (engage)
    {
        OwnerShipOrNull(m_Owner)->SetThrottle(1.0f);
        if (instant)
        {
            m_CruiseChargeTimeElapsed = engineArch->m_CruiseChargeTime;
            int code = 3;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
            Wakeup();
            return m_CruiseActive != 0;
        }
        // Kept on the x87 stack until the store.
        float const thrust = engineArch->m_ThrustMultiplier;
        double const drag = (double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                            EngineEquipConsts::g_CruisingSpeed;
        m_CruiseRampElapsed = (float)(
            (double)(EngineEquipConsts::g_CruiseAccelTime) * thrust / drag);
        // A disrupted (negative) or NaN timer only wakes; no charge-time test.
        if (m_CruiseChargeTimeElapsed >= 0.0f)
        {
            int code = 2;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
        }
        Wakeup();
        return m_CruiseActive != 0;
    }

    // Retail quirk: disengaging also sets the throttle to 1.0.
    OwnerShipOrNull(m_Owner)->SetThrottle(1.0f);
    int code;
    if (instant)
    {
        m_CruiseChargeTimeElapsed = -EngineEquipConsts::g_CruiseDisruptTime;
        code = 1;
    }
    else
    {
        if (m_CruiseChargeTimeElapsed > 0.0f)
            m_CruiseChargeTimeElapsed = 0.0f;
        code = 0;
    }
    Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
    m_CruiseRampElapsed = 0.0f;
    Wakeup();
    return m_CruiseActive != 0;
}

// RVA 0x36120: one Notify per removed nozzle.
void CEEngine::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    std::vector<ExhaustNozzleInfo>::iterator it = m_Nozzles.begin();
    while (it != m_Nozzles.end())
    {
        if (it->m_SubObjID == subObjID)
        {
            it = m_Nozzles.erase(it);
            Notify(INotify::ARCH_GROUP_DESTROYED, (void*)(uintptr_t)subObjID);
        }
        else
        {
            ++it;
        }
    }
}

// RVA 0x361e0
float CEEngine::GetLinearDrag() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_LinearDrag;
}

// FUN_062963e0. The sum stays unrounded in ST0 (CShip::get_linear_drag adds onto it), hence
// double.
double CEEngine::GetCruiseDrag() const
{
    Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    return (double)(engineArch->m_LinearDrag) + EngineEquipConsts::g_CruiseDrag;
}

// FUN_062961f0. The products stay on the x87 stack until the float return.
float CEEngine::GetThrust(float throttle) const
{
    Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    double result = throttle;
    if (throttle < 0.0f)
        result = result * engineArch->m_ReverseFraction;
    return (float)(result * engineArch->m_ThrustMultiplier);
}

// FUN_06296220. The fallback is the constant 0.0 (a pre-staged stack slot), not the throttle.
float CEEngine::GetPowerDraw(float throttle) const
{
    if (!IsFunctioning())
        return 0.0f;

    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    float absThrottle = throttle;
    if (absThrottle < 0.0f)
        absThrottle = -absThrottle;
    return absThrottle * engineArch->m_PowerDrawFactor;
}

// FUN_062963f0; no null test of the ship.
float CEEngine::GetCruiseThrust(float linearDrag) const
{
    return (float)((double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                              EngineEquipConsts::g_CruisingSpeed * linearDrag);
}

// RVA 0x36420
float CEEngine::GetCruisePowerDraw() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_CruisePowerUsage;
}

bool CEEngine::IsCruiseEngaged() const
{
    // RVA 0x35a10
    return m_CruiseActive != 0;
}

bool CEEngine::IsControllerEnabled() const
{
    // FUN_062961d0: the CPhysControllerEquip base's flag.
    return m_ControllerEnabled;
}

float CEEngine::GetCruiseChargeTimeElapsed() const
{
    // RVA 0x3ba30
    return m_CruiseChargeTimeElapsed;
}

// RVA 0x35a20
float CEEngine::GetCruiseChargeTime() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_CruiseChargeTime;
}

void CEEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // FUN_06296430 (CoreList is never read; retail's `this` is the CPhysControllerEquip
    // subobject). No null test of the ship. Without enough power for the step nothing is
    // stored or pushed. Products stay on the x87 stack until each float store.
    (void)coreList;
    if (!IsFunctioning())
        return;

    CShip* const ship = OwnerShipOrNull(m_Owner);

    Archetype::CEngineArchetype const* engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    float const dt = eventSim->delta_time;
    float force;
    double powerRate;
    if (m_CruiseActive)
    {
        if (m_CruiseChargeTimeElapsed < engineArch->m_CruiseChargeTime)
        {
            double thrust = ship->GetThrottle();
            if (ship->GetThrottle() < 0.0f)
                thrust = thrust * engineArch->m_ReverseFraction;
            force = (float)(thrust * engineArch->m_ThrustMultiplier);
        }
        else
        {
            // Charged: m_CruiseRampElapsed (retail +0x4c) advances. The sum is stored but compared and
            // divided unrounded.
            float ramp = 1.0f;
            double const accel = (double)(m_CruiseRampElapsed) + dt;
            m_CruiseRampElapsed = (float)(accel);
            if (accel < EngineEquipConsts::g_CruiseAccelTime)
                ramp = (float)(accel / EngineEquipConsts::g_CruiseAccelTime);
            // The throttle is read before the call.
            float const throttle = ship->GetThrottle();
            force = (float)((double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                                       EngineEquipConsts::g_CruisingSpeed * throttle * ramp);
        }
        powerRate = engineArch->m_CruisePowerUsage;
    }
    else
    {
        // GetPowerDraw inlined, unrounded.
        float const throttle = ship->GetThrottle();
        powerRate = 0.0;
        if (IsFunctioning())
            powerRate = (double)(fabsf(throttle)) * engineArch->m_PowerDrawFactor;
        double thrust = throttle;
        if (throttle < 0.0f)
            thrust = thrust * engineArch->m_ReverseFraction;
        force = (float)(thrust * engineArch->m_ThrustMultiplier);
    }

    double const newPower = (double)(ship->m_Power) - powerRate * dt;
    if (newPower < 0.0 || newPower != newPower)
        return;
    ship->m_Power = (float)(newPower);
    if (force == 0.0f)
        return;

    Vector dir;
    dir.x = ship->m_Orientation.e[0][2];
    dir.y = ship->m_Orientation.e[1][2];
    dir.z = ship->m_Orientation.e[2][2];
    Push(dir, -(force * dt));
}

Archetype::CEngineArchetype const* CEEngine::EngineArch() const
{
    return static_cast<Archetype::CEngineArchetype const*>(m_Arch);
}
