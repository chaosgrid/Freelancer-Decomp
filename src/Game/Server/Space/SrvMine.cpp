// The CSrvMine object wrapper: creation, arming, update, its simulation controller and
// damage. CSrvGuided's two damage overrides do the same.
//
// The class is declared in src/Game/Server/Space/SrvGameObject.h.
//
// Retail: Server.dll, class Mine.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "../../../ThirdParty/IVP/ivp_physics/ivp_core.h"
#include "IVP/ivp_real_object.h"
#include "IVP/ivp_controller.h"
#include "Common/Projectile.h"

#include <cfloat>
#include <cmath>

namespace
{
    // The object types a mine reacts to: ships, and every solar but moons, planets, suns
    // and waypoints.
    const unsigned int MINE_INTRUDER_TYPES =
        OBJ_SHIP_MASK | (OBJ_SOLAR_NO_WAYPOINT_MASK & ~(OBJ_MOON | OBJ_PLANET | OBJ_SUN));
} // namespace

// ---------------------------------------------------------------------------
// The seek timer starts at FLT_MAX, everything else at zero.
// ---------------------------------------------------------------------------
// Retail: 0x06cf3330
CSrvMine::CSrvMine()
    : m_Phantom(nullptr)
    , m_IntruderCount(0)
    , m_Seeking(false)
    , m_SeekTimer(FLT_MAX)
    , m_Triggered(false)
    , m_TriggerObjID(0)
{
    m_Target = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06cf3440
CSrvMine::~CSrvMine()
{
    // No null test on the phantom.
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// Retail: 0x06cf3400
unsigned int CSrvMine::GetTypeBits() const
{
    return OBJ_MINE;
}

CMine* CSrvMine::Cmine() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_MINE))
        return nullptr;
    return static_cast<CMine*>(obj);
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf34e0
bool CSrvMine::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_MINE);

    // Before Open, so the port's CSimple::Open scaffold finds a valid instance and does
    // nothing.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // Open goes through the CSimple narrowing, not null-tested.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_SIMPLE))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// Retail: 0x06d02cb0
