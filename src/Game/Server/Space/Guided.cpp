// The CSrvGuided (missile) and CSrvBullet (gun round) object wrappers: creation, arming,
// seeking a target, update, collision and damage. The two damage bodies CSrvGuided shares
// with CSrvMine are in SrvMine.cpp; the vector arithmetic is written out inline.
//
// The classes are declared in SrvGameObject.h.
//
// Retail: Server.dll, classes Guided and Bullet.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "IVP/ivp_controller.h"
#include "Common/Projectile.h"
#include "Server/IServerTypes.h"

#include <cmath>
#include <cstdio>

// Helpers local to this file.
namespace
{
    // Matrix * Vector through the math engine's TransformMatrix. The engine is fetched once
    // and never null-tested.
    Vector GuidedTransformMatrix(Matrix const& m, Vector const& v)
    {
        Vector tmp;
        Server_MathEngine()->TransformMatrix(tmp, m, v);
        Vector out;
        out = tmp;
        return out;
    }
} // namespace

// ===========================================================================
// Guided
// ===========================================================================

// Retail: 0x06cf3ce0
CSrvGuided::CSrvGuided()
    : m_Phantom(nullptr)
    , m_Triggered(false)
    , m_TriggerObjID(0)
    , m_LastSeekStep(0)
{
}

// Retail: 0x06cf3db0
CSrvGuided::~CSrvGuided()
{
    // A virtual DestroyNotify call from the destructor reaches the CSrvGameObject version.
    CSrvGameObject::DestroyNotify();

    // No null test on the phantom.
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// Retail: 0x06cf3d70
unsigned int CSrvGuided::GetTypeBits() const
{
    return OBJ_GUIDED;
}

CGuided* CSrvGuided::Cguided() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_GUIDED))
        return nullptr;
    return static_cast<CGuided*>(obj);
}

// Retail: 0x06cf3e50
bool CSrvGuided::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_GUIDED);

    // CreateInstance runs before Open.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // The CGuided narrowing is not null-tested before Open.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_GUIDED))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// Retail: 0x06cf3ed0
bool CSrvGuided::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x06cf4310
void CSrvGuided::Arm()
{
    PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);

    // One step back, so the first Update steers.
    unsigned int const systemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    m_LastSeekStep = PhySys::GetStepCount(systemID) - 1;

    // A proximity phantom only for a strictly positive (squared) detonation distance.
    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (!(arch->DetonationDistSq > 0.0f))
        return;

    PhySys::PhantomParms parms;
    parms.SystemID = 0;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = '\0';
    parms.Position = {0.0f, 0.0f, 0.0f};
    parms.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.Listener = nullptr;

    parms.SystemID = systemID;

    // The group name is passed as the format string, as in the original.
    std::sprintf(parms.Name, PhySys::GetCollisionGroup(m_Object));

    // The CObjectCB base is the listener.
    parms.Position = GetPosition();
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);
    parms.ResolveCompoundMindists = 1;

    float const radius = (float)std::sqrt((double)arch->DetonationDistSq);
    PhySys::CreatePhantom(parms, radius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
}

