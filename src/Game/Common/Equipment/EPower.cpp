// CEPower: the power plant equipment.
//
// Declared in EngineEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, class CEPower.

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

CEPower::CEPower(CEqObj* ownerObj, unsigned short equipID, Archetype::CPowerArchetype const* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_POWER, ownerObj, equipID, archObj, missionFlag)
{
    // The non-virtual CEquip::Activate (.text:0629f378).
    CEquip::Activate(true);
}

// Retail: 0x06294a90
CEPower::CEPower(CEPower const& other)
    : CInternalEquip(other)
{
}

CEPower::~CEPower()
{
    // RVA 0x3f3b0: the non-virtual CEquip::Destroy(), so CEquipManager's plain deletes still
    // notify.
    CEquip::Destroy();
}

bool CEPower::Update(float dt, unsigned flags)
{
    // RVA 0x3f410: GetChargeRate inlined (IsDestroyed re-tested). The sums are compared
    // unrounded; equal, above or NaN store the cap.
    if (IsFunctioning())
    {
        float const chargeRate = IsDestroyed() ? 0.0f : PowerArch()->m_ChargeRate;
        double const newPower = (double)(chargeRate) * dt + m_Owner->GetPower();
        m_Owner->SetPower((newPower < m_Owner->GetMaxPower()) ? (float)(newPower) : m_Owner->GetMaxPower());

        // The thrust capacitor exists only on ships (Owner is null-tested only here).
        if (m_Owner != nullptr && IsObjectClass(m_Owner, CObject::CLASS_SHIP))
        {
            float const thrustChargeRate =
                IsDestroyed() ? 0.0f : PowerArch()->m_ThrustChargeRate;
            CShip* ship = static_cast<CShip*>(m_Owner);
            double const newThrust = (double)thrustChargeRate * dt + ship->GetThrustPower();
            ship->SetThrustPower((newThrust < ship->GetMaxThrustPower()) ? (float)newThrust : ship->GetMaxThrustPower());
        }
    }
    return CEquip::Update(dt, flags);
}

float CEPower::GetChargeRate() const
{
    // FUN_06294b40; no Arch null or class test (likewise below).
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->m_ChargeRate;
}

float CEPower::GetCapacity() const
{
    // FUN_06294b60
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->m_Capacity;
}

float CEPower::GetThrustCapacity() const
{
    // FUN_06294ba0
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->m_ThrustCapacity;
}

float CEPower::GetThrustChargeRate() const
{
    // FUN_06294b80
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->m_ThrustChargeRate;
}

CEPower* __cdecl CEPower::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_POWER)
        return nullptr;
    return static_cast<CEPower*>(equip);
}

CEPower const* __cdecl CEPower::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629fb90
Archetype::CPowerArchetype const* CEPower::PowerArch() const
{
    return static_cast<Archetype::CPowerArchetype const*>(m_Arch);
}
