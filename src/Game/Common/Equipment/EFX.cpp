// The effect equipment: CELightEquip, CEAttachedFX and CEInternalFX.
//
// Declared in UtilityEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, classes CELightEquip, CEAttachedFX and CEInternalFX.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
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

// Retail: 0x0629f180
CELightEquip::CELightEquip(CEqObj* ownerObj, unsigned short equipID, Archetype::CLightArchetype const* archObj,
                           bool missionFlag)
    : CExternalEquip(EQUIP_TYPE_LIGHT, ownerObj, equipID, archObj, missionFlag)
{
    // Always-on lights start active (the non-virtual CEquip::Activate).
    if (archObj->AlwaysOn)
        CEquip::Activate(true);
}

CELightEquip::CELightEquip(CELightEquip const& other)
    : CExternalEquip(other)
{
}

// Retail: 0x0629f210
CELightEquip::~CELightEquip()
{
    // The non-virtual CEquip::Destroy(), then the virtual Disconnect.
    CEquip::Destroy();
    Disconnect();
}

CELightEquip* __cdecl CELightEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_LIGHT)
        return nullptr;
    return static_cast<CELightEquip*>(equip);
}

CELightEquip const* __cdecl CELightEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CEAttachedFX::CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                           Archetype::CAttachedFXEquipArchetype const* archObj,
                           bool missionFlag)
    : CExternalEquip(EQUIP_TYPE_ATTACHED_FX, ownerObj, equipID, archObj, missionFlag)
{
}

CEAttachedFX::CEAttachedFX(CEAttachedFX const& other)
    : CExternalEquip(other)
{
}

// Retail: 0x0629f0b0
CEAttachedFX::~CEAttachedFX()
{
    // The non-virtual CEquip::Destroy(), then the virtual Disconnect.
    CEquip::Destroy();
    Disconnect();
}

// Retail: 0x0629f160
CEAttachedFX* __cdecl CEAttachedFX::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ATTACHED_FX)
        return nullptr;
    return static_cast<CEAttachedFX*>(equip);
}

// Retail: 0x0629f160
CEAttachedFX const* __cdecl CEAttachedFX::Cast(CEquip const* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ATTACHED_FX)
        return nullptr;
    return static_cast<CEAttachedFX const*>(equip);
}

// Retail: 0x0629fcc0
CEInternalFX::CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                           Archetype::CInternalFXEquipArchetype const* archObj,
                           bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_INTERNAL_FX, ownerObj, equipID, archObj, missionFlag)
{
    // A non-empty use_animation starts the ambient playback. No null test on the archetype,
    // the owner's archetype or DALib::g_Anim.
    Archetype::CInternalFXEquipArchetype const* const fxArch = archObj;
    char const* const animName = fxArch->UseAnimation.Value;
    if (animName[0] == '\0')
        return;

    m_Anim.Index = DALib::g_Anim->PlayScript(AsOpaqueDword(ownerObj->GetArchetype()->GetScriptIndex()),
                                         ownerObj->GetIndex(),
                                         animName, nullptr, nullptr);
    if (m_Anim.Index == -1)
        return;

    DALib::g_Anim->EvalPlayback(m_Anim.Index, 2, -2.0f, 1.0f, nullptr,
                              AsOpaqueDword(0x3f800000),
                              AsOpaqueDword(0x3f800000), nullptr);
    AnimDB::Add(m_Anim.Index);
}

CEInternalFX::CEInternalFX(CEInternalFX const& other)
    : CInternalEquip(other)
    , m_Anim(other.m_Anim)
{
}

// Retail: 0x0629fda0
CEInternalFX::~CEInternalFX()
{
    // Release a live playback, then the non-virtual CEquip::Destroy.
    if (m_Anim.Index != -1)
    {
        AnimDB::Rem(m_Anim.Index);
        m_Anim.Release();
    }
    CEquip::Destroy();
}

// Retail: 0x0629fe70
void CEInternalFX::Destroy()
{
    // The same release as the destructor.
    if (m_Anim.Index != -1)
    {
        AnimDB::Rem(m_Anim.Index);
        m_Anim.Release();
    }
    CEquip::Destroy();
}

CEInternalFX* __cdecl CEInternalFX::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_INTERNAL_FX)
        return nullptr;
    return static_cast<CEInternalFX*>(equip);
}

CEInternalFX const* __cdecl CEInternalFX::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

Archetype::CLightArchetype const* CELightEquip::LightArch() const
{
    return static_cast<Archetype::CLightArchetype const*>(m_Arch);
}

Archetype::CAttachedFXEquipArchetype const* CEAttachedFX::FXArch() const
{
    return static_cast<Archetype::CAttachedFXEquipArchetype const*>(m_Arch);
}

Archetype::CInternalFXEquipArchetype const* CEInternalFX::InternalFXArch() const
{
    return static_cast<Archetype::CInternalFXEquipArchetype const*>(m_Arch);
}

// Retail: 0x0629f110
void CELightEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    if (!IsConnected())
        return;
    long const groupInst = m_Owner->SubObjIDToInst(subObjID);
    if (groupInst == -1)
        return;
    if (!IsDescendant(groupInst, GetConnectionIndex()))
        return;
    Disconnect();
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}

// Retail: 0x0629f110
void CEAttachedFX::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    if (!IsConnected())
        return;
    long const groupInst = m_Owner->SubObjIDToInst(subObjID);
    if (groupInst == -1)
        return;
    if (!IsDescendant(groupInst, GetConnectionIndex()))
        return;
    Disconnect();
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}
