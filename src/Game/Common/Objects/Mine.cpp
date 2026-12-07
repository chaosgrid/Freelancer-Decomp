// CMine and CCounterMeasure: the mine and countermeasure game objects.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h" // CmnCobject::RotateWorldToObjectSpace, GetObjectDBSystemID

#include "Common/PhySys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

// ============================================================================
// CMine implementation
// ============================================================================

CMine::CMine(Class objectClass)
    : CProjectile(objectClass)
{
}

CMine::~CMine()
{
}

void CMine::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062aca30. Name is _itoa(OwnerId, radix 24). No null test on the archetype and no
    // zero test on the mass.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.AngularDamping.x = PhySys::g_DefaultAngularDamping.x;
    phy.AngularDamping.y = PhySys::g_DefaultAngularDamping.y;
    phy.AngularDamping.z = PhySys::g_DefaultAngularDamping.z;
    phy.Type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.EnableCollisions = 1;
    _itoa((int)GetOwner(), phy.Name, 0x18);

    Archetype::CMineArchetype const* const arch = Minearch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    // World-space AngularVelocity rotated into object space.
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

int CMine::Update(float dt, unsigned flags)
{
    // FUN_062aca00
    return CProjectile::Update(dt, flags);
}

void CMine::ExpireSafeTime()
{
    // FUN_062aca10
    PhySys::SetCollisionGroup(this, "");
}

Archetype::CMineArchetype const* CMine::Minearch()
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CMineArchetype const*>(GetArchetype());
}

// ============================================================================
// CCounterMeasure implementation
// ============================================================================

CCounterMeasure::CCounterMeasure(Class objectClass)
    : CProjectile(objectClass)
{
}

CCounterMeasure::~CCounterMeasure()
{
}

void CCounterMeasure::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062a85a0. The same body as CMine::init_physics.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.AngularDamping.x = PhySys::g_DefaultAngularDamping.x;
    phy.AngularDamping.y = PhySys::g_DefaultAngularDamping.y;
    phy.AngularDamping.z = PhySys::g_DefaultAngularDamping.z;
    phy.Type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.EnableCollisions = 1;
    _itoa((int)GetOwner(), phy.Name, 0x18);

    Archetype::CCounterMeasureArchetype const* const arch = CountermeasureArch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

int CCounterMeasure::Update(float dt, unsigned flags)
{
    return CProjectile::Update(dt, flags);
}

void CCounterMeasure::ExpireSafeTime()
{
    // FUN_062aca10 (ICF-folded with CMine)
    PhySys::SetCollisionGroup(this, "");
}

Archetype::CCounterMeasureArchetype const* CCounterMeasure::CountermeasureArch()
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CCounterMeasureArchetype const*>(GetArchetype());
}