// Retail: 0x06cf3f10
bool CSrvGuided::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // The narrowing is not null-tested.
    CGuided* const cg = Cguided();
    cg->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (below zero, or unordered) kills.
    if (!(cg->GetLifetime() >= 0.0f))
    {
        Destroy(DESTROY_FUSE, 0);
        return !IsDestroyed();
    }

    // The phantom's collisions go on first; once they are on, a touch latched by Added()
    // detonates.
    if (!PhySys::GetCollisionStatePhantom(m_Phantom))
        PhySys::SetCollisionStatePhantom(m_Phantom, true);
    else if (m_Triggered)
        Destroy(DESTROY_FUSE, m_TriggerObjID);

    Wakeup();

    // Only a lock-on seeker (SEEKER_LOCK) steers.
    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (arch->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        return !IsDestroyed();
    if (arch->Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return !IsDestroyed();

    // ... and only with a target.
    if (Cguided()->GetTarget() == nullptr)
        return !IsDestroyed();

    // Aim point: a sub-targeted CEqObj gives its sub-object's centre of mass; otherwise, or
    // when that fails, the target's centre of mass. The original leaves the position unset
    // if the re-read finds no target (ruled out above); here it starts at zero.
    Vector targetPos;
    targetPos = {0.0f, 0.0f, 0.0f};
    IObjRW* const posTarget = Cguided()->GetTarget();
    if (posTarget != nullptr)
    {
        bool havePos = false;
        CObject const* const targetObj = posTarget->Cobject();
        if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_EQ_OBJ))
        {
            unsigned short const subTarget = Cguided()->GetSubTarget();
            if (SUBOBJ_ID_ROOT != subTarget)
            {
                havePos = static_cast<CEqObj const*>(targetObj)->GetSubObjCenterOfMass(
                    Cguided()->GetSubTarget(), targetPos);
            }
        }
        if (!havePos)
            targetPos = posTarget->GetCenterOfMass();
    }

    if (Cguided()->SeekerCanSee(targetPos))
    {
        // Same shape for velocity: sub-object velocity, else the target's.
        Vector targetVel;
        targetVel = {0.0f, 0.0f, 0.0f};
        IObjRW* const velTarget = Cguided()->GetTarget();
        if (velTarget != nullptr)
        {
            bool haveVel = false;
            CObject const* const targetObj = velTarget->Cobject();
            if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_EQ_OBJ))
            {
                unsigned short const subTarget = Cguided()->GetSubTarget();
                if (SUBOBJ_ID_ROOT != subTarget)
                {
                    haveVel = static_cast<CEqObj const*>(targetObj)->GetSubObjVelocity(
                        Cguided()->GetSubTarget(), targetVel);
                }
            }
            if (!haveVel)
                targetVel = velTarget->GetVelocity();
        }

        // Seek's changes take effect at the next physics step, and Seek reads the velocities
        // without them. A multiplayer server ticks more often than its physics steps (a short
        // frame does not step, a system without players never does), so there Seek runs once
        // per step. In single player the client steps once per server tick.
        unsigned int const stepCount = PhySys::GetStepCount(GetOwnerSystem()->GetSystemInfo()->NicknameID);
        if (SinglePlayer() || stepCount != m_LastSeekStep)
        {
            m_LastSeekStep = stepCount;
            Seek(targetPos, targetVel);
        }
    }
    else
    {
        // Lost sight: the target is dropped through this object's own SetTarget.
        SetTarget(nullptr, SUBOBJ_ID_ROOT, 0);
    }

    return !IsDestroyed();
}

