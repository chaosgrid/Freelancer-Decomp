// CEMineDropper and CECounterMeasureDropper: the equipment that drops mines and countermeasures.
//
// Declared in UtilityEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, classes CEMineDropper and CECounterMeasureDropper.

#include "Common/Equip.h"
#include "Common/ELauncher.h"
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

CEMineDropper::CEMineDropper(CEqObj* ownerObj, unsigned short equipID,
                             Archetype::CMineDropperArchetype const* archObj, bool missionFlag)
    : CELauncher(EQUIP_TYPE_MINE_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

CEMineDropper::CEMineDropper(CEMineDropper const& other)
    : CELauncher(other)
{
}

CEMineDropper::~CEMineDropper()
{
    // ICF-folded with ~CECounterMeasureDropper; the work is in ~CELauncher.
}

FireResult CEMineDropper::CanFire(Vector const& target) const
{
    // RVA 0x3a270: no mine drops while the owning ship cruises.
    FireResult result = CELauncher::CanFire(target);
    if (result == FIRE_OK && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        CShip* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsCruiseActive())
            return FIRE_CRUISE;
    }
    return result;
}

CEMineDropper* __cdecl CEMineDropper::Cast(CEquip* equip)
{
    // RVA 0x3a2d0
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_MINE_DROPPER)
        return nullptr;
    return static_cast<CEMineDropper*>(equip);
}

CEMineDropper const* __cdecl CEMineDropper::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast((CEquip*)equip);
}

CECounterMeasureDropper::CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                                                 Archetype::CCounterMeasureDropperArchetype const* archObj,
                                                 bool missionFlag)
    : CELauncher(EQUIP_TYPE_CM_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

CECounterMeasureDropper::CECounterMeasureDropper(CECounterMeasureDropper const& other)
    : CELauncher(other)
{
}

CECounterMeasureDropper::~CECounterMeasureDropper()
{
}

bool CECounterMeasureDropper::Update(float dt, unsigned flags)
{
    // FUN_0629a320: the first scanned missile targeting the owner within m_AIRangeSq fires
    // Notify(INCOMING_MISSILE_DETECTED) and ends the walk. The tail is CELauncher::Update inlined.
    // Retail loads the bit from the exported constant CObject::NO_COUNTERMEASURE_AI (0629a33a
    // `test [0639e538h],ecx`); the volatile read keeps the load, which link-time optimisation
    // would otherwise replace by the constant's value.
    if (IsFunctioning() &&
        (flags & *reinterpret_cast<unsigned int const volatile*>(&CObject::NO_COUNTERMEASURE_AI)) == 0)
    {
        Archetype::CCounterMeasureDropperArchetype const* cmArch = static_cast<Archetype::CCounterMeasureDropperArchetype const*>(m_Arch);
        if (cmArch->m_AIRangeSq > 0.0f)
        {
            // FindFirst's result is used as the scanner with no cast and no null test.
            CEScanner const* scanner = static_cast<CEScanner const*>(m_Owner->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
            for (int index = 0; index < scanner->m_Scans.m_Count; ++index)
            {
                CWatchable const* watched = scanner->m_Scans.m_Entries[index].Target();
                if (watched == nullptr)
                    continue;
                // Retail tests the adjusted pointer (IObjRW's Watchable base is at +8).
                IObjRW* tracked = reinterpret_cast<IObjRW*>(((char*)watched - 8));
                if (tracked == nullptr)
                    continue;

                unsigned kind = 0;                  // retail leaves the slot unset before the call
                tracked->GetType(kind);
                if (kind != OBJ_GUIDED)
                    continue;

                IObjRW* subObj = nullptr;
                tracked->GetTarget(subObj);
                if (subObj == nullptr)
                    continue;
                if (subObj->GetID() != m_Owner->m_ID)
                    continue;

                Vector shipPos;
                GetCenterOfMass(shipPos);
                Vector const& trackedPos = tracked->GetPosition();

                // Kept on the x87 stack, summed as (dz^2 + dy^2) + dx^2.
                double const dx = (double)trackedPos.x - shipPos.x;
                double const dy = (double)trackedPos.y - shipPos.y;
                double const dz = (double)trackedPos.z - shipPos.z;
                if (dz * dz + dy * dy + dx * dx < cmArch->m_AIRangeSq)
                {
                    Notify(INotify::INCOMING_MISSILE_DETECTED, nullptr);
                    break;
                }
            }
        }
    }

    return CELauncher::Update(dt, flags);
}

CECounterMeasureDropper* __cdecl CECounterMeasureDropper::Cast(CEquip* equip)
{
    // RVA 0x3a4a0
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CM_DROPPER)
        return nullptr;
    return static_cast<CECounterMeasureDropper*>(equip);
}

CECounterMeasureDropper const* __cdecl CECounterMeasureDropper::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast((CEquip*)equip);
}

Archetype::CMineDropperArchetype const* CEMineDropper::MineDropperArch()
{
    return static_cast<Archetype::CMineDropperArchetype const*>(m_Arch);
}

Archetype::CMineArchetype const* CEMineDropper::MineArch()
{
    // RVA 0x369c0 (ICF-shared).
    return static_cast<Archetype::CMineArchetype const*>(m_Projectile);
}

Archetype::CCounterMeasureDropperArchetype const* CECounterMeasureDropper::CounterMeasureDropperArch()
{
    return static_cast<Archetype::CCounterMeasureDropperArchetype const*>(m_Arch);
}

Archetype::CCounterMeasureArchetype const* CECounterMeasureDropper::CounterMeasureArch()
{
    // RVA 0x369c0 (ICF-shared).
    return static_cast<Archetype::CCounterMeasureArchetype const*>(m_Projectile);
}
