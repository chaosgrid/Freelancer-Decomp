// CEThruster: the thruster equipment.
//
// Declared in common_cequip.h; shared helpers are in common_cequip_internal.h.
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

CEThruster::CEThruster(CEqObj* ownerObj, unsigned short equipID, Archetype::CThrusterArchetype const* archObj,
                       bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_THRUSTER, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    // FUN_0629d120: registers with the owner's physics at once (the non-virtual
    // ControlObject). The pad bytes +0x61..+0x63 (retail offsets) are not written.
    m_CouldThrust = false;
    CPhysControllerEquip::ControlObject(m_Owner);
}

CEThruster::~CEThruster()
{
    // FUN_0629d1b0: Destroy(), then the base destructors (~CPhysControllerEquip disables the
    // controller when enabled).
    CExternalEquip::Destroy();
}

float CEThruster::GetThrust() const
{
    // FUN_0629d2a0; no Arch test.
    return ThrusterArch()->m_MaxThrust;
}

float CEThruster::GetPowerDraw() const
{
    // FUN_0629d2b0; no Arch test.
    return ThrusterArch()->m_PowerUsage;
}

bool CEThruster::CouldThrust() const
{
    // FUN_0629d2c0
    return m_CouldThrust;
}

void CEThruster::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // FUN_0629d2d0 (CoreList is never read; retail's `this` is the CPhysControllerEquip
    // subobject at +0x4c). The ship cast result is dereferenced with no null test. The cost
    // stays unrounded; above the pool or NaN notifies and returns. The push direction is read
    // from Owner, not the cast Ship.
    (void)coreList;
    m_CouldThrust = false;
    if (!IsFunctioning())
        return;

    CShip* const ship = ObjectCast<CShip>(m_Owner, CObject::CLASS_SHIP);

    Archetype::CThrusterArchetype const* thrustArch = ThrusterArch();
    double const cost = (double)thrustArch->m_PowerUsage * (double)eventSim->delta_time;
    double const pool = ship->GetThrustPower();
    if (!(cost <= pool))
    {
        Notify(INotify::NOT_ENOUGH_POWER, nullptr);
        return;
    }
    ship->SetThrustPower((float)(pool - cost));

    Vector dir;
    dir.x = -m_Owner->m_Orientation.e[0][2];
    dir.y = -m_Owner->m_Orientation.e[1][2];
    dir.z = -m_Owner->m_Orientation.e[2][2];
    Push(dir, thrustArch->m_MaxThrust * eventSim->delta_time);
    m_CouldThrust = true;
}

bool CEThruster::IsControllerEnabled() const
{
    // FUN_0629d290: the CPhysControllerEquip base's flag.
    return m_ControllerEnabled;
}

bool CEThruster::Activate(bool on)
{
    // FUN_0629d240
    if (CEquip::Activate(on))
    {
        Wakeup();
        return true;
    }
    m_CouldThrust = false;
    return false;
}

bool CEThruster::EnableController()
{
    // FUN_0629d270: the virtual ControlObject of the CPhysControllerEquip base.
    return ControlObject(m_Owner);
}

bool CEThruster::DisableController()
{
    // FUN_0629d280 (this-adjusting thunk).
    return CPhysControllerEquip::DisableController();
}

CEThruster* __cdecl CEThruster::Cast(CEquip* equip)
{
    // RVA 0x3d3a0
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_THRUSTER)
        return nullptr;
    return static_cast<CEThruster*>(equip);
}

CEThruster const* __cdecl CEThruster::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

Archetype::CThrusterArchetype const* CEThruster::ThrusterArch() const
{
    return static_cast<Archetype::CThrusterArchetype const*>(m_Arch);
}
