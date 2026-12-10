// The projectile objects: CProjectile, CMunition, CGuided (guided missiles) and CBeam.
//
// Retail: Common.dll, Common\CGuided.cpp and Common\CBeam.cpp.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h"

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
    // As CBeam::InitPhysics calls it: no test on the instance or the engine.
    void SetInstanceUserData(long instance, CBeam* beam)
    {
        // IEngine takes the instance handle as a pointer-sized value.
        DALib::g_Engine->SetInstanceUserData(instance, beam);
    }
} // namespace

// Retail: 0x062afa90
CProjectile::CProjectile(Class objectClass)
    : CSimple(objectClass)
{
    // m_Lifetime is left for Init.
    m_OwnerID = 0;
    m_OwnerSafeTime = 0.0f;
}

CProjectile::~CProjectile()
{
}

// Retail: 0x062afac0
void CProjectile::Init(CreateParms const& parms)
{
    // m_OwnerID is set before CSimple::Init; m_Lifetime and m_OwnerSafeTime come from the
    // archetype with no null test.
    m_OwnerID = parms.OwnerID;
    CSimple::Init(parms);
    Archetype::CProjectileArchetype const* const proj = Projarch();
    m_Lifetime = proj->Lifetime;
    m_OwnerSafeTime = proj->OwnerSafeTime;
}

// Retail: 0x062afb00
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

// Retail: 0x06262d50
Archetype::CProjectileArchetype const* CProjectile::Projarch() const
{
    return static_cast<Archetype::CProjectileArchetype const*>(GetArchetype());
}

// Retail: 0x06286090
void CProjectile::SetDead()
{
    m_Lifetime = -1.0f;
}

// Retail: 0x062860a0
unsigned int const& CProjectile::GetOwner() const
{
    return m_OwnerID;
}

// Retail: 0x06286070
bool CProjectile::IsAlive() const
{
    return m_Lifetime >= 0.0f;
}

// Retail: 0x062afb70
bool CProjectile::IsOwnerSafe() const
{
    // Exactly 0.0 and NaN give false; negative counts as safe.
    return m_OwnerSafeTime < 0.0f || m_OwnerSafeTime > 0.0f;
}

// Retail: 0x06286380
CMunition::CMunition(Class objectClass)
    : CProjectile(objectClass)
{
    // No fields of its own.
}

// Retail: 0x06286c80
CMunition::~CMunition()
{
}

// Retail: 0x06262d50
Archetype::CMunitionArchetype const* CBeam::Munitionarch() const
{
    return static_cast<Archetype::CMunitionArchetype const*>(GetArchetype());
}

// Retail: 0x06262d50
Archetype::CMunitionArchetype const* CMunition::Munitionarch() const
{
    // No null check.
    return static_cast<Archetype::CMunitionArchetype const*>(GetArchetype());
}

// Retail: 0x062acbd0
CGuided::CGuided(Class objectClass)
    : CMunition(objectClass)
{
    // m_SeekerElapsed is not set here (Init zeroes it).
    m_SubTarget = SUBOBJ_ID_NONE;
    m_MotorArch = nullptr;
}

// Retail: 0x062acc40
CGuided::~CGuided()
{
    // The original unlinks the watcher explicitly; m_TargetWatch's destructor does the same.
}

// Retail: 0x062accb0
void CGuided::Init(CreateParms const& parms)
{
    // parms.Target converts to its CWatchable (null stays null).
    CProjectile::Init(parms);
    CWatchable const* newTarget = parms.Target;
    m_TargetWatch.Set(newTarget);
    m_SubTarget = parms.SubTarget;
    m_SeekerElapsed = 0.0f;
    // No null test on the archetype.
    Archetype::CMunitionArchetype const* const mun = Munitionarch();
    if (mun->Motor.IsEmpty())
        m_MotorArch = nullptr;
    else
        m_MotorArch = Archetype::GetMotor(mun->Motor.ID);
}

// Retail: 0x062acd40
int CGuided::Update(float dt, unsigned flags)
{
    m_SeekerElapsed += dt;
    return CProjectile::Update(dt, flags);
}

