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

// Retail: 0x06296af0
CEMineDropper::CEMineDropper(CEMineDropper const& other)
    : CELauncher(other)
{
}

CEMineDropper::~CEMineDropper()
{
    // The work is in ~CELauncher.
}

// Retail: 0x0629a270
FireResult CEMineDropper::CanFire(Vector const& target) const
{
    // No mine drops while the owning ship cruises.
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
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_MINE_DROPPER)
        return nullptr;
    return static_cast<CEMineDropper*>(equip);
}

CEMineDropper const* __cdecl CEMineDropper::Cast(CEquip const* equip)
{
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

// Retail: 0x06296bb0
CECounterMeasureDropper::~CECounterMeasureDropper()
{
}

// Retail: 0x0629a320
bool CECounterMeasureDropper::Update(float dt, unsigned flags)
{
    // The first scanned missile targeting the owner within AIRangeSq fires
    // Notify(INCOMING_MISSILE_DETECTED) and ends the walk. The tail is CELauncher::Update.
    // As in the original, the bit is loaded from the exported constant
    // CObject::NO_COUNTERMEASURE_AI; the volatile read keeps the load, which link-time
    // optimisation would otherwise replace by the constant's value.
    if (IsFunctioning() &&
        (flags & *reinterpret_cast<unsigned int const volatile*>(&CObject::NO_COUNTERMEASURE_AI)) == 0)
    {
        Archetype::CCounterMeasureDropperArchetype const* cmArch = static_cast<Archetype::CCounterMeasureDropperArchetype const*>(m_Arch);
        if (cmArch->AIRangeSq > 0.0f)
        {
            // FindFirst's result is used as the scanner with no cast and no null test.
            CEScanner const* scanner = static_cast<CEScanner const*>(m_Owner->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
            for (int index = 0; index < scanner->Scans.GetCount(); ++index)
            {
                // Retail tests the watched pointer and the object it converts to.
                IObjRW* tracked = WatchedObject(scanner->Scans.GetEntries()[index]);
                if (tracked == nullptr)
                    continue;

                unsigned kind = 0;                  // the original leaves it unset
                tracked->GetType(kind);
                if (kind != OBJ_GUIDED)
                    continue;

                IObjRW* subObj = nullptr;
                tracked->GetTarget(subObj);
                if (subObj == nullptr)
                    continue;
                if (subObj->GetID() != m_Owner->GetID())
                    continue;

                Vector shipPos;
                GetCenterOfMass(shipPos);
                Vector const& trackedPos = tracked->GetPosition();

                // Summed unrounded (x87) as (dz^2 + dy^2) + dx^2.
                double const dx = (double)trackedPos.x - shipPos.x;
                double const dy = (double)trackedPos.y - shipPos.y;
                double const dz = (double)trackedPos.z - shipPos.z;
                if (dz * dz + dy * dy + dx * dx < cmArch->AIRangeSq)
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
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CM_DROPPER)
        return nullptr;
    return static_cast<CECounterMeasureDropper*>(equip);
}

CECounterMeasureDropper const* __cdecl CECounterMeasureDropper::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}

// Retail: 0x0629fb90
Archetype::CMineDropperArchetype const* CEMineDropper::MineDropperArch()
{
    return static_cast<Archetype::CMineDropperArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CMineArchetype const* CEMineDropper::MineArch()
{
    return static_cast<Archetype::CMineArchetype const*>(GetProjectile());
}

// Retail: 0x0629fb90
Archetype::CCounterMeasureDropperArchetype const* CECounterMeasureDropper::CounterMeasureDropperArch()
{
    return static_cast<Archetype::CCounterMeasureDropperArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CCounterMeasureArchetype const* CECounterMeasureDropper::CounterMeasureArch()
{
    return static_cast<Archetype::CCounterMeasureArchetype const*>(GetProjectile());
}
