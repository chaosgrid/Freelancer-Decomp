// The Guided (missile) and Bullet (gun round) object wrappers: creation, arming, seeking a
// target, update, collision and damage. The two damage bodies Guided shares with Mine are in
// SrvMine.cpp, and the out-of-line Vector helpers of retail are inlined here.
//
// The classes are declared in SrvGameObject.h.
//
// Retail: Server.dll, classes Guided and Bullet (06cf3ce0..06cf4ecf).

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"       // StarSystem::explode / MunitionCollision / FindObject
#include "Server/CreateInfo.h"  // Server_MathEngine (FUN_06d5ff70)
#include "X86Math/X86Math.h"            // CI3DMathEngine::TransformMatrix
#include "Common/CmnMisc.h"        // SUBOBJ_ID_ROOT
#include "Common/FLIDMaker.h"          // ID_String::IsEmpty
#include "Common/Csys.h"        // Matrix, Transform (get_transform)
#include "DALib/DALib.h"              // DALib::g_Engine (create)
#include "EngBase/EngBase.h"          // IEngine +0x6c
#include "IVP/ivp_controller.h" // IVP_Event_Sim::delta_time
#include "Common/Projectile.h"
#include "Server/IServerTypes.h"

#include <cmath>
#include <cstdio>

// Helpers local to this file.
namespace
{
    // Guided layout: Munition/Projectile/GameObject +0x00..+0x5f, PhySys::Controller +0x60
    // (vtable .rdata:06d66700), PhySys::CObjectCB +0x70 (vtable .rdata:06d664a4), then
    // +0x74..+0x7f; size 0x80 from the spawner (StarSystem FUN_06d09640).
    // Bullet has no field of its own (operator new(0x60) in FUN_06d099e0).
    // ---------------------------------------------------------------------------
    // FUN_06cf4a90: Matrix * Vector through CI3DMathEngine::TransformMatrix (vt+0x2c). The
    // engine is fetched once (FUN_06d5ff70) and never null-tested.
    // ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// FUN_06cf3ce0. Fields: +0x74 Phantom, byte +0x78 m_Triggered, +0x7c m_TriggerObjID.
// ---------------------------------------------------------------------------
CSrvGuided::CSrvGuided()
    : m_Phantom(nullptr)
    , m_Triggered(false)
    , m_TriggerObjID(0)
{
}

// ---------------------------------------------------------------------------
// FUN_06cf3db0, entered on the CBase sub-object (+0xc).
// ---------------------------------------------------------------------------
CSrvGuided::~CSrvGuided()
{
    // Retail calls the +0x15c slot of Guided's own table (.rdata:06d66698), which from the
    // destructor resolves to GameObject's DestroyNotify (FUN_06cee670).
    CSrvGameObject::DestroyNotify();

    // No null test on the phantom.
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// LAB_06cf3d70.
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

// ---------------------------------------------------------------------------
// LAB_06cf3e50 -- vtable +0x164.
// ---------------------------------------------------------------------------
bool CSrvGuided::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_GUIDED);

    // create_instance runs before open.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // The CGuided narrowing is not null-tested before open (vt+0x4c).
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_GUIDED))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// ---------------------------------------------------------------------------
// LAB_06cf3ed0 -- vtable +0x168.
// ---------------------------------------------------------------------------
bool CSrvGuided::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    Advise(true);
    return m_Object != nullptr;
}

// ---------------------------------------------------------------------------
// LAB_06cf4310 -- vtable +0x1bc.
// ---------------------------------------------------------------------------
void CSrvGuided::Arm()
{
    PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);

    // A proximity phantom only for a strictly positive detonation distance (Munition+0xa4,
    // squared).
    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (!(arch->m_DetonationDistSq > 0.0f))
        return;

    PhySys::PhantomParms parms;
    parms.systemID = 0;
    parms.physicalUnmoveable = 0;
    parms.resolveCompoundMindists = 0;
    parms.name[0] = '\0';
    parms.position = {0.0f, 0.0f, 0.0f};
    parms.orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.listener = nullptr;

    // FUN_06d06cd0, the system's nickname id.
    parms.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;

    // The group name is passed as the format string, as retail does.
    std::sprintf(parms.name, PhySys::GetCollisionGroup(m_Object));

    // The CObjectCB sub-object (+0x70) is the listener.
    parms.position = GetPosition();
    parms.listener = static_cast<PhySys::CObjectCB*>(this);
    parms.resolveCompoundMindists = 1;

    float const radius = (float)std::sqrt((double)arch->m_DetonationDistSq);
    PhySys::CreatePhantom(parms, radius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
}