// Turns the missile toward the target and puts its speed back on the nose. Every
// intermediate vector is rounded to float, as the original stores each one.
// Retail: 0x06cf45a0
void CSrvGuided::Seek(Vector const& targetPos, Vector const& targetVel)
{
    Vector const& myPos = GetPosition();
    Vector relPos;
    relPos.x = (float)((double)targetPos.x - (double)myPos.x);
    relPos.y = (float)((double)targetPos.y - (double)myPos.y);
    relPos.z = (float)((double)targetPos.z - (double)myPos.z);

    Vector const myVel = GetVelocity();
    Vector relVel;
    relVel.x = (float)((double)targetVel.x - (double)myVel.x);
    relVel.y = (float)((double)targetVel.y - (double)myVel.y);
    relVel.z = (float)((double)targetVel.z - (double)myVel.z);

    // Turn only while the target closes in (strictly negative; unordered does not turn).
    // The summation order (z, y, then x) is as in the original.
    double const closing =
        ((double)relVel.z * (double)relPos.z +
         (double)relVel.y * (double)relPos.y) +
        (double)relVel.x * (double)relPos.x;
    if (closing < 0.0)
    {
        // RelPos x RelVel, computed z, then y, then x.
        Vector cross;
        cross.z = (float)((double)relVel.y * (double)relPos.x -
                                     (double)relPos.y * (double)relVel.x);
        cross.y = (float)((double)relPos.z * (double)relVel.x -
                                     (double)relVel.z * (double)relPos.x);
        cross.x = (float)((double)relVel.z * (double)relPos.y -
                                     (double)relPos.z * (double)relVel.y);

        // No turn below 0.0001f or unordered.
        double const distSq =
            ((double)relPos.z * (double)relPos.z +
             (double)relPos.y * (double)relPos.y) +
            (double)relPos.x * (double)relPos.x;
        if (distSq >= (double)0.0001f)
        {
            // Line-of-sight rate; the reciprocal is rounded to float first.
            float const invDistSq = (float)(1.0 / distSq);
            Vector omega;
            omega.x = (float)((double)invDistSq * (double)cross.x);
            omega.y = (float)((double)invDistSq * (double)cross.y);
            omega.z = (float)((double)invDistSq * (double)cross.z);

            // Navigation gain 3.
            Vector desired;
            desired.x = (float)(3.0 * (double)omega.x);
            desired.y = (float)(3.0 * (double)omega.y);
            desired.z = (float)(3.0 * (double)omega.z);

            // Summed y, z, then x here (unlike the normalise below).
            float const magnitude = (float)std::sqrt(
                ((double)desired.y * (double)desired.y +
                 (double)desired.z * (double)desired.z) +
                (double)desired.x * (double)desired.x);

            // Only a strictly larger rate is clamped to the archetype's MaxAngularVelocity.
            Archetype::CMunitionArchetype const* const arch =
                static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
            if (magnitude > arch->MaxAngularVelocity)
            {
                // Normalise; the reciprocal stays unrounded in double.
                double const length = std::sqrt(
                    ((double)desired.x * (double)desired.x +
                     (double)desired.y * (double)desired.y) +
                    (double)desired.z * (double)desired.z);
                double const inverse = 1.0 / length;
                desired.x = (float)((double)desired.x * inverse);
                desired.y = (float)((double)desired.y * inverse);
                desired.z = (float)((double)desired.z * inverse);

                double const maxRate = (double)arch->MaxAngularVelocity;
                desired.x = (float)(maxRate * (double)desired.x);
                desired.y = (float)(maxRate * (double)desired.y);
                desired.z = (float)(maxRate * (double)desired.z);
            }

            Vector const angularVelocity = PhySys::GetAngularVelocityOS(m_Object);
            Vector negAngular;
            negAngular.x = -angularVelocity.x;
            negAngular.y = -angularVelocity.y;
            negAngular.z = -angularVelocity.z;

            // Transpose of the object's orientation.
            Matrix const& orientation = m_Object->GetOrientation();
            Matrix const transposed(orientation.e[0][0], orientation.e[1][0], orientation.e[2][0],
                                    orientation.e[0][1], orientation.e[1][1], orientation.e[2][1],
                                    orientation.e[0][2], orientation.e[1][2], orientation.e[2][2]);

            // The wanted rate in object space.
            Vector const localRate = GuidedTransformMatrix(transposed, desired);

            // Adding (wanted - current) sets the object-space angular velocity to the wanted one.
            Vector change;
            change.x = (float)((double)negAngular.x + (double)localRate.x);
            change.y = (float)((double)negAngular.y + (double)localRate.y);
            change.z = (float)((double)negAngular.z + (double)localRate.z);
            PhySys::AddToAngularVelocityOS(m_Object, change);
        }
    }

    // The nose is minus the third rotation column.
    Vector const velocity = GetVelocity();
    Transform const& xform = GetTransform();
    Vector nose;
    nose.z = -xform.rotation.e[2][2];
    nose.y = -xform.rotation.e[1][2];
    nose.x = -xform.rotation.e[0][2];

    // Nothing unless flying nose first (strictly positive).
    double const along =
        ((double)nose.z * (double)velocity.z +
         (double)nose.y * (double)velocity.y) +
        (double)velocity.x * (double)nose.x;
    if (!(along > 0.0))
        return;

    float const speed = (float)std::sqrt(
        ((double)velocity.z * (double)velocity.z +
         (double)velocity.y * (double)velocity.y) +
        (double)velocity.x * (double)velocity.x);

    // The transform is fetched again, as in the original.
    Transform const& xform2 = GetTransform();
    Vector forward;
    forward = {-xform2.rotation.e[0][2], -xform2.rotation.e[1][2], -xform2.rotation.e[2][2]};

    Vector wanted;
    wanted.z = (float)((double)forward.z * (double)speed);
    wanted.y = (float)((double)forward.y * (double)speed);
    wanted.x = (float)((double)forward.x * (double)speed);

    Vector negVelocity;
    negVelocity.z = -velocity.z;
    negVelocity.y = -velocity.y;
    negVelocity.x = -velocity.x;

    // The whole speed is put back on the nose.
    Vector change;
    change.z = (float)((double)wanted.z + (double)negVelocity.z);
    change.y = (float)((double)wanted.y + (double)negVelocity.y);
    change.x = (float)((double)wanted.x + (double)negVelocity.x);
    PhySys::AddToVelocity(m_Object, change);
}

