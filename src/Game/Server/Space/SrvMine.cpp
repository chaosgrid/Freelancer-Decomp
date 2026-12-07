// The Mine object wrapper: creation, arming, update, its simulation controller and damage. Also
// the two damage overrides that its vtable shares with Guided.
//
// The class is declared in src/Game/Server/Space/SrvGameObject.h.
//
// Retail: Server.dll, class Mine (06cf3330..06cf3c6f).

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"   // StarSystem::explode
#include "Common/CmnMisc.h"    // SUBOBJ_ID_*
#include "Common/FLIDMaker.h"      // ID_String::IsEmpty
#include "DALib/DALib.h"          // DALib::g_Engine (Mine::create)
#include "EngBase/EngBase.h"      // IEngine +0x6c
#include "../../../ThirdParty/IVP/ivp_physics/ivp_core.h"        // IVP_Core::Speed (+0xa4)
#include "IVP/ivp_real_object.h" // IVP_Real_Object::core (+0x98)
#include "IVP/ivp_controller.h"  // IVP_Event_Sim::delta_time
#include "Common/Projectile.h"

#include <cfloat>
#include <cmath>

// Layout: Projectile/GameObject +0x00..+0x5f, PhySys::Controller +0x60 (vtable
// .rdata:06d6622c), PhySys::CObjectCB +0x70 (vtable .rdata:06d65fd8), then the Mine's own
// fields +0x74..+0x9f; size 0xa0 from the spawner (StarSystem FUN_06d08ef0).
// ---------------------------------------------------------------------------
// FUN_06cf3330. Retail zeroes +0x74, +0x78, byte +0x80, +0x84..+0x8c, byte +0x94, +0x98
// and sets +0x90 = FLT_MAX; +0x7c and +0x9c are not touched.
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// FUN_06cf3440, entered on the CBase sub-object (+0xc).
// ---------------------------------------------------------------------------
CSrvMine::~CSrvMine()
{
    // No null test on the phantom.
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// LAB_06cf3400.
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
// LAB_06cf34e0 -- vtable +0x164.
// ---------------------------------------------------------------------------
bool CSrvMine::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_MINE);

    // Before open, so the port's CSimple::open scaffold finds a valid instance and does
    // nothing.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // open (vt+0x4c) goes through the CSimple narrowing, not null-tested.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_SIMPLE))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// .text:06d02cb0 -- the Mine vtable's +0x168.
bool CSrvMine::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// ---------------------------------------------------------------------------
// FUN_06cf3560.
// ---------------------------------------------------------------------------
void CSrvMine::Arm()
{
    // A seeking mine (seekDist +0x88 > 0) registers its controller and uses seekDist as the
    // phantom radius. Retail quirk: a non-seeking mine with detonationDist (+0x84) > 0 also
    // takes seekDist as the radius (.text:06cf35c5).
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

    // The listener is the CObjectCB sub-object (+0x70).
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
// LAB_06cf36a0 -- vtable +0x16c.
// ---------------------------------------------------------------------------
bool CSrvMine::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Not null-tested.
    CMine* const cm = Cmine();
    cm->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (CProjectile+0xe8 below zero, or unordered) removes the mine quietly.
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

            // Closest intruder of type mask 0x7ffdf8; its position lands in Target (+0x84).
            CSimple* closest = nullptr;
            PhySys::GetClosestPhantomIntruderPos(m_Phantom, 0x7ffdf8, exempt, closest, m_Target);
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
            // Empty phantom: a touch latched by added() detonates now.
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
// LAB_06cf3870 -- vtable +0x158.
// ---------------------------------------------------------------------------
bool CSrvMine::Destroy(int kind, unsigned int objID)
{
    // GameObject's destroy (FUN_06cee630); its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Only a real kill blows up, and only with an explosion that has a radius and some
    // effect (double 0.0001 at .rdata:06d65190).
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
        // Owner is CMine+0xe4 (narrowing not null-tested). Cause 7; retail first
        // stores 4, then overwrites it.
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
// FUN_06cf3990 -- CObjectCB slot 0 on the +0x70 sub-object.
// ---------------------------------------------------------------------------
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
// FUN_06cf3a50 -- CObjectCB slot 1 on the +0x70 sub-object.
// ---------------------------------------------------------------------------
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
// LAB_06cf3aa0 -- PhySys::Controller slot 4 on +0x60.
// ---------------------------------------------------------------------------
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

    // What is missing to topSpeed (+0x90); stored as a float but the unrounded difference
    // is tested.
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    double const missing = (double)arch->TopSpeed - (double)speed;
    float delta = (float)missing;
    if (!(missing > 0.0))
        return;

    if (!(arch->TopSpeed > delta))
        delta = arch->TopSpeed;

    // Also capped at Acceleration (+0x8c) * dt, unless Acceleration is exactly -1.0f
    // (.rdata:06d6572c).
    float const dt = eventSim->delta_time;
    if (!(arch->Acceleration == -1.0f))
    {
        double const cap = (double)arch->Acceleration * (double)dt;
        if ((double)delta > cap)
            delta = (float)cap;
    }

    // Drag-compensated push; LinearDrag is Mine+0x80, Mass Root+0x20.
    double const dragDt = ((double)arch->LinearDrag / (double)arch->Mass) *
                          (double)dt;
    double const k = ((double)delta + (double)speed) * dragDt +
                     (double)delta;

    // Written straight into the physics core's linear velocity (CObject+0x54 body, +0x98
    // core, +0xa4 speed), no null tests.
    IVP_Real_Object* const body = static_cast<IVP_Real_Object*>(m_Object->GetBodyPtr());
    Vector& coreSpeed = body->core->Speed;
    coreSpeed.x = (float)((double)dir.x * k + (double)coreSpeed.x);
    coreSpeed.y = (float)((double)dir.y * k + (double)coreSpeed.y);
    coreSpeed.z = (float)((double)dir.z * k + (double)coreSpeed.z);
}

// ---------------------------------------------------------------------------
// LAB_06cf4230 -- vtable +0x17c (Mine and Guided).
// Any sub-object hit destroys the projectile (DamageList byte +0xc).
// ---------------------------------------------------------------------------
void CSrvMine::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// ---------------------------------------------------------------------------
// LAB_06cf4240 -- vtable +0x180 (Mine and Guided).
// ---------------------------------------------------------------------------
void CSrvMine::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    // A seeker munition (Munition+0x90 != 0) always kills.
    if (hit.Munition->Seeker != 0)
    {
        damage.Destroyed = true;
        return;
    }
    // Tail-jumps to GameObject's body (FUN_06ceeb40).
    CSrvGameObject::MunitionHit(hit, damage);
}