// Retail: 0x062acd60
bool __cdecl CGuided::SeekerCanSee(Vector const& from, Vector const& target, Vector const& forward,
                                     Archetype::CMunitionArchetype const* arch)
{
    // The differences are rounded to float; every later term stays on the x87 stack. Equal and
    // unordered fail both tests.
    float const dx = target.x - from.x;
    float const dy = target.y - from.y;
    float const dz = target.z - from.z;
    double const distSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
    double const range = arch->SeekerRange;
    if (!(range * range > distSq))
        return false;
    double const invDist = 1.0 / sqrt(distSq);
    double const dot = (dz * invDist * forward.z + dy * invDist * forward.y) + dx * invDist * forward.x;
    return dot >= arch->SeekerFovCos;
}

// Retail: 0x062ace20
bool CGuided::SeekerCanSee(Vector const& pos) const
{
    // Forward is the orientation's column 2 negated. Sum order and rounding differ from the
    // static overload: the first square multiplies the unrounded dz by the rounded one.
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
    double const range = mun->SeekerRange;
    if (!(distSq < range * range))
        return false;

    double const invDist = 1.0 / sqrt(distSq);
    double const dot = (dz * invDist * forwardZ + dy * invDist * forwardY) + dx * invDist * forwardX;
    return dot >= mun->SeekerFovCos;
}

// Retail: 0x062acf00
void CGuided::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // Mass from the archetype (no null test), both dampings 0, Name = _itoa(owner id,
    // radix 24).
    PhySys::CreateParms phy;
    phy.LinearDamping = 0.0f;
    phy.AngularDamping = {0.0f, 0.0f, 0.0f};
    _itoa((int)GetOwner(), phy.Name, 0x18);
    phy.Mass = GetArchetype()->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

// Retail: 0x062aca10
void CGuided::ExpireSafeTime()
{
    PhySys::SetCollisionGroup(this, "");
}

// Retail: 0x06286890
IObjRW* CGuided::GetTarget() const
{
    // The CWatchable is a base of the IObjRW; null stays null.
    CWatchable const* watched = m_TargetWatch.Target();
    if (watched == nullptr)
        return nullptr;
    return static_cast<IObjRW*>(const_cast<CWatchable*>(watched));
}

// Retail: 0x062868c0
void CGuided::SetTarget(IObjRW* target)
{
    // Only for a guided munition (no null test on the archetype).
    if (!Munitionarch()->IsGuided())
        return;
    CWatchable const* newTarget = target;   // its CWatchable base; null stays null
    m_TargetWatch.Set(newTarget);
}

// Retail: 0x062868b0
unsigned short CGuided::GetSubTarget() const
{
    return m_SubTarget;
}

// Retail: 0x06286900
void CGuided::SetSubTarget(unsigned short subTargetID)
{
    // As SetTarget.
    if (Munitionarch()->IsGuided())
        m_SubTarget = subTargetID;
}

// Retail: 0x06286920
bool CGuided::MotorOn() const
{
    // On between Delay and Delay + Lifetime (sum unrounded); unordered is off.
    if (m_MotorArch == nullptr)
        return false;
    if (!(m_SeekerElapsed >= m_MotorArch->Delay))
        return false;
    if (!((double)m_MotorArch->Lifetime + m_MotorArch->Delay >= m_SeekerElapsed))
        return false;
    return true;
}

// Retail: 0x06286960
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

// Retail: 0x062ad190
void CBeam::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // A beam has no physics body.
    (void)angularVelocity;
    SetInstanceUserData(m_EngineInstanceID, this);
    _itoa((int)GetOwner(), m_CollisionGroup, 0x18);
    this->m_Velocity = velocity;
}

// Retail: 0x062ad1e0
void CBeam::ExpireSafeTime()
{
    m_CollisionGroup[0] = '\0';
}

// Retail: 0x062ad150
Vector CBeam::GetVelocity() const
{
    return m_Velocity;
}

// Retail: 0x062ad180
float CBeam::GetMass() const
{
    return 0.0f;
}

// Retail: 0x062ad090
void CBeam::Move(float dt)
{
    // A negative or unordered lifetime returns.
    if (!(GetLifetime() >= 0.0f))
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

// Retail: 0x06286990
void CBeam::SetVelocity(Vector const& vel)
{
    m_Velocity = vel;
}

// Retail: 0x06286970
Vector const& CBeam::GetLastPos() const
{
    if (m_Moved != 0)
        return m_LastPos;
    return m_WorldPosition;
}

// Retail: 0x062869b0
char const* CBeam::GetCollisionGroup() const
{
    return m_CollisionGroup;
}
