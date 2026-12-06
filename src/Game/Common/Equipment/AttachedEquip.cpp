// CAttachedEquip: external equipment that is mounted on a hardpoint of its owner through an
// attachment object (launchers, shields, thrusters, cargo pods and the cloaking device derive
// from it).
//
// Declared in Equip.h; helpers shared with the sibling Equipment files are in
// EquipInternal.h (namespace CmnCequip).
//
// Retail: Common.dll, Common\CAttachedEquip.cpp.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"     // Acquire3DMathEngine
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"     // ComputeExplosiveImpulses (Disconnect)
#include "Common/PhyArch.h"  // PhyArch::Part (Connect)
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <algorithm>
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
    const int FATE_STAY = 1;
    const int FATE_DEBRIS = 2;
} // namespace

CAttachedEquip::CAttachedEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CExternalEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
    m_Attachment = nullptr;
    m_Debris = nullptr;
    m_HitPts = 0.0f;
    m_Fate = FATE_STAY;
    m_BoundsValid = 0;
    m_BoundRadius = 0.0f;
    m_BoundCenter.x = 0.0f;
    m_BoundCenter.y = 0.0f;
    m_BoundCenter.z = 0.0f;
    // Arch->load() with no null test, then the non-virtual CEquip::GetMaxHitPoints. The pad
    // bytes +0x39..+0x3b are not written.
    m_Arch->Load();
    m_HitPts = CEquip::GetMaxHitPoints();
}

CAttachedEquip::CAttachedEquip(CAttachedEquip const& other)
    : CExternalEquip(other)
    , m_Attachment(other.m_Attachment)
    , m_Debris(other.m_Debris)
    , m_HitPts(other.m_HitPts)
    , m_Fate(other.m_Fate)
    , m_BoundsValid(other.m_BoundsValid)
    , m_BoundRadius(other.m_BoundRadius)
    , m_BoundCenter(other.m_BoundCenter)
{
    // RVA 0x32a70: a raw field copy, no AddRef on Attachment/Debris/Arch. Only the +0x38 byte
    // is copied; the pad bytes +0x39..+0x3b are not.
}

CAttachedEquip::~CAttachedEquip()
{
    // FUN_06293160
    if (m_Debris != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CAttachedEquipSource, 0x22,
              "Deleting equipment with un-retrieved debris object!");
        m_Debris->Release();
        m_Debris = nullptr;
    }
    if (m_Attachment != nullptr)
        delete m_Attachment;
    m_Arch->Release();
}

int CAttachedEquip::GetToughness() const
{
    // RVA 0x33200; no null check.
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch)->m_Toughness;
}

bool CAttachedEquip::Update(float dt, unsigned flags)
{
    // FUN_06293210: destroyed with un-retrieved debris -> true.
    if (IsDestroyed() && m_Debris != nullptr)
        return true;
    return CExternalEquip::Update(dt, flags);
}

float CAttachedEquip::GetHitPoints() const
{
    return m_HitPts;
}

void CAttachedEquip::SetHitPoints(float hit)
{
    m_HitPts = hit;
}

// RVA 0xc75d0
void CAttachedEquip::SetFate(DamageEntry::SubObjFate fateValue)
{
    m_Fate = (int)(fateValue);
}

bool CAttachedEquip::IsConnected() const
{
    if (!CExternalEquip::IsConnected() || m_Attachment == nullptr)
        return false;
    return m_Attachment->GetRootIndex() != -1;
}

bool CAttachedEquip::Connect(char const* hpName)
{
    // FUN_062932a0. No null tests on HpName, the parent's user data or its part.
    if (!CExternalEquip::Connect(hpName))
        return false;

    unsigned long const hpCRC = DACOM_CRC::GetCRC32(hpName);
    CObject* const parent = (CObject*)(
        DALib::g_Engine->GetInstanceUserData(GetConnectionIndex()));
    // A parent part whose hardpoint id list holds the CRC makes this a non-physical attachment.
    PhyArch::Part const* const part = parent->GetPhyPart();
    if (part != nullptr &&
        std::find(part->m_HardpointIDs.begin(), part->m_HardpointIDs.end(), hpCRC) !=
            part->m_HardpointIDs.end())
    {
        m_Attachment = new CNonPhysAttachment();
    }
    else
    {
        m_Attachment = new CPhysAttachment();
    }
    return m_Attachment->Connect(this);
}

