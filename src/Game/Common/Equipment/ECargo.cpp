// CECargo: the cargo equipment object, a stack of a commodity or item held in the cargo hold.
//
// Declared in Equip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, Common\CECargo.cpp.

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
#include "EquipInternal.h"   // CallDacomStricmp

using namespace CmnCequip;

// Constants local to this file.
namespace
{
    const char g_CECargoSource[] = "E:\\FL\\Scratch\\Source\\Common\\CECargo.cpp";
} // namespace

CECargo::CECargo(CEqObj* ownerObj, unsigned short equipID, Archetype::CEquipmentArchetype const* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_CARGO, ownerObj, equipID, archObj, missionFlag)
{
    m_CargoPod = nullptr;
    m_HitPts = 0.0f;
    m_Count = 0;
    CEquip::Activate(false);   // non-virtual
}

CECargo::CECargo(CECargo const& other)
    : CInternalEquip(other)
    , m_CargoPod(other.m_CargoPod)
    , m_HitPts(other.m_HitPts)
    , m_Count(other.m_Count)
{
}

CECargo::~CECargo()
{
    // RVA 0x354b0: the same pod unlink as Destroy(), then the non-virtual CEquip::Destroy().
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

bool CECargo::IsDestroyed() const
{
    if (m_Count != 0)
        return CEquip::IsDestroyed();
    return true;
}

void CECargo::Destroy()
{
    // RVA 0x357f0: EmptyPod() clears both sides of the link.
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

void CECargo::Init(float healthFrac, unsigned stackCount, CacheString const& hardpoint)
{
    // FUN_06295510
    m_HitPts = GetMaxHitPoints() * healthFrac;
    m_Count = stackCount;

    char const* hp = hardpoint.m_Value;
    if (hp[0] == '\0')
        return;
    if (CallDacomStricmp(hp, EquipDesc::CARGO_BAY_HP_NAME.m_Value) == 0)
        return;

    // The first connected cargo pod on Hp; the walk ends at the first equip the cast rejects.
    EquipTraverser walk(EQUIP_TYPE_CARGO_POD);
    CECargoPod* pod = CECargoPod::Cast(m_Owner->GetMutableEquipManager().Traverse(walk));
    while (pod != nullptr)
    {
        if (pod->IsConnected() && CallDacomStricmp(pod->GetParentHPName().m_Value, hp) == 0)
        {
            m_CargoPod = pod;
            pod->FillPod(this);
            break;
        }
        pod = CECargoPod::Cast(m_Owner->GetMutableEquipManager().Traverse(walk));
    }

    if (m_CargoPod != nullptr)
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: %s cannot find a cargo pod attached to hardpoint %s for %s.",
          g_CECargoSource, 0x39, IdentifyEquipment(), hp,
          m_Owner->GetArchetype()->m_Nickname.GetString());
}

void CECargo::AddToStack(unsigned amount, float healthFrac)
{
    // FUN_06295630. GetRelativeHealth is left unrounded (x87). NaN takes the `!(x < 1)` branch.
    if (!(GetRelativeHealth() < 1.0))
    {
        m_Count += amount;
    }
    else
    {
        if (!(healthFrac < 1.0f))
        {
            m_Count += amount;                            // no SetHitPoints
            return;
        }
        healthFrac = (float)(GetRelativeHealth() + healthFrac);
        if (!(healthFrac < 1.0f))
        {
            m_Count += amount;
            healthFrac -= 1.0f;
        }
        else
        {
            m_Count += amount - 1;
        }
    }
    SetHitPoints(GetMaxHitPoints() * healthFrac);
}

void CECargo::RemoveFromStack(unsigned amount)
{
    if (m_Count < amount)
        m_Count = 0;
    else
        m_Count -= amount;
    SetHitPoints(GetMaxHitPoints());
}

float CECargo::GetHitPoints() const
{
    // RVA 0x35810
    return m_HitPts;
}

void CECargo::SetHitPoints(float hit)
{
    // RVA 0x35820; overrides the base CEquip no-op.
    m_HitPts = hit;
}

bool CECargo::GetEquipDesc(EquipDesc& desc) const
{
    // FUN_06295750. Unlike CEquip::GetEquipDesc: fails on Count == 0, not equipped, the
    // hardpoint from the linked pod (else internal). No Arch null test; the health is the
    // inline HitPts / Arch->HitPts, not the virtual GetRelativeHealth.
    if (m_Count == 0)
        return false;
    desc.SetArchID(m_Arch->GetID());
    desc.SetID(m_ID);
    desc.SetStatus(m_HitPts / m_Arch->m_HitPts);
    desc.m_Count = (int)m_Count;
    desc.SetEquipped(false);
    desc.m_Mission = m_Mission;
    if (m_CargoPod != nullptr)
    {
        desc.SetHardpoint(m_CargoPod->GetParentHPName());
        return true;
    }
    desc.MakeInternal();
    return true;
}

unsigned CECargo::GetCount() const
{
    // RVA 0xdbaf0
    return m_Count;
}

void CECargo::SetCount(unsigned newCount)
{
    // RVA 0xdbae0
    m_Count = newCount;
}

float CECargo::GetDecayDamagePerSecond() const
{
    // FUN_06295710; no Arch null test.
    if (m_Arch->GetClassType() != Archetype::A_CLASS_COMMODITY)
        return 0.0f;
    return static_cast<Archetype::CCommodityArchetype*>(m_Arch)->GetDecayPerSecond();
}

CECargo* __cdecl CECargo::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CARGO)
        return nullptr;
    return static_cast<CECargo*>(equip);
}

CECargo const* __cdecl CECargo::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast((CEquip*)equip);
}

unsigned CECargo::GetType() const
{
    // RVA 0x35740
    return EQUIP_TYPE_CARGO;
}

CECargoPod const* CECargo::GetContainer() const
{
    // RVA 0x3d880 (ICF-shared).
    return m_CargoPod;
}
