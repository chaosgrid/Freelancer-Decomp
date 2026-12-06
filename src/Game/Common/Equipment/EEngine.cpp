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

// Retail: 0x06295c40
CEEngine::CEEngine(CShip* ownerObj, unsigned short equipID, Archetype::CEngineArchetype const* archObj,
                   bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_ENGINE, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    // The original leaves m_Opaque48 unset; the port zeroes it.
    m_LastWakeThrottle = 0.0f;
    memset(m_Opaque48, 0, sizeof(m_Opaque48));
    m_CruiseRampElapsed = 0.0f;
    m_CruiseChargeTimeElapsed = 0.0f;
    m_CruiseActive = 0;

    // One ExhaustNozzleInfo per resolving "HpEngine0<N>" hardpoint, N = 1..m_NumExhaustNozzles.
    // The scratch name and handle are reset once, before the loop. The owner's archetype is
    // not tested for null.
    CacheString hpName;
    hpName.Clear();
    long hpHandle = -1;
    HardpointInfo info;
    Archetype::CShipArchetype* shipArch = static_cast<Archetype::CShipArchetype*>(ownerObj->GetArchetype());
    int const numNozzles = shipArch->m_NumExhaustNozzles;
    for (int index = 1; index <= numNozzles; ++index)
    {
        BuildNozzleHPName(index, hpName);
        if (!FindHardpointOS(m_Owner->GetIndex(), hpName.m_Value, hpHandle, info))
            continue;

        unsigned short subObjID = ownerObj->InstToSubobjID(hpHandle);

        m_Nozzles.insert(m_Nozzles.end(), 1, ExhaustNozzleInfo());
        ExhaustNozzleInfo& newRecord = m_Nozzles.back();
        newRecord.m_SubObjID = subObjID;
        newRecord.m_Index = index;
        newRecord.m_ParentInstance = hpHandle;
        newRecord.m_Offset.rotation = info.orient;
        newRecord.m_Offset.translation = info.position;
    }

    // The original calls the base Activate here and enables or disables the controller itself.
    if (CEquip::Activate(true))
        EnableController();
    else
        DisableController();
}

// Retail: 0x06295a40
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

// Calls Destroy. The CPhysControllerEquip destructor then disables the controller if it is
// enabled.
// Retail: 0x06295e40
CEEngine::~CEEngine()
{
    Destroy();
}

// Retail: 0x06296620
CEEngine* __cdecl CEEngine::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ENGINE)
        return nullptr;
    return static_cast<CEEngine*>(equip);
}

// The original has one body for both overloads.
// Retail: 0x06296620
CEEngine const* __cdecl CEEngine::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x06296600
void __cdecl CEEngine::BuildNozzleHPName(int index, CacheString& out)
{
    char scratch[0x100];
    sprintf(scratch, "HpEngine0%d", index);
    out.m_Value = StringAlloc(scratch, false);
}

// With no nozzles left, the engine works only if its archetype is indestructible.
// Retail: 0x06295ee0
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

// The original disengages cruise before it deactivates.
// Retail: 0x06295f60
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

// Retail: 0x062961a0
bool CEEngine::EnableController()
{
    if (!IsActive())
        return false;
    return ControlObject(m_Owner);
}

// Retail: 0x062961c0
bool CEEngine::DisableController()
{
    return CPhysControllerEquip::DisableController();
}

// Helpers local to this file.
namespace
{
    // Casts the owner to CShip. The original repeats this cast before every CShip call in this
    // file. Callers do not test the result for null.
    CShip* OwnerShipOrNull(CEqObj* owner)
    {
        return ObjectCast<CShip>(owner, CObject::CLASS_SHIP);
    }
} // namespace