// ---------------------------------------------------------------------------
// LAB_06cf3f10 -- vtable +0x16c.
// ---------------------------------------------------------------------------
bool CSrvGuided::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // The narrowing is not null-tested.
    CGuided* const cg = Cguided();
    cg->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (CProjectile+0xe8 below zero, or unordered) kills.
    if (!(cg->GetLifetime() >= 0.0f))
    {
        Destroy(DESTROY_FUSE, 0);
        return !IsDestroyed();
    }

    // The phantom's collisions go on first; once they are on, a touch latched by added()
    // detonates.
    if (!PhySys::GetCollisionStatePhantom(m_Phantom))
        PhySys::SetCollisionStatePhantom(m_Phantom, true);
    else if (m_Triggered)
        Destroy(DESTROY_FUSE, m_TriggerObjID);

    Wakeup();

    // Only a lock-on seeker (Munition+0x90 == 2) steers; retail tests zero, then two.
    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (arch->m_Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        return !IsDestroyed();
    if (arch->m_Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return !IsDestroyed();

    // ... and only with a target (CGuided+0xf0, the watched IObjRW).
    if (Cguided()->GetTarget() == nullptr)
        return !IsDestroyed();

    // Aim point: a sub-targeted CEqObj gives its sub-object's centre of mass (CEqObj
    // vt+0xe0); otherwise, or when that fails, the target's centre of mass. Retail leaves
    // the slot unwritten if the re-read finds no target (ruled out above); the port zeroes it.
    Vector targetPos;
    targetPos = {0.0f, 0.0f, 0.0f};
    IObjRW* const posTarget = Cguided()->GetTarget();
    if (posTarget != nullptr)
    {
        bool havePos = false;
        CObject const* const targetObj = posTarget->Cobject();                     // vt+0x150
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
        // Same shape for velocity: sub-object velocity (CEqObj vt+0xdc), else the target's.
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

        Seek(targetPos, targetVel);
    }
    else
    {
        // Lost sight: this Guided's own set_target (IObjAffect vt+0x48).
        SetTarget(nullptr, SUBOBJ_ID_ROOT, 0);
    }

    return !IsDestroyed();
}

// ---------------------------------------------------------------------------
// FUN_06cf45a0. Every out-of-line Vector helper (FUN_06cf49e0 subtract, FUN_06cf4a10 scale,
// FUN_06cf4960 length, FUN_06cf4990 negate, FUN_06cf49b0 add, FUN_06ce7c10 construct)
// stores floats, so each intermediate is rounded to float where retail stores it.
// ---------------------------------------------------------------------------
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
    // The summation order (z, y, then x) is retail's.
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

        // No turn below 0.0001f (.rdata:06d66968) or unordered.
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

            // Navigation gain 3.0f (.rdata:06d6649c).
            Vector desired;
            desired.x = (float)(3.0 * (double)omega.x);
            desired.y = (float)(3.0 * (double)omega.y);
            desired.z = (float)(3.0 * (double)omega.z);

            // Summed y, z, then x here (unlike the normalise below).
            float const magnitude = (float)std::sqrt(
                ((double)desired.y * (double)desired.y +
                 (double)desired.z * (double)desired.z) +
                (double)desired.x * (double)desired.x);

            // Only a strictly larger rate is clamped to m_MaxAngularVelocity (Munition+0xa0).
            Archetype::CMunitionArchetype const* const arch =
                static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
            if (magnitude > arch->m_MaxAngularVelocity)
            {
                // Normalise (FUN_06cf4960); the reciprocal stays on the FPU unrounded.
                double const length = std::sqrt(
                    ((double)desired.x * (double)desired.x +
                     (double)desired.y * (double)desired.y) +
                    (double)desired.z * (double)desired.z);
                double const inverse = 1.0 / length;
                desired.x = (float)((double)desired.x * inverse);
                desired.y = (float)((double)desired.y * inverse);
                desired.z = (float)((double)desired.z * inverse);

                double const maxRate = (double)arch->m_MaxAngularVelocity;
                desired.x = (float)(maxRate * (double)desired.x);
                desired.y = (float)(maxRate * (double)desired.y);
                desired.z = (float)(maxRate * (double)desired.z);
            }

            Vector const angularVelocity = PhySys::GetAngularVelocityOS(m_Object);
            Vector negAngular;
            negAngular.x = -angularVelocity.x;
            negAngular.y = -angularVelocity.y;
            negAngular.z = -angularVelocity.z;

            // Transpose of CObject+0x08 (FUN_06cf4a40).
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

    // Nothing unless flying nose first (strictly positive; double 0.0 at .rdata:06d65538).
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

    // Retail fetches the transform again.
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

// ---------------------------------------------------------------------------
// LAB_06cf4450 -- vtable +0x158.
// ---------------------------------------------------------------------------
bool CSrvGuided::Destroy(int kind, unsigned int objID)
{
    // GameObject's destroy (FUN_06cee630); its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Explode only on a real kill, and not one by a countermeasure (type mask 0x8000000).
    if (kind != DESTROY_FUSE)
        return true;
    if (GetOwnerSystem()->FindObject(objID, OBJ_COUNTERMEASURE) != nullptr)
        return true;

    // Needs an explosion with a radius and some effect (double 0.0001 at .rdata:06d65190).
    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    if (arch->m_ExplosionArch.IsEmpty())
        return true;
    Archetype::Explosion* const explosion = Archetype::GetExplosion(arch->m_ExplosionArch);
    if (explosion == nullptr)
        return true;
    double const epsilon = 0.0001;
    if (!((double)explosion->m_Radius > epsilon))
        return true;
    if (!((double)explosion->m_Impulse > epsilon) &&
        !((double)explosion->m_HullDamage > epsilon) &&
        !((double)explosion->m_EnergyDamage > epsilon))
        return true;

    // Owner is CGuided+0xe4 (narrowing not null-tested). Cause 6 for a cruise disruptor
    // (Munition+0xac), else 5; retail first stores 4, then overwrites it.
    ExplosionDamageEvent blast;
    blast.explodingObjID = GetID();
    blast.inflictorID = Cguided()->GetOwner();
    Archetype::CMunitionArchetype const* const munitionArch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    blast.cause = munitionArch->m_CruiseDisruptor ? DamageCause::CRUISE_DISRUPTER : DamageCause::MISSILE_TORPEDO;
    blast.position = GetPosition();
    blast.explosion = explosion;
    blast.skipCollisionGroup = nullptr;
    GetOwnerSystem()->Explode(blast);

    return true;
}

// .text:06cf4230 -- Guided's +0x17c, the body Mine::DamageSubObj ports.
void CSrvGuided::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.m_Destroyed = true;
}

