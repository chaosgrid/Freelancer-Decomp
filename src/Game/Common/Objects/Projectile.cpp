// The projectile objects: CProjectile, CMunition, CGuided (guided missiles) and CBeam.
//
// Retail: Common.dll, Common\CGuided.cpp and Common\CBeam.cpp.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h" // CmnCobject::RotateWorldToObjectSpace, GetObjectDBSystemID

#include "Common/PhySys.h"
#include "Common/IObjInspectImpl.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

// Helpers local to this file.
namespace
{
    const char g_CBeamSource[] = "E:\\FL\\Scratch\\Source\\Common\\CBeam.cpp";
    const char g_CGuidedSource[] = "E:\\FL\\Scratch\\Source\\Common\\CGuided.cpp";

    // IEngine +0x7c, as CBeam::init_physics calls it: no test on the instance or the engine.
    void SetInstanceUserData(long instance, CBeam* beam)
    {
        // IEngine takes the instance handle as a pointer-sized value.
        DALib::g_Engine->SetInstanceUserData(instance, beam);
    }
} // namespace

CProjectile::CProjectile(Class objectClass)
    : CSimple(objectClass)
{
    // FUN_062afa90. Lifetime is left for init.
    m_OwnerID = 0;
    m_OwnerSafeTime = 0.0f;
}

CProjectile::~CProjectile()
{
}

void CProjectile::Init(CreateParms const& parms)
{
    // FUN_062afac0. OwnerId +0xe4 is set before CSimple::init; Lifetime / m_OwnerSafeTime
    // (+0xe8 / +0xec) come from the archetype with no null test.
    m_OwnerID = parms.ownerID;
    CSimple::Init(parms);
    Archetype::CProjectileArchetype const* const proj = Projarch();
    m_Lifetime = proj->m_Lifetime;
    m_OwnerSafeTime = proj->m_OwnerSafeTime;
}

int CProjectile::Update(float dt, unsigned flags)
{
    CObject::Update(dt, flags);
    m_Lifetime -= dt;
    if (!(m_OwnerSafeTime > 0.0f))
        return 0;

    m_OwnerSafeTime -= dt;
    if (m_OwnerSafeTime <= 0.0f)
    {
        m_OwnerSafeTime = 0.0f;
        ExpireSafeTime();
    }
    return 0;
}

Archetype::CProjectileArchetype const* CProjectile::Projarch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CProjectileArchetype const*>(m_Archetype);
}

void CProjectile::SetDead()
{
    m_Lifetime = -1.0f;
}

unsigned int const& CProjectile::GetOwner() const
{
    return m_OwnerID;
}

bool CProjectile::IsAlive() const
{
    // FUN_06286070
    return m_Lifetime >= 0.0f;
}

bool CProjectile::IsOwnerSafe() const
{
    // FUN_062afb70. Exactly 0.0 and NaN give false; negative counts as safe.
    return m_OwnerSafeTime < 0.0f || m_OwnerSafeTime > 0.0f;
}

CMunition::CMunition(Class objectClass)
    : CProjectile(objectClass)
{
    // FUN_06286380 (copy ctor FUN_062863a0); no fields of its own.
}

CMunition::~CMunition()
{
    // FUN_06286c80, a JMP to ~CSimple ICF-folded with the CBeam, CCounterMeasure, CLoot, CMine
    // and CProjectile destructors.
}

Archetype::CMunitionArchetype const* CBeam::Munitionarch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CMunitionArchetype const*>(m_Archetype);
}

Archetype::CMunitionArchetype const* CMunition::Munitionarch() const
{
    // FUN_06262d50, folded with the other arch accessors (among them
    // CAsteroid::asteroidarch). No null check.
    return static_cast<Archetype::CMunitionArchetype const*>(m_Archetype);
}

CGuided::CGuided(Class objectClass)
    : CMunition(objectClass)
{
    // FUN_062acbd0. m_TargetWatch is +0xf0/+0xf4. The alignment word +0xfa and m_SeekerElapsed
    // (+0x100) are not written here (init() zeroes m_SeekerElapsed).
    m_SubTarget = SUBOBJ_ID_NONE;
    m_MotorArch = nullptr;
}

CGuided::~CGuided()
{
    // FUN_062acc40. Retail unlinks the watcher explicitly; m_TargetWatch's destructor does the same.
}

void CGuided::Init(CreateParms const& parms)
{
    // FUN_062accb0. Parms.Target converts IObjRW -> Watchable (+8, null stays null).
    CProjectile::Init(parms);
    CWatchable const* newTarget = parms.target;
    m_TargetWatch.Set(newTarget);
    m_SubTarget = parms.subTarget;
    m_SeekerElapsed = 0.0f;
    // No null test on the archetype.
    Archetype::CMunitionArchetype const* const mun = Munitionarch();
    if (mun->m_Motor.IsEmpty())
        m_MotorArch = nullptr;
    else
        m_MotorArch = Archetype::GetMotor(mun->m_Motor.m_ID);
}

int CGuided::Update(float dt, unsigned flags)
{
    m_SeekerElapsed += dt;
    return CProjectile::Update(dt, flags);
}

