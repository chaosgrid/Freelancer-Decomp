// The small equipment classes: CEArmor, CECargoPod, CERepairDroid and CETradeLaneEquip.
//
// Declared in UtilityEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll.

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

CEArmor::CEArmor(CEqObj* ownerObj, unsigned short equipID, Archetype::CArmorArchetype const* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_ARMOR, ownerObj, equipID, archObj, missionFlag)
{
    Activate(true);
}

CEArmor::CEArmor(CEArmor const& other)
    : CInternalEquip(other)
{
}

// Retail: 0x062951d0
CEArmor::~CEArmor()
{
    // The non-virtual CEquip::Destroy().
    CEquip::Destroy();
}

Archetype::CArmorArchetype const* CEArmor::ArmorArch() const
{
    return static_cast<Archetype::CArmorArchetype const*>(m_Arch);
}

CECargoPod::CECargoPod(CEqObj* ownerObj, unsigned short equipID, Archetype::CCargoPodArchetype const* archObj,
                       bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_CARGO_POD, ownerObj, equipID, archObj, missionFlag)
{
    m_Cargo = nullptr;
    Activate(true);
}

CECargoPod::CECargoPod(CECargoPod const& other)
    : CAttachedEquip(other)
    , m_Cargo(other.m_Cargo)
{
}

// Retail: 0x062958f0
CECargoPod::~CECargoPod()
{
    // EmptyPod, then the non-virtual CExternalEquip::Destroy().
    EmptyPod();
    CExternalEquip::Destroy();
}

// No null test.
// Retail: 0x06295980
void CECargoPod::FillPod(CECargo* cargoObj)
{
    m_Cargo = cargoObj;
    cargoObj->SetCargoPod(this);
}

// Retail: 0x06295990
void CECargoPod::EmptyPod()
{
    if (m_Cargo != nullptr)
    {
        m_Cargo->SetCargoPod(nullptr);
        m_Cargo = nullptr;
    }
}

// Retail: 0x06295950
bool CECargoPod::IsLootable() const
{
    return m_Cargo != nullptr && m_Cargo->GetCount() != 0;
}

CECargoPod* __cdecl CECargoPod::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CARGO_POD)
        return nullptr;
    return static_cast<CECargoPod*>(equip);
}

CECargoPod const* __cdecl CECargoPod::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}

// Retail: 0x0629fbc0
CERepairDroid::CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                             Archetype::CRepairDroidArchetype const* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_REPAIR_DROID, ownerObj, equipID, archObj, missionFlag)
{
    // The original leaves m_HitPts unset; here it starts at zero.
    m_HitPts = 0.0f;
}

CERepairDroid::CERepairDroid(CERepairDroid const& other)
    : CInternalEquip(other)
    , m_HitPts(other.m_HitPts)
{
}

// Retail: 0x0629fbf0
CERepairDroid::~CERepairDroid()
{
    // The non-virtual CEquip::Destroy(), so EquipManager's plain deletes still notify.
    CEquip::Destroy();
}

// Retail: 0x06294df0
float CERepairDroid::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x0629fc50
void CERepairDroid::SetHitPoints(float hit)
{
    m_HitPts = hit;
    if (hit <= 0.0f)
        Activate(false);
}

CERepairDroid* __cdecl CERepairDroid::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_REPAIR_DROID)
        return nullptr;
    return static_cast<CERepairDroid*>(equip);
}

CERepairDroid const* __cdecl CERepairDroid::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}


// ============================================================
// CETradeLaneEquip — tradelane jump equipment
// ============================================================

CETradeLaneEquip::CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                                   Archetype::CTradeLaneEquipArchetype const* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_TRADE_LANE, ownerObj, equipID, archObj, missionFlag)
{
}

CETradeLaneEquip::CETradeLaneEquip(CETradeLaneEquip const& other)
    : CInternalEquip(other)
{
}

// Retail: 0x06294ef0
CETradeLaneEquip::~CETradeLaneEquip()
{
    // The non-virtual CEquip::Destroy.
    CEquip::Destroy();
}

// Retail: 0x0629fca0
CETradeLaneEquip* __cdecl CETradeLaneEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_TRADE_LANE)
        return nullptr;
    return static_cast<CETradeLaneEquip*>(equip);
}

// Retail: 0x0629fca0
CETradeLaneEquip const* __cdecl CETradeLaneEquip::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}

Archetype::CTradeLaneEquipArchetype const* CETradeLaneEquip::TradeLaneArch() const
{
    return static_cast<Archetype::CTradeLaneEquipArchetype const*>(m_Arch);
}

Archetype::CRepairDroidArchetype const* CERepairDroid::RepairDroidArch() const
{
    return static_cast<Archetype::CRepairDroidArchetype const*>(m_Arch);
}

CEArmor* __cdecl CEArmor::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ARMOR)
        return nullptr;
    return static_cast<CEArmor*>(equip);
}

CEArmor const* __cdecl CEArmor::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}

// Retail: 0x06295970
void CECargoPod::Destroy()
{
    CExternalEquip::Destroy();
}

CECargo const* CECargoPod::GetContents() const
{
    return m_Cargo;
}
