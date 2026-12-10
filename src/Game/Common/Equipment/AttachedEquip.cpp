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
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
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
    // m_Arch->Load() with no null test, then the non-virtual CEquip::GetMaxHitPoints.
    m_Arch->Load();
    m_HitPts = CEquip::GetMaxHitPoints();
}

// Retail: 0x06292a70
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
    // A raw field copy, no AddRef on m_Attachment, m_Debris or m_Arch.
}

// Retail: 0x06293160
CAttachedEquip::~CAttachedEquip()
{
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

// Retail: 0x06293200
int CAttachedEquip::GetToughness() const
{
    // No null check.
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch)->Toughness;
}

// Retail: 0x06293210
bool CAttachedEquip::Update(float dt, unsigned flags)
{
    // Destroyed with un-retrieved debris -> true.
    if (IsDestroyed() && m_Debris != nullptr)
        return true;
    return CExternalEquip::Update(dt, flags);
}

// Retail: 0x06293240
float CAttachedEquip::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x06293250
void CAttachedEquip::SetHitPoints(float hit)
{
    m_HitPts = hit;
}

// Retail: 0x063275d0
void CAttachedEquip::SetFate(DamageEntry::SubObjFate fateValue)
{
    m_Fate = (int)(fateValue);
}

// Retail: 0x06293270
bool CAttachedEquip::IsConnected() const
{
    if (!CExternalEquip::IsConnected() || m_Attachment == nullptr)
        return false;
    return m_Attachment->GetRootIndex() != -1;
}

// Retail: 0x062932a0
bool CAttachedEquip::Connect(char const* hpName)
{
    // No null tests on hpName, the parent's user data or its part.
    if (!CExternalEquip::Connect(hpName))
        return false;

    unsigned long const hpCRC = DACOM_CRC::GetCRC32(hpName);
    CObject* const parent = (CObject*)(
        DALib::g_Engine->GetInstanceUserData(GetConnectionIndex()));
    // A parent part whose hardpoint id list holds the CRC makes this a non-physical attachment.
    PhyArch::Part const* const part = parent->PhyPart;
    if (part != nullptr &&
        std::find(part->HardpointIDs.begin(), part->HardpointIDs.end(), hpCRC) !=
            part->HardpointIDs.end())
    {
        m_Attachment = new CNonPhysAttachment();
    }
    else
    {
        m_Attachment = new CPhysAttachment();
    }
    return m_Attachment->Connect(this);
}

// Retail: 0x06293380
void CAttachedEquip::Disconnect()
{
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
            parentPush.x = parentPush.x * attachedArch->ParentImpulse;
            parentPush.y = parentPush.y * attachedArch->ParentImpulse;
            parentPush.z = parentPush.z * attachedArch->ParentImpulse;
            childPush.x = childPush.x * attachedArch->ChildImpulse;
            childPush.y = childPush.y * attachedArch->ChildImpulse;
            childPush.z = childPush.z * attachedArch->ChildImpulse;
            m_Debris = m_Attachment->Disconnect(this, true);
            if (m_Debris != nullptr)
            {
                if (m_Debris->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_Debris, childPush, point);
                m_Owner->Notify(INotify::EQUIP_SEPARATED, this);
            }
            if (m_Owner->BodyPtr != nullptr)
                PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
        }
        else if (m_Fate != FATE_STAY)
        {
            m_Owner->Notify(INotify::EQUIP_DETACHED_IN_PLACE, this);
            m_Attachment->Disconnect(this, false);
            // The original warns for every fate but DISAPPEAR and LOOT, including FUSE_LOOT,
            // which ArchGroup::Destroy accepts with the other two. Here FUSE_LOOT counts as
            // known too; the detach in place is the same either way.
            if (m_Fate != (int)DamageEntry::SubObjFate::DISAPPEAR &&
                m_Fate != (int)DamageEntry::SubObjFate::LOOT &&
                m_Fate != (int)DamageEntry::SubObjFate::FUSE_LOOT)
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CAttachedEquipSource, 0xd1,
                      "Disconnecting equipment with FATE_UNKNOWN, using FATE_DISAPPEAR");
        }
        if (m_Attachment != nullptr)
            delete m_Attachment;
        m_Attachment = nullptr;
    }
    CExternalEquip::Disconnect();
}

// Retail: 0x062936f0
long CAttachedEquip::GetRootIndex() const
{
    if (!IsConnected())
        return -1;
    return m_Attachment->GetRootIndex();
}

// Retail: 0x062934e0
bool CAttachedEquip::GetVelocity(Vector& out) const
{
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

// Retail: 0x06293740
void CAttachedEquip::ComputeBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // The root instance's extent.
    long root = GetRootIndex();
    DALib::g_Engine->GetInstanceExtent(root, 0, &outRadius,
                                     &outCenter);
}

// Retail: 0x06293570
bool CAttachedEquip::GetCenterOfMass(Vector& out) const
{
    // The lazily cached local center through the root instance's world transform.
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

// Retail: 0x06293650
bool CAttachedEquip::GetRadius(float& outRadius) const
{
    // The same lazy cache; the radius is not transformed.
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

// Retail: 0x06293710
CObject* CAttachedEquip::GetPhysicsOwner() const
{
    if (!IsConnected())
        return nullptr;
    return m_Attachment->GetPhysicsOwner();
}

// Retail: 0x062936a0
bool CAttachedEquip::IsInstOnEquip(long instIndex) const
{
    // The virtual GetRootIndex is called again for IsDescendant.
    if (instIndex == -1)
        return false;
    if (instIndex == GetRootIndex())
        return true;
    return IsDescendant(GetRootIndex(), instIndex);
}

// Retail: 0x06293730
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
    return Cast(const_cast<CEquip*>(equip));
}

// ============================================================
// Archetype accessors
// ============================================================

// The base m_Arch field, typed as the leaf archetype.
// Retail: 0x0629fb90
Archetype::CAttachedEquipmentArchetype const* CAttachedEquip::AttachedEquipArch() const
{
    return static_cast<Archetype::CAttachedEquipmentArchetype const*>(m_Arch);
}