bool CSrvMine::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf3560
void CSrvMine::Arm()
{
    // A seeking mine (SeekDist > 0) registers its controller and uses SeekDist as the
    // phantom radius. As in the original, a non-seeking mine with DetonationDist > 0 also
    // takes SeekDist as the radius.
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    float radius;
    if (arch->SeekDist > 0.0f)
    {
        radius = arch->SeekDist;
        PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);
    }
    else
    {
        if (!(arch->DetonationDist > 0.0f))
            return;
        radius = arch->SeekDist;
    }

    // Only a radius of exactly zero (ordered) makes no phantom.
    if (radius == 0.0f)
        return;

    // The listener is the CObjectCB base.
    PhySys::PhantomParms parms;
    parms.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 1;
    parms.Name[0] = '\0';
    parms.Position = GetPosition();
    parms.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);

    PhySys::CreatePhantom(parms, radius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf36a0
bool CSrvMine::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Not null-tested.
    CMine* const cm = Cmine();
    cm->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (below zero, or NaN) removes the mine quietly.
    if (!(cm->GetLifetime() >= 0.0f))
    {
        Destroy(DESTROY_VANISH, 0);
    }
    else
    {
        if (!PhySys::GetCollisionStatePhantom(m_Phantom))
            PhySys::SetCollisionStatePhantom(m_Phantom, true);

        if (m_IntruderCount != 0)
        {
            // The owner is exempt only while the owner-safe time runs.
            unsigned int exempt = 0;
            if (cm->IsOwnerSafe())
                exempt = cm->GetOwner();

            // Closest intruder of MINE_INTRUDER_TYPES; its position lands in m_Target.
            CSimple* closest = nullptr;
            PhySys::GetClosestPhantomIntruderPos(m_Phantom, MINE_INTRUDER_TYPES, exempt, closest,
                                                 m_Target);
            if (closest != nullptr)
            {
                Archetype::CMineArchetype const* const arch =
                    static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
                float const detonationSq = (float)(
                    (double)arch->DetonationDist *
                    (double)arch->DetonationDist);

                // Summed z, x, then y in double precision; strictly inside detonates.
                Vector const& pos = GetPosition();
                double const dx = (double)m_Target.x - (double)pos.x;
                double const dy = (double)m_Target.y - (double)pos.y;
                double const dz = (double)m_Target.z - (double)pos.z;
                double const distSq = (dz * dz + dx * dx) + dy * dy;
                if (distSq < (double)detonationSq)
                {
                    Destroy(DESTROY_FUSE, closest->GetID());
                }
                else
                {
                    // The compare reads the unrounded double timer sum.
                    Wakeup();
                    m_Seeking = true;
                    double const newTimer =
                        (double)dt + (double)m_SeekTimer;
                    m_SeekTimer = (float)newTimer;
                    if (newTimer > 1.0)
                        m_SeekTimer = 0.0f;
                }
            }
            else
            {
                m_Seeking = false;
                m_Target.z = 0.0f;
                m_Target.y = 0.0f;
                m_Target.x = 0.0f;
            }
        }
        else
        {
            // Empty phantom: a touch latched by Added() detonates now.
            m_Seeking = false;
            m_Target.z = 0.0f;
            m_Target.y = 0.0f;
            m_Target.x = 0.0f;
            if (m_Triggered)
                Destroy(DESTROY_FUSE, m_TriggerObjID);
        }
    }

    return !IsDestroyed();
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf3870
bool CSrvMine::Destroy(int kind, unsigned int objID)
{
    // CSrvGameObject's Destroy; its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Only a real kill blows up, and only with an explosion that has a radius and some
    // effect above 0.0001.
    if (kind != DESTROY_FUSE)
        return true;

    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    if (arch->ExplosionArch.IsEmpty())
        return true;

    Archetype::Explosion* const explosion = Archetype::GetExplosion(arch->ExplosionArch);
    double const epsilon = 0.0001;
    if (explosion != nullptr &&
        (double)explosion->Radius > epsilon &&
        ((double)explosion->Impulse > epsilon ||
         (double)explosion->HullDamage > epsilon ||
         (double)explosion->EnergyDamage > epsilon))
    {
        // The inflictor is the mine's owner; the CMine narrowing is not null-tested.
        ExplosionDamageEvent blast;
        blast.ExplodingObjID = GetID();
        blast.InflictorID = Cmine()->GetOwner();
        blast.Cause = DamageCause::MINE;
        blast.Position = GetPosition();
        blast.ExplosionArch = explosion;
        blast.SkipCollisionGroup = nullptr;
        GetOwnerSystem()->Explode(blast);
    }

    return true;
}

// ---------------------------------------------------------------------------
// The phantom callback for an object that enters it.
// ---------------------------------------------------------------------------
// Retail: 0x06cf3990
void CSrvMine::Added(CObject* obj)
{
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    if (arch->SeekDist > 0.0f)
    {
        // A seeking mine counts CSimple roots as intruders.
        CObject* const root = GetRoot(obj);
        if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
            m_IntruderCount = m_IntruderCount + 1;
        return;
    }

    // A non-seeking mine latches a CSimple root that touches it, unless it is the owner
    // (narrowing not null-tested) while the owner-safe time still runs.
    CObject* const root = GetRoot(obj);
    if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
        return;
    CSimple* const toucher = static_cast<CSimple*>(root);

    CMine* const cm = Cmine();
    if (toucher->GetID() == cm->GetOwner() && cm->IsOwnerSafe())
        return;

    m_Triggered = true;
    m_TriggerObjID = toucher->GetID();
}

// ---------------------------------------------------------------------------
// The phantom callback for an object that leaves it.
// ---------------------------------------------------------------------------
// Retail: 0x06cf3a50
void CSrvMine::Deleted(CObject* obj)
{
    // Only a seeking mine counts intruders.
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    if (!(arch->SeekDist > 0.0f))
        return;
    CObject* const root = GetRoot(obj);
    if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
        m_IntruderCount = m_IntruderCount - 1;
}

// ---------------------------------------------------------------------------
// The physics controller callback: a seeking mine accelerates toward its target.
// ---------------------------------------------------------------------------
// Retail: 0x06cf3aa0
void CSrvMine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    // Nothing unless update found a target.
    if (!m_Seeking)
        return;

    Vector const velocity = GetVelocity();
    Vector const& pos = GetPosition();
    Vector dir;
    dir.z = (float)((double)m_Target.z - (double)pos.z);
    dir.y = (float)((double)m_Target.y - (double)pos.y);
    dir.x = (float)((double)m_Target.x - (double)pos.x);

    // No zero-length test.
    double const lengthSq = ((double)dir.z * (double)dir.z +
                             (double)dir.y * (double)dir.y) +
                            (double)dir.x * (double)dir.x;
    double const inverse = 1.0 / std::sqrt(lengthSq);
    dir.x = (float)((double)dir.x * inverse);
    dir.y = (float)((double)dir.y * inverse);
    dir.z = (float)((double)dir.z * inverse);

    // The speed already along it.
    float const speed = (float)(
        ((double)dir.z * (double)velocity.z +
         (double)velocity.y * (double)dir.y) +
        (double)velocity.x * (double)dir.x);

    // What is missing to TopSpeed; stored as a float but the unrounded difference is
    // tested.
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    double const missing = (double)arch->TopSpeed - (double)speed;
    float delta = (float)missing;
    if (!(missing > 0.0))
        return;

    if (!(arch->TopSpeed > delta))
        delta = arch->TopSpeed;

    // Also capped at Acceleration * dt, unless Acceleration is exactly -1.0f.
    float const dt = eventSim->delta_time;
    if (!(arch->Acceleration == -1.0f))
    {
        double const cap = (double)arch->Acceleration * (double)dt;
        if ((double)delta > cap)
            delta = (float)cap;
    }

    // Drag-compensated push.
    double const dragDt = ((double)arch->LinearDrag / (double)arch->Mass) *
                          (double)dt;
    double const k = ((double)delta + (double)speed) * dragDt +
                     (double)delta;

    // Written straight into the physics core's linear velocity, no null tests.
    IVP_Real_Object* const body = static_cast<IVP_Real_Object*>(m_Object->BodyPtr);
    Vector& coreSpeed = body->core->Speed;
    coreSpeed.x = (float)((double)dir.x * k + (double)coreSpeed.x);
    coreSpeed.y = (float)((double)dir.y * k + (double)coreSpeed.y);
    coreSpeed.z = (float)((double)dir.z * k + (double)coreSpeed.z);
}

// ---------------------------------------------------------------------------
// Any sub-object hit destroys the projectile.
// ---------------------------------------------------------------------------
// Retail: 0x06cf4230
void CSrvMine::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Retail: 0x06cf4240
void CSrvMine::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    // A seeker munition always kills.
    if (hit.Munition->Seeker != 0)
    {
        damage.Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}