// Retail: 0x06cf4450
bool CSrvGuided::Destroy(int kind, unsigned int objID)
{
    // The base Destroy; its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Explode only on a real kill, and not one by a countermeasure.
    if (kind != DESTROY_FUSE)
        return true;
    if (GetOwnerSystem()->FindObject(objID, OBJ_COUNTERMEASURE) != nullptr)
        return true;

    // Needs an explosion with a radius and some effect (above 0.0001).
    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    if (arch->ExplosionArch.IsEmpty())
        return true;
    Archetype::Explosion* const explosion = Archetype::GetExplosion(arch->ExplosionArch);
    if (explosion == nullptr)
        return true;
    double const epsilon = 0.0001;
    if (!((double)explosion->Radius > epsilon))
        return true;
    if (!((double)explosion->Impulse > epsilon) &&
        !((double)explosion->HullDamage > epsilon) &&
        !((double)explosion->EnergyDamage > epsilon))
        return true;

    // The narrowing for the owner is not null-tested. A cruise disruptor blasts with
    // DamageCause::CRUISE_DISRUPTER, any other munition with DamageCause::MISSILE_TORPEDO.
    ExplosionDamageEvent blast;
    blast.ExplodingObjID = GetID();
    blast.InflictorID = Cguided()->GetOwner();
    Archetype::CMunitionArchetype const* const munitionArch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    blast.Cause = munitionArch->CruiseDisruptor ? DamageCause::CRUISE_DISRUPTER : DamageCause::MISSILE_TORPEDO;
    blast.Position = GetPosition();
    blast.ExplosionArch = explosion;
    blast.SkipCollisionGroup = nullptr;
    GetOwnerSystem()->Explode(blast);

    return true;
}

// Any hit destroys the missile; CSrvMine::DamageSubObj has the same body.
// Retail: 0x06cf4230
void CSrvGuided::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// A seeking munition destroys the missile; any other goes to the base. CSrvMine::MunitionHit
// has the same body.
// Retail: 0x06cf4240
void CSrvGuided::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.Munition->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        damage.Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}

// Retail: 0x06cf4270
void CSrvGuided::OnCollision(CollisionEvent const& hit)
{
    if (hit.Other->GetID() == 0)
        return;

    // Not null-tested.
    CGuided* const cg = Cguided();

    // A player-owned object (narrowing not null-tested) handles the hit on its own client.
    if (hit.Other->Csimple()->GetOwnerPlayer() != 0)
        return;

    // The original leaves the hit position unset; here it is zero.
    SPMunitionCollisionInfo info = {};
    info.ProjectileArchID = m_Object->GetArchetype()->Nickname.ID;
    info.AttackerID = cg->GetOwner();
    info.ObjectID = hit.Other->GetID();
    info.SubObjID = hit.OtherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);
}

// Something entered the proximity phantom.
// Retail: 0x06cf4ae0
void CSrvGuided::Added(CObject* obj)
{
    CObject* const root = GetRoot(obj);
    unsigned int id = 0;
    if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
        id = static_cast<CSimple*>(root)->GetID();

    // The owner is exempt while its owner-safe time runs (narrowing not null-tested).
    CGuided* const cg = Cguided();
    if (id != 0 && id == cg->GetOwner() && cg->IsOwnerSafe())
        return;

    m_Triggered = true;
    m_TriggerObjID = id;
}

