// CAsteroid and CDynamicAsteroid: the asteroid game objects.
//
// The cubes that create them are in AsteroidSystem.cpp, the fields in
// AsteroidField.cpp.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "Common/Asteroid.h"

#include "Common/PhySys.h"

#include <string.h>

// ============================================================================
// CAsteroid implementation
// ============================================================================

CAsteroid::CAsteroid()
    : CSimple(CLASS_ASTEROID)
{
    // FUN_062a2840. Deviation: retail leaves bMine/bInstantKill for init(), which always
    // follows; the port zero-initialises them.
    m_AsteroidID = 0;
    m_CubeID = 0;
    m_Mine = false;
    m_InstantKill = false;
    m_SystemID = 0;
    m_OwnerField = nullptr;
}

// Retail: 0x062a22f0
CAsteroid::CAsteroid(CAsteroid const& other)
    : CSimple(other)
{
    m_AsteroidID = other.m_AsteroidID;
    m_CubeID = other.m_CubeID;
    m_Mine = other.m_Mine;
    m_InstantKill = other.m_InstantKill;
    m_SystemID = other.m_SystemID;
    m_OwnerField = other.m_OwnerField;
}

CAsteroid::~CAsteroid()
{
    // FUN_062a2880. ~CSimple makes the same call again.
    PhySys::SetCollisionState(this, false);
}

void CAsteroid::Init(CreateParms const& parms)
{
    // FUN_062a28f0. Parms +0x5c/+0x60/+0x64/+0x65/+0x68 into +0xe8/+0xec/+0xf0/+0xf1/+0xf8.
    CSimple::Init(parms);
    m_AsteroidID = parms.AsteroidID;
    m_CubeID = parms.CubeID;
    m_Mine = parms.Mine;
    m_InstantKill = parms.InstantKill;
    m_OwnerField = parms.OwnerField;
}

void CAsteroid::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062a2930. Velocity and AngularVelocity are never applied, as in retail.
    PhySys::CreateParms phy;
    phy.Mass = 1000.0f;
    phy.LinearDamping = 1000000.0f;
    phy.AngularDamping.x = 1000000.0f;
    phy.AngularDamping.y = 1000000.0f;
    phy.AngularDamping.z = 1000000.0f;
    phy.SystemID = m_SystemID;
    phy.PhysicalUnmoveable = 1;
    // Retail's sprintf of "Asteroid" into the 8-byte Name writes its NUL into HasInertia,
    // which it zeroes next; 8 raw bytes give the same content without UB.
    memcpy(phy.Name, "Asteroid", 8);
    PhySys::BuildIVPReal(this, phy);
}

int CAsteroid::Update(float dt, unsigned flags)
{
    // FUN_062a28e0, ICF-folded with CDynamicAsteroid::update.
    return CObject::Update(dt, flags);
}

Vector CAsteroid::GetVelocity() const
{
    // FUN_063623d0, ICF-folded with CSolar::get_velocity.
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    return zero;
}

Archetype::CAsteroidArchetype const* CAsteroid::Asteroidarch() const
{
    // FUN_06262d50 (ICF-folded with the other per-class arch accessors), +0x88.
    return static_cast<Archetype::CAsteroidArchetype const*>(GetArchetype());
}

// Retail: 0x062a22b0
unsigned long CAsteroid::GetAsteroidID()
{
    return m_AsteroidID;
}

// Retail: 0x062a22c0
bool CAsteroid::IsMine()
{
    return m_Mine;
}

// Retail: 0x062a22d0
bool CAsteroid::IsInstantKill()
{
    return m_InstantKill;
}

// Retail: 0x062a22e0
CmnAsteroid::AsteroidField const* CAsteroid::GetOwnerField()
{
    return m_OwnerField;
}

// Retail: 0x0629d4d0
void CAsteroid::SetSystem(unsigned int inSystemID)
{
    m_SystemID = inSystemID;
}


// ============================================================================
// CDynamicAsteroid implementation
// ============================================================================

// Retail: 0x062a29f0
CDynamicAsteroid::CDynamicAsteroid()
    : CObject(CLASS_DYNAMIC_ASTEROID)
{
}

// Retail: 0x062a25f0
CDynamicAsteroid::CDynamicAsteroid(CDynamicAsteroid const& other)
    : CObject(other)
{
}

CDynamicAsteroid::~CDynamicAsteroid()
{
    // FUN_062a2a10. CObject::~CObject does not call SetCollisionState (unlike ~CSimple).
    PhySys::SetCollisionState(this, false);
}

void CDynamicAsteroid::Init(CreateParms const& parms)
{
    // FUN_062a2a70. Forwards straight to the virtual init_physics (vtable +0x80, the last
    // slot); CDynamicAsteroid is not a CSimple.
    InitPhysics(parms.Velocity, parms.AngularVelocity, parms.SystemID);
}

void CDynamicAsteroid::InitPhysics(Vector const& velocity, Vector const& angularVelocity, unsigned systemID)
{
    // FUN_062a2a90. As CAsteroid::init_physics: velocities never applied.
    PhySys::CreateParms phy;
    phy.LinearDamping = 0.00001f;
    phy.AngularDamping.x = 0.0f;
    phy.AngularDamping.y = 0.0f;
    phy.AngularDamping.z = 0.0f;
    phy.SystemID = systemID;
    strcpy(phy.Name, "DynAst");
    PhySys::BuildIVPReal(this, phy);
}

int CDynamicAsteroid::Update(float dt, unsigned flags)
{
    // vtable slot at 0639dc8c, ICF-folded with CAsteroid::update.
    return CObject::Update(dt, flags);
}

Archetype::CDynamicAsteroidArchetype const* CDynamicAsteroid::DynamicAsteroidArch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CDynamicAsteroidArchetype const*>(GetArchetype());
}
