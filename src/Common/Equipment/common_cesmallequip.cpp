// The small equipment classes: CEArmor, CECargoPod, CERepairDroid and CETradeLaneEquip.
//
// Declared in common_cequip.h; shared helpers are in common_cequip_internal.h.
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
#include "Equipment/common_cequip_internal.h"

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

CEArmor::~CEArmor()
{
    // RVA 0x351d0: the non-virtual CEquip::Destroy().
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

CECargoPod::~CECargoPod()
{
    // RVA 0x358f0: EmptyPod inlined, then the non-virtual CExternalEquip::Destroy().
    EmptyPod();
    CExternalEquip::Destroy();
}

// RVA 0x35980; no null test.
void CECargoPod::FillPod(CECargo* cargoObj)
{
    m_Cargo = cargoObj;
    cargoObj->m_CargoPod = this;
}

void CECargoPod::EmptyPod()
{
    // RVA 0x35990
    if (m_Cargo != nullptr)
    {
        m_Cargo->m_CargoPod = nullptr;
        m_Cargo = nullptr;
    }
}

bool CECargoPod::IsLootable() const
{
    // RVA 0x35950
    return m_Cargo != nullptr && m_Cargo->m_Count != 0;
}

CECargoPod* __cdecl CECargoPod::Cast(CEquip* equip)
{
    // RVA 0x359a0
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CARGO_POD)
        return nullptr;
    return static_cast<CECargoPod*>(equip);
}

CECargoPod const* __cdecl CECargoPod::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast((CEquip*)equip);
}

CERepairDroid::CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                             Archetype::CRepairDroidArchetype const* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_REPAIR_DROID, ownerObj, equipID, archObj, missionFlag)
{
    // RVA 0x3fbc0. Deviation: retail leaves HitPts unwritten; the port zeroes it.
    m_HitPts = 0.0f;
}

CERepairDroid::CERepairDroid(CERepairDroid const& other)
    : CInternalEquip(other)
    , m_HitPts(other.m_HitPts)
{
    // RVA 0x34e00
}

CERepairDroid::~CERepairDroid()
{
    // RVA 0x3fbf0: the non-virtual CEquip::Destroy(), so CEquipManager's plain deletes still
    // notify.
    CEquip::Destroy();
}

float CERepairDroid::GetHitPoints() const
{
    // RVA 0x34df0
    return m_HitPts;
}

void CERepairDroid::SetHitPoints(float hit)
{
    // RVA 0x3fc50: the virtual call is Activate(false) (vtable +0x30), not a recursive
    // SetHitPoints as Ghidra suggests.
    m_HitPts = hit;
    if (hit <= 0.0f)
        Activate(false);
}

CERepairDroid* __cdecl CERepairDroid::Cast(CEquip* equip)
{
    // RVA 0x3fc80
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_REPAIR_DROID)
        return nullptr;
    return static_cast<CERepairDroid*>(equip);
}

CERepairDroid const* __cdecl CERepairDroid::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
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

CETradeLaneEquip::~CETradeLaneEquip()
{
    // FUN_06294ef0: the non-virtual CEquip::Destroy.
    CEquip::Destroy();
}

CETradeLaneEquip* __cdecl CETradeLaneEquip::Cast(CEquip* equip)
{
    // FUN_0629fca0, shared by both overloads.
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_TRADE_LANE)
        return nullptr;
    return static_cast<CETradeLaneEquip*>(equip);
}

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
    // RVA 0x35220
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ARMOR)
        return nullptr;
    return static_cast<CEArmor*>(equip);
}

CEArmor const* __cdecl CEArmor::Cast(CEquip const* equip)
{
    return Cast((CEquip*)equip);
}

void CECargoPod::Destroy()
{
    // RVA 0x35970
    CExternalEquip::Destroy();
}

CECargo const* CECargoPod::GetContents() const
{
    // RVA 0x369c0 (ICF-shared).
    return m_Cargo;
}
