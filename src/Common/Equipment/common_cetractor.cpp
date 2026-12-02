// CETractor: the tractor beam equipment that pulls loot in.
//
// The individual arms are TractorArm, in common_tractorarm.cpp. Declared in common_cequip.h;
// shared helpers are in common_cequip_internal.h.
//
// Retail: Common.dll, class CETractor.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"     // Acquire3DMathEngine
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

namespace
{
// Owner ship's world Transform (EngineObject Orientation @ +0x08 followed by m_WorldPosition @
// +0x2c) composed with the hardpoint-local m_HPXform via CI3DMathEngine::MulTransform (slot 0x1c).
// FUN_0629de50 and the identical inline code in FUN_0629e730/0629e660/0629df20. Shared by
// CETractor::GetSourcePos/CanSeeTarget/VerifyTarget and, via GetSourcePos, TractorArm
// (which cannot reach the protected m_HPXform). Retail tests neither the owner nor the engine.
Transform ResolveTractorSourceXform(CEqObj const* owner, Transform const& localXform)
{
    Transform const* ownerXform =
        reinterpret_cast<Transform const*>((reinterpret_cast<unsigned char const*>(owner) + offsetof(CEngineObject, m_Orientation)));

    Transform result;
    Acquire3DMathEngine()->MulTransform(result, *ownerXform,
                                        localXform);   // +0x1C
    return result;
}
}  // namespace

CETractor::CETractor(CShip* ownerObj, unsigned short equipID, Archetype::CTractorArchetype const* archObj,
                     bool missionFlagIn)
    : CInternalEquip(EQUIP_TYPE_TRACTOR, ownerObj, equipID, archObj, missionFlagIn)
    , m_Arms()
{
    static_assert(offsetof(CETractor, m_Arms) == 0x50, "CETractor+0x50 arm vector");

    // FUN_0629e030. Identity unless Owner is a ship (m_ObjectClass & 0x503) with a m_HPTractorSource
    // hardpoint, which then supplies the ship-space Transform. Retail does not test the archetype
    // or hardpoint name; on failure it rewrites the same identity.
    m_HPXform.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    m_HPXform.translation = Vector{0.0f, 0.0f, 0.0f};

    if (ownerObj == nullptr || !IsObjectClass(ownerObj, CObject::CLASS_SHIP))
        return;

    Archetype::CShipArchetype const* shipArch = static_cast<Archetype::CShipArchetype const*>(ownerObj->m_Archetype);
    long discardHandle = 0;
    HardpointInfo info;
    if (FindHardpointPS(ownerObj->m_EngineInstanceID, shipArch->m_HPTractorSource.m_Value,
                         discardHandle, info))
    {
        m_HPXform.rotation = info.orient;
        m_HPXform.translation = info.position;
    }
}

CETractor::CETractor(CETractor const& other)
    : CInternalEquip(other)
    , m_HPXform(other.m_HPXform)
    , m_Arms(other.m_Arms)
{
    // FUN_0629d9a0. Retail's inlined vector<TractorArm> copy is TractorArm(TractorArm const&)
    // per arm. Quirk kept: each copied arm's Owner still points at the source CETractor.
}

CETractor::~CETractor()
{
    // FUN_0629e170. CEquip::Destroy, then the inlined ~vector<TractorArm> (the Arms member's
    // destructor here), which runs before ~CInternalEquip as in retail.
    CEquip::Destroy();
}

// FUN_0629e440. IsFunctioning is vtable+0xc, Activate vtable+0x30.
bool CETractor::Update(float dt, unsigned flags)
{
    if (IsFunctioning())
    {
        int activeCount = 0;
        for (std::vector<TractorArm>::iterator it = m_Arms.begin(); it != m_Arms.end(); ++it)
        {
            it->Update(dt);
            if (it->GetMode() != TractorArm::MODE_OFF)
                ++activeCount;
        }
        if (activeCount == 0)
            Activate(false);
    }
    return CEquip::Update(dt, flags);
}

// FUN_0629e790
float CETractor::GetRange() const
{
    return static_cast<Archetype::CTractorArchetype const*>(EquipArch())->m_MaxLength;
}

int CETractor::CountActiveArms() const
{
    // FUN_0629e240
    int count = 0;
    for (std::vector<TractorArm>::const_iterator it = m_Arms.begin(); it != m_Arms.end(); ++it)
        if (it->GetMode() != TractorArm::MODE_OFF)
            ++count;
    return count;
}

TractorFailureCode CETractor::AddTarget(CLoot* target)
{
    // FUN_0629e270. On a verify failure Notify(TRACTOR_TARGET_REJECTED) gets the address of the
    // failure code (retail reuses the dead param_1 slot for it), not the CLoot.
    TractorFailureCode code = VerifyTarget(target);
    if (code != TRACTOR_OK)
    {
        Notify(INotify::TRACTOR_TARGET_REJECTED, &code);
        return code;
    }

    TractorArm* slot = nullptr;
    for (std::vector<TractorArm>::iterator it = m_Arms.begin(); it != m_Arms.end(); ++it)
    {
        if (it->GetMode() == TractorArm::MODE_OFF)
        {
            slot = &*it;
            break;
        }
    }

    if (slot == nullptr)
    {
        // Retail's VC6 vector insert helper FUN_0629e840.
        m_Arms.insert(m_Arms.end(), 1, TractorArm(this));
        slot = &m_Arms.back();
    }

    slot->SetTarget(target);

    if (!IsActive())
        Activate(true);

    return TRACTOR_OK;
}