void CAttachedEquip::Disconnect()
{
    // FUN_06293380
    if (IsConnected())
    {
        if (m_Fate == FATE_DEBRIS)
        {
            Vector parentPush;
            Vector childPush;
            Vector point;
            ComputeExplosiveImpulses(GetRootIndex(), parentPush, childPush, point);
            Archetype::CAttachedEquipmentArchetype const* attachedArch =
                static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch);
            parentPush.x = parentPush.x * attachedArch->m_ParentImpulse; // Arch+0x7c
            parentPush.y = parentPush.y * attachedArch->m_ParentImpulse;
            parentPush.z = parentPush.z * attachedArch->m_ParentImpulse;
            childPush.x = childPush.x * attachedArch->m_ChildImpulse;    // Arch+0x78
            childPush.y = childPush.y * attachedArch->m_ChildImpulse;
            childPush.z = childPush.z * attachedArch->m_ChildImpulse;
            m_Debris = m_Attachment->Disconnect(this, true);
            if (m_Debris != nullptr)
            {
                if (m_Debris->GetBodyPtr() != nullptr)
                    PhySys::AddImpulseAtPoint(m_Debris, childPush, point);
                m_Owner->Notify(INotify::EQUIP_SEPARATED, this);
            }
            if (m_Owner->GetBodyPtr() != nullptr)
                PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
        }
        else if (m_Fate != FATE_STAY)
        {
            m_Owner->Notify(INotify::EQUIP_DETACHED_IN_PLACE, this);
            m_Attachment->Disconnect(this, false);
            // Retail (RVA 0x33380) warns for every fate but 3 and 4, including 5, which
            // Server.dll's destroy_hp_attachment fuse writes for "fate = loot" and which
            // CArchGroup::Destroy (0x062a0450) accepts with 3 and 4. The port treats 5 as
            // known too; the detach in place is the same either way.
            if (m_Fate != 3 && m_Fate != 4 && m_Fate != 5)
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CAttachedEquipSource, 0xd1,
                      "Disconnecting equipment with FATE_UNKNOWN, using FATE_DISAPPEAR");
        }
        if (m_Attachment != nullptr)
            delete m_Attachment;
        m_Attachment = nullptr;
    }
    CExternalEquip::Disconnect();
}

long CAttachedEquip::GetRootIndex() const
{
    if (!IsConnected())
        return -1;
    return m_Attachment->GetRootIndex();
}

bool CAttachedEquip::GetVelocity(Vector& out) const
{
    // RVA 0x334e0
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsConnected())
        return false;
    CObject* owner = m_Attachment->GetPhysicsOwner();
    if (owner == nullptr)
        return false;
    out = owner->GetVelocity();
    return true;
}

void CAttachedEquip::ComputeBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // FUN_06293740: the root instance's extent.
    long root = GetRootIndex();
    DALib::g_Engine->GetInstanceExtent(root, 0, &outRadius,
                                     &outCenter);
}

bool CAttachedEquip::GetCenterOfMass(Vector& out) const
{
    // FUN_06293570: the lazily cached local center through the root instance's world transform
    // (math engine singleton DAT_063fc114).
    Vector world;
    world.x = 0.0f;
    world.y = 0.0f;
    world.z = 0.0f;
    out = world;
    if (!IsConnected())
        return false;
    if (!m_BoundsValid)
    {
        m_BoundsValid = 1;
        ComputeBoundingSphere(m_BoundRadius, m_BoundCenter);
    }
    long root = m_Attachment->GetRootIndex();
    Transform const* xform = DALib::g_Engine->GetInstanceTransform(root);
    Acquire3DMathEngine()->TransformXform(world, *xform, m_BoundCenter);
    out = world;
    return true;
}

bool CAttachedEquip::GetRadius(float& outRadius) const
{
    // FUN_06293650: the same lazy cache; the radius is not transformed.
    if (!IsConnected())
        return false;
    if (!m_BoundsValid)
    {
        m_BoundsValid = 1;
        ComputeBoundingSphere(m_BoundRadius, m_BoundCenter);
    }
    outRadius = m_BoundRadius;
    return true;
}

CObject* CAttachedEquip::GetPhysicsOwner() const
{
    if (!IsConnected())
        return nullptr;
    return m_Attachment->GetPhysicsOwner();
}

bool CAttachedEquip::IsInstOnEquip(long instIndex) const
{
    // RVA 0x336a0: the virtual GetRootIndex is called again for IsDescendant.
    if (instIndex == -1)
        return false;
    if (instIndex == GetRootIndex())
        return true;
    return IsDescendant(GetRootIndex(), instIndex);
}

CObject* CAttachedEquip::RetrieveDebrisObject()
{
    CObject* out = m_Debris;
    m_Debris = nullptr;
    return out;
}

CAttachedEquip* __cdecl CAttachedEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & ATTACHED_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CAttachedEquip*>(equip);
}

CAttachedEquip const* __cdecl CAttachedEquip::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

// ============================================================
// Archetype accessors and small retail members restored by name
// ============================================================

// Every leaf *Arch accessor is one ICF-folded body (RVA 0x3fb90): the base Arch field, typed as
// the leaf archetype.
Archetype::CAttachedEquipmentArchetype const* CAttachedEquip::AttachedEquipArch() const
{
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch);
}
