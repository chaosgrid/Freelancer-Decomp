// CEThruster: the thruster equipment.
//
// Declared in UtilityEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, class CEThruster.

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

// Retail: 0x0629d120
CEThruster::CEThruster(CEqObj* ownerObj, unsigned short equipID, Archetype::CThrusterArchetype const* archObj,
                       bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_THRUSTER, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    // Registers with the owner's physics at once (the non-virtual ControlObject).
    m_CouldThrust = false;
    CPhysControllerEquip::ControlObject(m_Owner);
}

// Retail: 0x0629d1b0
CEThruster::~CEThruster()
{
    // Destroy(), then the base destructors (~CPhysControllerEquip disables the
    // controller when enabled).
    CExternalEquip::Destroy();
}

// Retail: 0x0629d2a0
float CEThruster::GetThrust() const
{
    // No m_Arch test.
    return ThrusterArch()->MaxThrust;
}

// Retail: 0x0629d2b0
float CEThruster::GetPowerDraw() const
{
    // No m_Arch test.
    return ThrusterArch()->PowerUsage;
}

// Retail: 0x0629d2c0
bool CEThruster::CouldThrust() const
{
    return m_CouldThrust;
}

// Retail: 0x0629d2d0
void CEThruster::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // coreList is never read. The ship cast result is dereferenced with no null test. The
    // cost stays unrounded; above the pool or NaN notifies and returns. The push direction is
    // read from m_Owner, not from the cast ship.
    (void)coreList;
    m_CouldThrust = false;
    if (!IsFunctioning())
        return;

    CShip* const ship = ObjectCast<CShip>(m_Owner, CObject::CLASS_SHIP);

    Archetype::CThrusterArchetype const* thrustArch = ThrusterArch();
    double const cost = (double)thrustArch->PowerUsage * (double)eventSim->delta_time;
    double const pool = ship->GetThrustPower();
    if (!(cost <= pool))
    {
        Notify(INotify::NOT_ENOUGH_POWER, nullptr);
        return;
    }
    ship->SetThrustPower((float)(pool - cost));

    Vector dir;
    dir.x = -m_Owner->GetOrientation().e[0][2];
    dir.y = -m_Owner->GetOrientation().e[1][2];
    dir.z = -m_Owner->GetOrientation().e[2][2];
    Push(dir, thrustArch->MaxThrust * eventSim->delta_time);
    m_CouldThrust = true;
}

// Retail: 0x0629d290
bool CEThruster::IsControllerEnabled() const
{
    // The CPhysControllerEquip base's flag.
    return GetControllerEnabled();
}

// Retail: 0x0629d240
bool CEThruster::Activate(bool on)
{
    if (CEquip::Activate(on))
    {
        Wakeup();
        return true;
    }
    m_CouldThrust = false;
    return false;
}

// Retail: 0x0629d270
bool CEThruster::EnableController()
{
    // The virtual ControlObject of the CPhysControllerEquip base.
    return ControlObject(m_Owner);
}

// Retail: 0x0629d280
bool CEThruster::DisableController()
{
    return CPhysControllerEquip::DisableController();
}

CEThruster* __cdecl CEThruster::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_THRUSTER)
        return nullptr;
    return static_cast<CEThruster*>(equip);
}

CEThruster const* __cdecl CEThruster::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

Archetype::CThrusterArchetype const* CEThruster::ThrusterArch() const
{
    return static_cast<Archetype::CThrusterArchetype const*>(m_Arch);
}