void CETractor::RemoveTarget(unsigned targetID)
{
    // FUN_0629e3d0
    int remainingActive = 0;
    for (std::vector<TractorArm>::iterator it = m_Arms.begin(); it != m_Arms.end(); ++it)
    {
        if (it->GetMode() == TractorArm::MODE_OFF)
            continue;
        CLoot* target = it->GetTarget();
        if (target == nullptr || target->GetID() != targetID)
        {
            ++remainingActive;
        }
        else
        {
            it->TurnOff();
        }
    }
    if (remainingActive == 0)
        Activate(false);
}

TractorFailureCode CETractor::VerifyTarget(CLoot const* target) const
{
    // FUN_0629e4a0
    if (target == nullptr || target->m_Units == 0)
        return TRACTOR_NO_CONTENTS;

    Vector const sourcePos = GetSourcePos();
    Vector const delta{target->m_WorldPosition.x - sourcePos.x, target->m_WorldPosition.y - sourcePos.y,
                        target->m_WorldPosition.z - sourcePos.z};
    // Range 0 means unlimited. Float deltas, x87 sum order (y^2 + z^2) + x^2; out of range only
    // when Range^2 is strictly below (unordered passes).
    float const range = GetRange();
    if (range != 0.0f)
    {
        double const distSq = (double)delta.y * delta.y + (double)delta.z * delta.z +
                              (double)delta.x * delta.x;
        if ((double)range * range < distSq)
            return TRACTOR_OUT_OF_RANGE;
    }

    // Retail calls the accessors below on ShipOwner and reads the contents archetype with no
    // null test.
    CShip* const shipOwner = ObjectCast<CShip>(m_Owner, CObject::CLASS_SHIP);

    Archetype::CEquipmentArchetype const* contentsArch = target->ContentsArch();   // [Target+0xec]
    // Only a positive volume is tested; full only when the unrounded remainder is strictly below.
    float const volume = contentsArch->m_Volume;
    if (volume > 0.0f && shipOwner->GetCargoHoldRemaining() < volume)
        return TRACTOR_CARGO_FULL;

    switch (contentsArch->GetClassType())
    {
    case Archetype::A_CLASS_REPAIR_KIT:
        if (shipOwner->GetRepairKitCapacityRemaining() == 0)
            return TRACTOR_REPAIR_KIT_FULL;
        break;
    case Archetype::A_CLASS_SHIELD_BATTERY:
        if (shipOwner->GetShieldBatteryCapacityRemaining() == 0)
            return TRACTOR_SHIELD_BATT_FULL;
        break;
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
    case Archetype::A_CLASS_COUNTER_MEASURE:
        if (shipOwner->GetAmmoCapacityRemaining(contentsArch) == 0)
            return TRACTOR_AMMO_FULL;
        break;
    default:
        break;
    }

    return TRACTOR_OK;
}

Vector CETractor::GetSourcePos() const
{
    // FUN_0629e730
    return ResolveTractorSourceXform(m_Owner, m_HPXform).translation;
}

bool CETractor::CanSeeTarget(CLoot const* target) const
{
    // FUN_0629e660. A range check only, no line-of-sight raycast. Unlike VerifyTarget the
    // differences stay unrounded in double and the sum order is (dz^2 + dy^2) + dx^2.
    Vector const sourcePos = GetSourcePos();
    double const dx = (double)target->m_WorldPosition.x - sourcePos.x;
    double const dy = (double)target->m_WorldPosition.y - sourcePos.y;
    double const dz = (double)target->m_WorldPosition.z - sourcePos.z;
    float const range = GetRange();
    if (range != 0.0f && (double)range * range < dz * dz + dy * dy + dx * dx)
        return false;
    return true;
}

TractorArm const* CETractor::GetTractorArm(unsigned targetID) const
{
    // FUN_0629e7a0
    for (std::vector<TractorArm>::const_iterator it = m_Arms.begin(); it != m_Arms.end(); ++it)
    {
        CLoot* target = it->GetTarget();
        if (target != nullptr && target->GetID() == targetID)
            return &*it;
    }
    return nullptr;
}

Archetype::CTractorArchetype const* CETractor::TractorArch() const
{
    return static_cast<Archetype::CTractorArchetype const*>(m_Arch);
}

CETractor* __cdecl CETractor::Cast(CEquip* equip)
{
    // FUN_0629e7e0
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_TRACTOR)
        return nullptr;
    return static_cast<CETractor*>(equip);
}

CETractor const* __cdecl CETractor::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}