// The sums of the timer and dt are compared unrounded, as in the original. A NaN timer takes the
// not-less branches.
// Retail: 0x06295fa0
bool CEEngine::Update(float dt, unsigned flags)
{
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
                    // Leaving the disrupted state: charging, or charged when the archetype's
                    // charge time is not positive.
                    if (next >= 0.0)
                    {
                        CruiseState code = CRUISE_STATE_CHARGING;
                        if (!(engineArch->m_CruiseChargeTime > 0.0f))
                            code = CRUISE_STATE_CHARGED;
                        Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
                    }
                }
                else
                {
                    // Crossing the charge time.
                    if (prev < engineArch->m_CruiseChargeTime &&
                        next >= (double)(engineArch->m_CruiseChargeTime))
                    {
                        CruiseState code = CRUISE_STATE_CHARGED;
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

// Retail: 0x06296250
bool CEEngine::EngageCruise(bool engage, bool instant)
{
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
            CruiseState code = CRUISE_STATE_CHARGED;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
            Wakeup();
            return m_CruiseActive != 0;
        }
        // drag stays in double precision; only the quotient is rounded, at the store.
        float const thrust = engineArch->m_ThrustMultiplier;
        double const drag = (double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                            EngineEquipConsts::g_CruisingSpeed;
        m_CruiseRampElapsed = (float)(
            (double)(EngineEquipConsts::g_CruiseAccelTime) * thrust / drag);
        // A disrupted (negative) or NaN timer gets no notification, only the wakeup. A timer at
        // 0 or above reports charging, also when the archetype's charge time is 0.
        if (m_CruiseChargeTimeElapsed >= 0.0f)
        {
            CruiseState code = CRUISE_STATE_CHARGING;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
        }
        Wakeup();
        return m_CruiseActive != 0;
    }

    // The original also sets the throttle to 1 when cruise disengages.
    OwnerShipOrNull(m_Owner)->SetThrottle(1.0f);
    CruiseState code;
    if (instant)
    {
        m_CruiseChargeTimeElapsed = -EngineEquipConsts::g_CruiseDisruptTime;
        code = CRUISE_STATE_DISRUPTED;
    }
    else
    {
        if (m_CruiseChargeTimeElapsed > 0.0f)
            m_CruiseChargeTimeElapsed = 0.0f;
        code = CRUISE_STATE_OFF;
    }
    Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
    m_CruiseRampElapsed = 0.0f;
    Wakeup();
    return m_CruiseActive != 0;
}

// Retail: 0x06296120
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

// Retail: 0x062961e0
float CEEngine::GetLinearDrag() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_LinearDrag;
}

// Retail: 0x062963e0
double CEEngine::GetCruiseDrag() const
{
    Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    return (double)(engineArch->m_LinearDrag) + EngineEquipConsts::g_CruiseDrag;
}

// The products stay in double precision until the float return, which matches the original's
// rounding.
// Retail: 0x062961f0
float CEEngine::GetThrust(float throttle) const
{
    Archetype::CEngineArchetype const* const engineArch = static_cast<Archetype::CEngineArchetype const*>(m_Arch);
    double result = throttle;
    if (throttle < 0.0f)
        result = result * engineArch->m_ReverseFraction;
    return (float)(result * engineArch->m_ThrustMultiplier);
}

// Retail: 0x06296220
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

// Retail: 0x062963f0
float CEEngine::GetCruiseThrust(float linearDrag) const
{
    return (float)((double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                              EngineEquipConsts::g_CruisingSpeed * linearDrag);
}

// Retail: 0x06296420
float CEEngine::GetCruisePowerDraw() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_CruisePowerUsage;
}

// Retail: 0x06295a10
bool CEEngine::IsCruiseEngaged() const
{
    return m_CruiseActive != 0;
}

// Retail: 0x062961d0
bool CEEngine::IsControllerEnabled() const
{
    return GetControllerEnabled();
}

// Retail: 0x0629ba30
float CEEngine::GetCruiseChargeTimeElapsed() const
{
    return m_CruiseChargeTimeElapsed;
}

// Retail: 0x06295a20
float CEEngine::GetCruiseChargeTime() const
{
    Archetype::CEquipmentArchetype* equipmentArch = m_Arch;
    Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(equipmentArch);
    return engineArch->m_CruiseChargeTime;
}

// Picks the thrust force and the power rate by the cruise state: throttle thrust when cruise is
// off or still charging, the ramped cruise thrust once it is charged. The power rate is the
// archetype's cruise power usage whenever cruise is engaged, the GetPowerDraw rate otherwise.
// Without enough power for the step, nothing is stored or pushed. The ship is not tested for
// null. The products stay in double precision until each float store, which matches the
// original's rounding.
// Retail: 0x06296430
void CEEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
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
            // Charged: the ramp time advances. The sum is stored rounded but compared and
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
        // The GetPowerDraw rate, kept unrounded.
        float const throttle = ship->GetThrottle();
        powerRate = 0.0;
        if (IsFunctioning())
            powerRate = (double)(fabsf(throttle)) * engineArch->m_PowerDrawFactor;
        double thrust = throttle;
        if (throttle < 0.0f)
            thrust = thrust * engineArch->m_ReverseFraction;
        force = (float)(thrust * engineArch->m_ThrustMultiplier);
    }

    double const newPower = (double)(ship->GetPower()) - powerRate * dt;
    if (newPower < 0.0 || newPower != newPower)
        return;
    ship->SetPower((float)(newPower));
    if (force == 0.0f)
        return;

    Vector dir;
    dir.x = ship->GetOrientation().e[0][2];
    dir.y = ship->GetOrientation().e[1][2];
    dir.z = ship->GetOrientation().e[2][2];
    Push(dir, -(force * dt));
}

// Retail: 0x0629fb90
Archetype::CEngineArchetype const* CEEngine::EngineArch() const
{
    return static_cast<Archetype::CEngineArchetype const*>(m_Arch);
}
