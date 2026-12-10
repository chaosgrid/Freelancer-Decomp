// CLoot: the loot object, a crate or commodity floating in space.
//
// Retail: Common.dll, Common\CLoot.cpp.

#include "Common/Object.h"
#include "Common/Constants.h"
#include "Common/Loot.h"
#include "ObjectInternal.h"

#include "Common/PhySys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

// ============================================================================
// CLoot implementation
// ============================================================================

// Retail: 0x062ac400
CLoot::CLoot(Class objectClass)
    : CSimple(objectClass)
{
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

// Retail: 0x0629d530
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

// Retail: 0x062ac460
void CLoot::Init(CreateParms const& parms)
{
    m_OwnerID = parms.OwnerID;
    if (m_OwnerID != 0)
        m_OwnerSafeTime = g_LootOwnerSafeTime;
    m_NameID = parms.NameID;
    m_ContentsArch = parms.ContentsArch;
    m_Units = parms.Units;
    m_ContentsHitPts = parms.ContentsHitPts;
    m_CanAITractor = parms.CanAITractor;
    m_Temporary = parms.Temporary;
    CSimple::Init(parms);
}

// Retail: 0x062ac4c0
void CLoot::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // No null test on the container archetype. The name is _itoa(m_OwnerID, else the ID,
    // radix 24).
    PhySys::CreateParms phy;
    phy.Mass = GetArchetype()->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    _itoa((int)((m_OwnerID != 0) ? m_OwnerID : GetID()), phy.Name, 0x18);
    PhySys::BuildIVPReal(this, phy);

    // No body: report and leave the velocity alone. The contents name is fetched first.
    if (BodyPtr == nullptr)
    {
        char const* const contentsName = m_ContentsArch->Nickname.GetString();
        char const* const containerName = ContainerArch()->Nickname.GetString();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: CLoot::init_physics() failed for %s (containing %s). Verify 'DA_archeytpe' data! NOT ignorable.",
              "E:\\FL\\Scratch\\Source\\Common\\CLoot.cpp", 0x53, containerName, contentsName);
        return;
    }

    PhySys::AddToVelocity(this, velocity);
    // World-space angularVelocity rotated into object space.
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

// Retail: 0x062ac680
int CLoot::Update(float dt, unsigned flags)
{
    // When the owner-safe time lapses, the collision group becomes the loot's own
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

// Retail: 0x062ac700
void CLoot::SetHitPts(float newHitPts)
{
    // When the loot is its own cargo, m_ContentsHitPts mirrors the hit points. No null tests.
    if (ContentsArch()->GetID() == ContainerArch()->GetID())
        m_ContentsHitPts = newHitPts;
    CSimple::SetHitPts(newHitPts);
}

// Retail: 0x062ac740
unsigned CLoot::GetName() const
{
    // No null test on m_ContentsArch.
    if (m_NameID != 0)
        return (unsigned)m_NameID;
    return (unsigned)m_ContentsArch->IDsName;
}

// Retail: 0x0629d470
unsigned CLoot::GetOwner() const
{
    return m_OwnerID;
}

// Retail: 0x0629d4a0
unsigned CLoot::GetUnits() const
{
    return m_Units;
}

// Retail: 0x0629d4e0
float CLoot::GetVolume() const
{
    // m_Units is widened as unsigned; no null test on the contents archetype.
    return (float)((double)m_Units * ContentsArch()->Volume);
}

// Retail: 0x0629d4c0
float CLoot::GetContentsHitPts() const
{
    return m_ContentsHitPts;
}

// Retail: 0x0629d4b0
void CLoot::SetUnits(unsigned count)
{
    m_Units = count;
}

void CLoot::SetContentsHitPts(float pts)
{
    m_ContentsHitPts = pts;
}

// Retail: 0x0629d520
bool CLoot::IsLootTemporary() const
{
    return m_Temporary;
}

// Retail: 0x0629d510
bool CLoot::CanAITractor() const
{
    return m_CanAITractor;
}

// Retail: 0x0629d490
Archetype::CEquipmentArchetype* CLoot::ContentsArch() const
{
    return const_cast<Archetype::CEquipmentArchetype*>(m_ContentsArch);
}

// One body with CAsteroid::Asteroidarch in the original.
// Retail: 0x0629d480
Archetype::CEquipmentArchetype* CLoot::ContainerArch() const
{
    return static_cast<Archetype::CEquipmentArchetype*>(GetArchetype());
}