// Nothing to do when an object leaves the phantom.
// Retail: 0x06ce1050
void CSrvGuided::Deleted(CObject* obj)
{
    (void)obj;
}

// The physics controller step: the motor's thrust along the nose.
// Retail: 0x06cf4b50
void CSrvGuided::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    // Only while the motor burns: a motor is set and the seeker's elapsed time lies within
    // [Delay, Delay + Lifetime]; an unordered compare also stops it.
    CGuided* const cg = Cguided();
    Archetype::MotorData const* const motor = cg->GetMotorArch();
    if (motor == nullptr)
        return;
    if (!(cg->GetSeekerElapsed() >= motor->Delay))
        return;
    double const burnEnd = (double)motor->Lifetime + (double)motor->Delay;
    if (!(burnEnd >= (double)cg->GetSeekerElapsed()))
        return;

    // The motor is read again through a new narrowing, as in the original.
    Archetype::MotorData const* const motor2 = Cguided()->GetMotorArch();
    Transform const& xform = GetTransform();
    Vector axis;
    axis = {xform.rotation.e[0][2], xform.rotation.e[1][2], xform.rotation.e[2][2]};

    float const mass = GetMass();
    float const amount = (float)(
        -(((double)mass * (double)motor2->Accel) *
          (double)eventSim->delta_time));
    Push(axis, amount);
}

// Retail: 0x06cf4c10
int CSrvGuided::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    if (sourceClient == -1)
        sourceClient = 0;

    // A non-seeking munition refuses (narrowing not null-tested).
    if (Cguided()->Munitionarch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        return -3;

    // In single player a change from a client is only relayed.
    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CGuided* const cg = Cguided();
        if (cg->GetTarget() != target || cg->GetSubTarget() != subTarget)
        {
            changed = true;
            cg->SetTarget(target);
            cg->SetSubTarget(subTarget);
        }

        if (sourceClient == 0 && !changed)
            return 0;
    }

    // The change goes out to the clients.
    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifySetTarget(objID, SUBOBJ_ID_ROOT, target, subTarget, sourceClient);

    return 0;
}

// ===========================================================================
// Bullet
// ===========================================================================

// Retail: 0x06d09b90
unsigned int CSrvBullet::GetTypeBits() const
{
    return OBJ_BULLET;
}

CBeam* CSrvBullet::Cbeam() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_BEAM))
        return nullptr;
    return static_cast<CBeam*>(obj);
}

// Same shape as CSrvGuided::Create.
// Retail: 0x06cf4d40
bool CSrvBullet::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_BEAM);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // The CBeam narrowing is not null-tested before Open.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_BEAM))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// Always false.
// Retail: 0x06d02cb0
bool CSrvBullet::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// Retail: 0x06cf4dc0
bool CSrvBullet::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Not null-tested.
    CBeam* const cb = Cbeam();
    cb->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (below zero, or unordered) removes it quietly.
    if (!(cb->GetLifetime() >= 0.0f))
        Destroy(DESTROY_VANISH, 0);

    return !IsDestroyed();
}

// Nothing.
// Retail: 0x06d28880
void CSrvBullet::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Nothing.
// Retail: 0x06d28880
void CSrvBullet::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Nothing.
// Retail: 0x06d28880
void CSrvBullet::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Nothing. Its purpose is not known.
// Retail: 0x06d28880
void CSrvBullet::Slot1bc(unsigned int arg1, unsigned int arg2)
{
    (void)arg1;
    (void)arg2;
}

// Retail: 0x06cf4e40
void CSrvBullet::OnCollision(CollisionEvent const& hit)
{
    // The narrowing for the owner is not null-tested. The original leaves the hit position
    // unset; here it is zero.
    CBeam* const cb = Cbeam();
    SPMunitionCollisionInfo info = {};
    info.ProjectileArchID = m_Object->GetArchetype()->Nickname.ID;
    info.AttackerID = cb->GetOwner();
    info.ObjectID = hit.Other->GetID();
    info.SubObjID = hit.OtherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);

    // The round is spent.
    Destroy(DESTROY_FUSE, hit.Other->GetID());
}
