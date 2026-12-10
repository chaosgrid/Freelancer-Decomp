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
#include "EquipInternal.h"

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

// Retail: 0x06295380
CECargo::CECargo(CECargo const& other)
    : CInternalEquip(other)
    , m_CargoPod(other.m_CargoPod)
    , m_HitPts(other.m_HitPts)
    , m_Count(other.m_Count)
{
}

// Retail: 0x062954b0
CECargo::~CECargo()
{
    // The same pod unlink as Destroy(), then the non-virtual CEquip::Destroy().
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

// Retail: 0x062957e0
bool CECargo::IsDestroyed() const
{
    if (m_Count != 0)
        return CEquip::IsDestroyed();
    return true;
}

// Retail: 0x062957f0
void CECargo::Destroy()
{
    // EmptyPod() clears both sides of the link.
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

// Retail: 0x06295510
void CECargo::Init(float healthFrac, unsigned stackCount, CacheString const& hardpoint)
{
    m_HitPts = GetMaxHitPoints() * healthFrac;
    m_Count = stackCount;

    char const* hp = hardpoint.Value;
    if (hp[0] == '\0')
        return;
    if (CallDacomStricmp(hp, EquipDesc::CARGO_BAY_HP_NAME.Value) == 0)
        return;

    // The first connected cargo pod on Hp; the walk ends at the first equip the cast rejects.
    EquipTraverser walk(EQUIP_TYPE_CARGO_POD);
    CECargoPod* pod = CECargoPod::Cast(m_Owner->GetEquipManager().Traverse(walk));
    while (pod != nullptr)
    {
        if (pod->IsConnected() && CallDacomStricmp(pod->GetParentHPName().Value, hp) == 0)
        {
            m_CargoPod = pod;
            pod->FillPod(this);
            break;
        }
        pod = CECargoPod::Cast(m_Owner->GetEquipManager().Traverse(walk));
    }

    if (m_CargoPod != nullptr)
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: %s cannot find a cargo pod attached to hardpoint %s for %s.",
          g_CECargoSource, 0x39, IdentifyEquipment(), hp,
          m_Owner->GetArchetype()->Nickname.GetString());
}

// Retail: 0x06295630
void CECargo::AddToStack(unsigned amount, float healthFrac)
{
    // GetRelativeHealth is used unrounded. NaN takes the `!(x < 1)` branch.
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

// Retail: 0x062956d0
void CECargo::RemoveFromStack(unsigned amount)
{
    if (m_Count < amount)
        m_Count = 0;
    else
        m_Count -= amount;
    SetHitPoints(GetMaxHitPoints());
}

// Retail: 0x06295810
float CECargo::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x06295820
void CECargo::SetHitPoints(float hit)
{
    // Overrides the base CEquip no-op.
    m_HitPts = hit;
}

// Retail: 0x06295750
bool CECargo::GetEquipDesc(EquipDesc& desc) const
{
    // Unlike CEquip::GetEquipDesc: fails on m_Count == 0, not equipped, the hardpoint from
    // the linked pod (else internal). No m_Arch null test; the health is
    // m_HitPts / m_Arch->HitPts, not the virtual GetRelativeHealth.
    if (m_Count == 0)
        return false;
    desc.SetArchID(m_Arch->GetID());
    desc.SetID(m_ID);
    desc.SetStatus(m_HitPts / m_Arch->HitPts);
    desc.Count = (int)m_Count;
    desc.SetEquipped(false);
    desc.Mission = m_Mission;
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
    return m_Count;
}

void CECargo::SetCount(unsigned newCount)
{
    m_Count = newCount;
}

// Retail: 0x06295710
float CECargo::GetDecayDamagePerSecond() const
{
    // No m_Arch null test.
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
    return Cast((CEquip*)equip);
}

// Retail: 0x06295740
unsigned CECargo::GetType() const
{
    return EQUIP_TYPE_CARGO;
}

// Retail: 0x0629d880
CECargoPod const* CECargo::GetContainer() const
{
    return m_CargoPod;
}
