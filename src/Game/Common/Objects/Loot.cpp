// CLoot: the loot object, a crate or commodity floating in space.
//
// Retail: Common.dll, Common\CLoot.cpp.

#include "Common/Object.h"
#include "Common/Constants.h"
#include "Common/Loot.h"
#include "ObjectInternal.h" // CmnCobject::RotateWorldToObjectSpace, GetObjectDBSystemID

#include "Common/PhySys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

// ============================================================================
// CLoot implementation
// ============================================================================

CLoot::CLoot(Class objectClass)
    : CSimple(objectClass)
{
    // FUN_062ac400. The alignment bytes +0xfe/+0xff are not written by retail.
    m_OwnerID = 0;
    m_NameID = 0;
    m_ContentsArch = nullptr;
    m_Units = 0;
    m_ContentsHitPts = 0.0f;
    m_OwnerSafeTime = 0.0f;
    m_Temporary = false;
    Reserved100 = 0;
    m_CanAITractor = true;
    m_TypeBits = 0x10000000;
}

// FUN_0629d530, with CSimple's copy ctor inlined. The alignment bytes +0xfe/+0xff are not
// written by retail.
CLoot::CLoot(CLoot const& other)
    : CSimple(other)
    , m_OwnerID(other.m_OwnerID)
    , m_NameID(other.m_NameID)
    , m_ContentsArch(other.m_ContentsArch)
    , m_Units(other.m_Units)
    , m_ContentsHitPts(other.m_ContentsHitPts)
    , m_OwnerSafeTime(other.m_OwnerSafeTime)
    , m_CanAITractor(other.m_CanAITractor)
    , m_Temporary(other.m_Temporary)
    , Reserved100(other.Reserved100)
{
}

CLoot::~CLoot()
{
}

void CLoot::Init(CreateParms const& parms)
{
    // FUN_062ac460
    m_OwnerID = parms.ownerID;
    if (m_OwnerID != 0)
        m_OwnerSafeTime = g_LootOwnerSafeTime;
    m_NameID = parms.nameID;
    m_ContentsArch = parms.contentsArch;
    m_Units = parms.units;
    m_ContentsHitPts = parms.contentsHitPts;
    m_CanAITractor = parms.canAITractor;
    m_Temporary = parms.temporary;
    CSimple::Init(parms);
}

void CLoot::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062ac4c0. No null test on the container archetype. Name is _itoa(OwnerId, else Id,
    // radix 24). The bytes retail leaves unwritten are zero here.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.linearDamping = PhySys::g_DefaultLinearDamping;
    phy.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
    phy.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
    phy.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
    phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.enableCollisions = 1;
    phy.mass = GetArchetype()->m_Mass;
    phy.systemID = GetObjectDBSystemID(GetObjectDatabase());
    _itoa((int)((m_OwnerID != 0) ? m_OwnerID : GetID()), phy.name, 0x18);
    PhySys::BuildIVPReal(this, phy);

    // No body (+0x54): report and leave the velocity alone. The contents name is fetched first.
    if (GetBodyPtr() == nullptr)
    {
        char const* const contentsName = m_ContentsArch->m_Nickname.GetString();
        char const* const containerName = ContainerArch()->m_Nickname.GetString();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: CLoot::init_physics() failed for %s (containing %s). Verify 'DA_archeytpe' data! NOT ignorable.",
              "E:\\FL\\Scratch\\Source\\Common\\CLoot.cpp", 0x53, containerName, contentsName);
        return;
    }

    PhySys::AddToVelocity(this, velocity);
    // World-space AngularVelocity rotated into object space.
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

int CLoot::Update(float dt, unsigned flags)
{
    // FUN_062ac680. When the owner-safe time lapses, the collision group becomes the loot's own
    // id, so the owner can collide with it.
    UpdateZones(dt, flags);
    if (m_OwnerSafeTime > 0.0f)
    {
        m_OwnerSafeTime -= dt;
        if (m_OwnerSafeTime <= 0.0f)
        {
            char name[8];
            _itoa((int)GetID(), name, 0x18);
            PhySys::SetCollisionGroup(this, name);
        }
    }
    return CObject::Update(dt, flags);
}

void CLoot::SetHitPts(float newHitPts)
{
    // FUN_062ac700. When the loot is its own cargo, ContentsHitPts mirrors HitPts. No null tests.
    if (ContentsArch()->GetID() == ContainerArch()->GetID())
        m_ContentsHitPts = newHitPts;
    CSimple::SetHitPts(newHitPts);
}

unsigned CLoot::GetName() const
{
    // FUN_062ac740. No null test on ContentsArch.
    if (m_NameID != 0)
        return (unsigned)m_NameID;
    return (unsigned)m_ContentsArch->m_IDsName;
}

unsigned CLoot::GetOwner() const
{
    // FUN_0629d470
    return m_OwnerID;
}

unsigned CLoot::GetUnits() const
{
    return m_Units;
}

float CLoot::GetVolume() const
{
    // FUN_0629d4e0. Units is widened as unsigned; no null test on the contents archetype.
    return (float)((double)m_Units * ContentsArch()->m_Volume);
}

float CLoot::GetContentsHitPts() const
{
    return m_ContentsHitPts;
}

void CLoot::SetUnits(unsigned count)
{
    m_Units = count;
}

void CLoot::SetContentsHitPts(float pts)
{
    m_ContentsHitPts = pts;
}

bool CLoot::IsLootTemporary() const
{
    return m_Temporary;
}

bool CLoot::CanAITractor() const
{
    // FUN_0629d510
    return m_CanAITractor;
}

Archetype::CEquipmentArchetype* CLoot::ContentsArch() const
{
    // FUN_0629d490
    return const_cast<Archetype::CEquipmentArchetype*>(m_ContentsArch);
}

Archetype::CEquipmentArchetype* CLoot::ContainerArch() const
{
    // FUN_0629d480, a JMP to the ICF-folded CAsteroid::asteroidarch.
    return static_cast<Archetype::CEquipmentArchetype*>(GetArchetype());
}