// .text:06cf4240 -- Guided's +0x180, the body Mine::MunitionHit ports.
void CSrvGuided::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.munition->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        damage.m_Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}

// ---------------------------------------------------------------------------
// LAB_06cf4270 -- vtable +0x1a4.
// ---------------------------------------------------------------------------
void CSrvGuided::OnCollision(CollisionEvent const& hit)
{
    if (hit.other->GetID() == 0)
        return;

    // Not null-tested.
    CGuided* const cg = Cguided();

    // A player-owned object (CSimple+0xb4; narrowing not null-tested) handles the hit on
    // its own client.
    if (hit.other->Csimple()->GetOwnerPlayer() != 0)
        return;

    // StarSystem::MunitionCollision (FUN_06d0d500). Retail never writes the record's
    // +0x10..+0x1b (hit position); the port zeroes it.
    SPMunitionCollisionInfo info = {};
    info.projectileArchID = m_Object->GetArchetype()->m_Nickname.m_ID;
    info.attackerID = cg->GetOwner();
    info.objectID = hit.other->GetID();
    info.subObjID = hit.otherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);
}

// ---------------------------------------------------------------------------
// LAB_06cf4ae0 -- CObjectCB slot 0 on the +0x70 sub-object: something entered the
// proximity phantom.
// ---------------------------------------------------------------------------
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

// .text:06ce1050 -- CObjectCB slot 1 of Guided's table: nothing.
void CSrvGuided::Deleted(CObject* obj)
{
    (void)obj;
}

