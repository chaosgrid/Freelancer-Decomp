// CECloakingDevice: the cloaking device equipment.
//
// Declared in common_cequip.h; shared helpers are in common_cequip_internal.h.
//
// Retail: Common.dll, class CECloakingDevice.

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

CECloakingDevice::CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                                   Archetype::CCloakingDeviceArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_CLOAK, ownerObj, equipID, archObj, missionFlag)
    , m_FadeTarget(0)
    , m_BaselineState(0)
{
    // FUN_06294460. The pad bytes +0x52/+0x53 are not written; the timer is set only by
    // Activate and then overwritten with m_CloakOutTime.
    CECloakingDevice::Activate(true);
    m_CloakTimer = CloakArch()->m_CloakOutTime;
}

CECloakingDevice::CECloakingDevice(CECloakingDevice const& other)
    : CAttachedEquip(other)
    , m_CloakTimer(other.m_CloakTimer)
    , m_FadeTarget(other.m_FadeTarget)
    , m_BaselineState(other.m_BaselineState)
{
    // RVA 0x32fb0. The pad bytes +0x52/+0x53 are not copied.
}

CECloakingDevice::~CECloakingDevice()
{
    // RVA 0x34520: the non-virtual CExternalEquip::Destroy(); ~CAttachedEquip does the rest.
    CExternalEquip::Destroy();
}

bool CECloakingDevice::Update(float dt, unsigned flags)
{
    // FUN_06294660. The fade compare uses the unrounded sum (x87); only a strictly greater,
    // ordered sum settles the fade. The tail is CAttachedEquip::Update inlined.
    if (!IsDestroyed() && m_FadeTarget != m_BaselineState)
    {
        Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
        float const total = (m_FadeTarget != 0) ? cloakingArch->m_CloakOutTime : cloakingArch->m_CloakInTime;
        double const elapsed = (double)dt + (double)m_CloakTimer;
        m_CloakTimer = (float)elapsed;
        if (elapsed > total)
        {
            m_BaselineState = m_FadeTarget;
            m_CloakTimer = 0.0f;
        }
        if (m_Owner != nullptr)
            m_Owner->m_CloakPercent = (float)CloakPercent();
    }
    if (IsDestroyed() && m_Debris != nullptr)
        return true;
    return CExternalEquip::Update(dt, flags);
}

bool CECloakingDevice::Activate(bool active)
{
    // FUN_06294770. Mid-fade, the timer is rescaled from the unrounded cloak_percent (x87).
    if (IsActive() == active)
        return active;

    bool const result = CEquip::Activate(active);
    unsigned char const newFadeTarget = this->m_Active; // CEquip::bActive, post-toggle
    unsigned char const oldFadeTarget = m_FadeTarget;
    if (oldFadeTarget == newFadeTarget)
        return result;
    if (oldFadeTarget == m_BaselineState)
    {
        m_FadeTarget = newFadeTarget;
        m_CloakTimer = 0.0f;
        return result;
    }
    Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
    double const frac = CloakPercent();
    if (oldFadeTarget != 0)
        m_CloakTimer = (float)((1.0 - frac) * (double)cloakingArch->m_CloakInTime);
    else
        m_CloakTimer = (float)(frac * (double)cloakingArch->m_CloakOutTime);
    m_FadeTarget = newFadeTarget;
    return result;
}

double CECloakingDevice::CloakPercent() const
{
    // FUN_062945d0. A fade time not greater than 0.001 (or NaN) counts as instant. The result
    // is left unrounded (x87).
    if (m_FadeTarget == m_BaselineState)
        return (m_BaselineState != 0) ? 1.0f : 0.0f;
    Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
    if (m_FadeTarget != 0)
    {
        if (cloakingArch->m_CloakOutTime > 0.001)
            return (double)m_CloakTimer / (double)cloakingArch->m_CloakOutTime;
        return 1.0f;
    }
    double frac = 0.0f;
    if (cloakingArch->m_CloakInTime > 0.001)
        frac = (double)m_CloakTimer / (double)cloakingArch->m_CloakInTime;
    return 1.0 - frac;
}

Archetype::CCloakingDeviceArchetype const* CECloakingDevice::CloakArch() const
{
    return static_cast<Archetype::CCloakingDeviceArchetype const*>(m_Arch);
}

CECloakingDevice* __cdecl CECloakingDevice::Cast(CEquip* equip)
{
    // RVA 0x34860
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CLOAK)
        return nullptr;
    return static_cast<CECloakingDevice*>(equip);
}

CECloakingDevice const* __cdecl CECloakingDevice::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}