bool __cdecl CGuided::SeekerCanSee(Vector const& from, Vector const& target, Vector const& forward,
                                     Archetype::CMunitionArchetype const* arch)
{
    // FUN_062acd60. D's components are rounded to float; every later term stays on the x87
    // stack. Equal and unordered fail both tests.
    float const dx = target.x - from.x;
    float const dy = target.y - from.y;
    float const dz = target.z - from.z;
    double const distSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
    double const range = arch->m_SeekerRange;
    if (!(range * range > distSq))
        return false;
    double const invDist = 1.0 / sqrt(distSq);
    double const dot = (dz * invDist * forward.z + dy * invDist * forward.y) + dx * invDist * forward.x;
    return dot >= arch->m_SeekerFovCos;   // +0x9c
}

bool CGuided::SeekerCanSee(Vector const& pos) const
{
    // FUN_062ace20. Forward is Orientation's column 2 negated. Sum order and rounding differ
    // from the static overload: the first square multiplies the unrounded dz (FST) by the
    // rounded one.
    float const forwardX = -m_Orientation.e[0][2];
    float const forwardY = -m_Orientation.e[1][2];
    float const forwardZ = -m_Orientation.e[2][2];
    float const dx = pos.x - m_WorldPosition.x;
    float const dy = pos.y - m_WorldPosition.y;
    double const dzWide = (double)pos.z - m_WorldPosition.z;
    float const dz = (float)dzWide;
    double const distSq = (dzWide * dz + (double)dy * dy) + (double)dx * dx;

    // No null test on the archetype.
    Archetype::CMunitionArchetype const* const mun = Munitionarch();
    double const range = mun->m_SeekerRange;
    if (!(distSq < range * range))
        return false;

    double const invDist = 1.0 / sqrt(distSq);
    double const dot = (dz * invDist * forwardZ + dy * invDist * forwardY) + dx * invDist * forwardX;
    return dot >= mun->m_SeekerFovCos;
}

void CGuided::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062acf00. Mass from the archetype (no null test), both dampings 0, Name =
    // _itoa(OwnerId, radix 24). The bytes retail leaves unwritten are zero here.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
    phy.enableCollisions = 1;
    _itoa((int)m_OwnerID, phy.name, 0x18);
    phy.mass = m_Archetype->m_Mass;
    phy.systemID = GetObjectDBSystemID(m_ObjectDB);
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

void CGuided::ExpireSafeTime()
{
    // FUN_062aca10 (ICF-folded with CMine)
    PhySys::SetCollisionGroup(this, "");
}

IObjRW* CGuided::GetTarget() const
{
    // FUN_06286890. The Watchable sits at IObjRW+8; null stays null.
    CWatchable const* watched = m_TargetWatch.Target();
    if (watched == nullptr)
        return nullptr;
    return static_cast<IObjRW*>(const_cast<CWatchable*>(watched));
}

void CGuided::SetTarget(IObjRW* target)
{
    // FUN_062868c0. Only for a guided munition (Seeker +0x90; no null test on the archetype).
    if (!Munitionarch()->IsGuided())
        return;
    CWatchable const* newTarget = target;   // IObjRW -> its Watchable base (+8), null stays null
    m_TargetWatch.Set(newTarget);
}

unsigned short CGuided::GetSubTarget() const
{
    return m_SubTarget;
}

void CGuided::SetSubTarget(unsigned short subTargetID)
{
    // FUN_06286900. As set_target; SubTarget is +0xf8.
    if (Munitionarch()->IsGuided())
        m_SubTarget = subTargetID;
}

bool CGuided::MotorOn() const
{
    // FUN_06286920. On between Delay and Delay + Lifetime (sum unrounded); unordered is off.
    if (m_MotorArch == nullptr)
        return false;
    if (!(m_SeekerElapsed >= m_MotorArch->m_Delay))
        return false;
    if (!((double)m_MotorArch->m_Lifetime + m_MotorArch->m_Delay >= m_SeekerElapsed))
        return false;
    return true;
}

Archetype::MotorData const* CGuided::GetMotorArch() const
{
    return m_MotorArch;
}

CBeam::CBeam(Class objectClass)
    : CMunition(objectClass)
{
    m_Moved = 0;
}

CBeam::~CBeam()
{
}

void CBeam::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062ad190. A beam has no physics body.
    (void)angularVelocity;
    SetInstanceUserData(m_EngineInstanceID, this);
    _itoa((int)m_OwnerID, m_CollisionGroup, 0x18);
    this->m_Velocity = velocity;
}

void CBeam::ExpireSafeTime()
{
    m_CollisionGroup[0] = '\0';
}

Vector CBeam::GetVelocity() const
{
    return m_Velocity;
}

float CBeam::GetMass() const
{
    return 0.0f;
}

void CBeam::Move(float dt)
{
    // FUN_062ad090. A negative or unordered Lifetime returns.
    if (!(m_Lifetime >= 0.0f))
        return;
    if (m_Moved == 0)
    {
        m_OriginPos = m_WorldPosition;
        m_LastPos = m_WorldPosition;
        m_Moved = 1;
    }
    m_LastPos = m_WorldPosition;
    // x87: the x and y steps are added unrounded; the z step is rounded to float first.
    float const stepZ = dt * m_Velocity.z;
    m_WorldPosition.x = (float)((double)dt * m_Velocity.x + m_WorldPosition.x);
    m_WorldPosition.y = (float)((double)dt * m_Velocity.y + m_WorldPosition.y);
    m_WorldPosition.z = stepZ + m_WorldPosition.z;
}

void CBeam::SetVelocity(Vector const& vel)
{
    m_Velocity = vel;
}

Vector const& CBeam::GetLastPos() const
{
    if (m_Moved != 0)
        return m_LastPos;
    return m_WorldPosition;
}

char const* CBeam::GetCollisionGroup() const
{
    return m_CollisionGroup;
}