// ---------------------------------------------------------------------------
// LAB_06cf4b50 -- PhySys::Controller slot 4 on +0x60.
// ---------------------------------------------------------------------------
void CSrvGuided::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    // Only while the motor burns: MotorData (CGuided+0xfc) set and m_SeekerElapsed (+0x100)
    // within [Delay (+8), Delay + Lifetime (+0x10)]; an unordered compare also stops it.
    CGuided* const cg = Cguided();
    Archetype::MotorData const* const motor = cg->GetMotorArch();
    if (motor == nullptr)
        return;
    if (!(cg->GetSeekerElapsed() >= motor->m_Delay))
        return;
    double const burnEnd = (double)motor->m_Lifetime + (double)motor->m_Delay;
    if (!(burnEnd >= (double)cg->GetSeekerElapsed()))
        return;

    // Retail re-narrows to re-read the motor.
    Archetype::MotorData const* const motor2 = Cguided()->GetMotorArch();
    Transform const& xform = GetTransform();
    Vector axis;
    axis = {xform.rotation.e[0][2], xform.rotation.e[1][2], xform.rotation.e[2][2]};

    // Accel is MotorData+0xc.
    float const mass = GetMass();
    float const amount = (float)(
        -(((double)mass * (double)motor2->m_Accel) *
          (double)eventSim->delta_time));
    Push(axis, amount);
}

// ---------------------------------------------------------------------------
// LAB_06cf4c10 -- IObjAffect +0x48 on the +4 sub-object.
// ---------------------------------------------------------------------------
int CSrvGuided::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    if (sourceClient == -1)
        sourceClient = 0;

    // A non-seeking munition refuses (narrowing not null-tested).
    if (Cguided()->Munitionarch()->m_Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        return -3;

    // In single player a change from a client is only relayed.
    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        // CGuided's set_target / set_sub_target are inlined in retail.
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

    // StarSystem FUN_06d0e670 -- IClient XSetTarget.
    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifySetTarget(objID, SUBOBJ_ID_ROOT, target, subTarget, sourceClient);

    return 0;
}

// ===========================================================================
// Bullet
// ===========================================================================

// .text:06d09b90.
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

// ---------------------------------------------------------------------------
// FUN_06cf4d40 -- vtable +0x164. Same shape as Guided::create.
// ---------------------------------------------------------------------------
bool CSrvBullet::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_BEAM);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // The CBeam narrowing is not null-tested before open.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_BEAM))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// .text:06d02cb0 -- the Bullet vtable's +0x168.
bool CSrvBullet::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// ---------------------------------------------------------------------------
// FUN_06cf4dc0 -- vtable +0x16c.
// ---------------------------------------------------------------------------
bool CSrvBullet::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Not null-tested.
    CBeam* const cb = Cbeam();
    cb->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (CProjectile+0xe8 below zero, or unordered) removes it quietly.
    if (!(cb->GetLifetime() >= 0.0f))
        Destroy(DESTROY_VANISH, 0);

    return !IsDestroyed();
}

// .text:06d28880 -- Bullet's +0x17c: nothing.
void CSrvBullet::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// .text:06d28880 -- Bullet's +0x180: nothing.
void CSrvBullet::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// .text:06d28880 -- Bullet's +0x184: nothing.
void CSrvBullet::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// .text:06d28880 -- Bullet's own +0x1bc: nothing.
void CSrvBullet::Slot1bc(unsigned int arg1, unsigned int arg2)
{
    (void)arg1;
    (void)arg2;
}

// ---------------------------------------------------------------------------
// LAB_06cf4e40 -- vtable +0x1a4.
// ---------------------------------------------------------------------------
void CSrvBullet::OnCollision(CollisionEvent const& hit)
{
    // Owner is CBeam+0xe4 (narrowing not null-tested). Retail never writes the record's
    // +0x10..+0x1b (hit position); the port zeroes it.
    CBeam* const cb = Cbeam();
    SPMunitionCollisionInfo info = {};
    info.projectileArchID = m_Object->GetArchetype()->m_Nickname.m_ID;
    info.attackerID = cb->GetOwner();
    info.objectID = hit.other->GetID();
    info.subObjID = hit.otherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);

    // The round is spent.
    Destroy(DESTROY_FUSE, hit.other->GetID());
}
