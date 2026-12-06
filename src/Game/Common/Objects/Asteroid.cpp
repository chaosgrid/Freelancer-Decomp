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
    // FUN_062a2840. Deviation: retail leaves bMine/bInstantKill/m_OpaqueE4 for init(), which
    // always follows; the port zero-initialises them.
    memset(m_OpaqueE4, 0, sizeof(m_OpaqueE4));
    m_AsteroidID = 0;
    m_CubeID = 0;
    m_Mine = false;
    m_InstantKill = false;
    m_SystemID = 0;
    m_OwnerField = nullptr;
}

CAsteroid::CAsteroid(CAsteroid const& other)
    : CSimple(other)
{
    // FUN_062a22f0
    memcpy(m_OpaqueE4, other.m_OpaqueE4, sizeof(m_OpaqueE4));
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
    m_AsteroidID = parms.asteroidID;
    m_CubeID = parms.cubeID;
    m_Mine = parms.mine;
    m_InstantKill = parms.instantKill;
    m_OwnerField = parms.ownerField;
}

void CAsteroid::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062a2930. Retail's dead first pass of default dampings is skipped. Velocity and
    // AngularVelocity are never applied, as in retail.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.mass = 1000.0f;
    phy.linearDamping = 1000000.0f;
    phy.angularDamping.x = 1000000.0f;
    phy.angularDamping.y = 1000000.0f;
    phy.angularDamping.z = 1000000.0f;
    phy.systemID = m_SystemID;
    phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.physicalUnmoveable = 1;
    phy.enableCollisions = 1;
    // Retail's sprintf of "Asteroid" into the 8-byte Name writes its NUL into hasInertia
    // (+0x26), which is zeroed next anyway; 8 raw bytes give the same content without UB.
    memcpy(phy.name, "Asteroid", 8);
    phy.hasInertia = 0;
    phy.inertia.x = 0.0f;
    phy.inertia.y = 0.0f;
    phy.inertia.z = 0.0f;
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

unsigned long CAsteroid::GetAsteroidID()
{
    // FUN_062a22b0
    return m_AsteroidID;
}

bool CAsteroid::IsMine()
{
    // FUN_062a22c0
    return m_Mine;
}

bool CAsteroid::IsInstantKill()
{
    // FUN_062a22d0
    return m_InstantKill;
}

CmnAsteroid::AsteroidField const* CAsteroid::GetOwnerField()
{
    // FUN_062a22e0
    return m_OwnerField;
}

void CAsteroid::SetSystem(unsigned int inSystemID)
{
    // FUN_0629d4d0 (+0xf4)
    m_SystemID = inSystemID;
}


// ============================================================================
// CDynamicAsteroid implementation
// ============================================================================

CDynamicAsteroid::CDynamicAsteroid()
    : CObject(CLASS_DYNAMIC_ASTEROID)
{
    // FUN_062a29f0
}

CDynamicAsteroid::CDynamicAsteroid(CDynamicAsteroid const& other)
    : CObject(other)
{
    // FUN_062a25f0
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
    InitPhysics(parms.velocity, parms.angularVelocity, parms.systemID);
}

void CDynamicAsteroid::InitPhysics(Vector const& velocity, Vector const& angularVelocity, unsigned systemID)
{
    // FUN_062a2a90. As CAsteroid::init_physics: dead first pass skipped, velocities never applied.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.mass = 1.0f;
    phy.linearDamping = 0.00001f;
    phy.angularDamping.x = 0.0f;
    phy.angularDamping.y = 0.0f;
    phy.angularDamping.z = 0.0f;
    phy.systemID = systemID;
    phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.physicalUnmoveable = 0;
    phy.enableCollisions = 1;
    strcpy(phy.name, "DynAst");
    phy.hasInertia = 0;
    phy.inertia.x = 0.0f;
    phy.inertia.y = 0.0f;
    phy.inertia.z = 0.0f;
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
