// CSimple, the base of the simple physical objects (owner player, physics creation), and
// CEquipmentObj.
//
// Retail: Common.dll, Common\CSimple.cpp.

#include "Common/Object.h"
#include "Common/Simple.h"
#include "ObjectInternal.h" // CmnCobject::CopyMatrix9
#include "X86Math/X86Math.h"

#include "Common/CmnMisc.h"  // IsMPServer
#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Common/RemotePhysics.h"  // CRemotePhysicsController
#include "Common/Universe.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

using CmnCobject::CopyMatrix9;

// Constants local to this file.
namespace
{
    const char g_CSimpleSource[] = "E:\\FL\\Scratch\\Source\\Common\\CSimple.cpp";
    const float HIT_PTS_USE_MAX = -1.0f;
    const float HIT_PTS_NEGATIVE_FALLBACK = 0.5f;
} // namespace

CEquipmentObj::CEquipmentObj(Class objectClass)
    : CObject(objectClass)
{
    // FUN_062940a0
}

CEquipmentObj::CEquipmentObj(CEquipmentObj const& other)
    : CObject(other)
{
    // FUN_06292d40, with the CObject copy inlined; no fields of its own.
}

CEquipmentObj::~CEquipmentObj()
{
}

CSimple::CSimple(Class objectClass)
    : CObject(objectClass)
{
    // FUN_062b5850. m_AttachedDamageObjs (+0xbc) and m_SelfWatchable (+0x9c) default-construct.
    m_SimpleFlags = SIMPLE_FLAG_TARGETABLE;
    m_CurrentZone = nullptr;
    m_ZoneImmersion = 0.0f;
    m_ObjectDB = nullptr;
    m_ID = 0;
    m_OwnerPlayer = 0;
    m_HitPts = 0.0f;
    m_CachedCenterOfMass = Vector{0.0f, 0.0f, 0.0f};
    // -1.0f (+0xdc) is the "not yet cached" sentinel; 0 is a valid radius.
    m_CachedRadius = -1.0f;
    m_TypeBits = 0;
}

// FUN_062811b0, in retail's copy order; the CObject half is CObject's copy ctor.
CSimple::CSimple(CSimple const& other)
    : CObject(other)
    // Retail's XOR/AND/XOR copies only bit 0 (targetable) into a byte assumed to be zero; the
    // port copies bit 0 directly.
    , m_SimpleFlags((unsigned char)(other.m_SimpleFlags & SIMPLE_FLAG_TARGETABLE))
    , m_CurrentZone(other.m_CurrentZone)
    , m_ZoneImmersion(other.m_ZoneImmersion)
    , m_ObjectDB(other.m_ObjectDB)
    , m_ID(other.m_ID)
    , m_OwnerPlayer(other.m_OwnerPlayer)
    , m_HitPts(other.m_HitPts)
    , m_AttachedDamageObjs(other.m_AttachedDamageObjs)
    , m_CachedCenterOfMass(other.m_CachedCenterOfMass)
    , m_CachedRadius(other.m_CachedRadius)
    , m_TypeBits(other.m_TypeBits)
{
    // Retail quirk kept: m_SelfWatchable (+0x9c) copies only the raw Head, sharing the source's
    // watcher chain.
    m_SelfWatchable.m_Head = other.m_SelfWatchable.m_Head;
}

CSimple::~CSimple()
{
    // FUN_062b5980. The set at +0xbc and m_SelfWatchable are torn down by their member
    // destructors.
    PhySys::SetCollisionState(this, false);
}

void CSimple::Connect(IObjDB* objDB)
{
    // FUN_062b5f80
    m_ObjectDB = objDB;
}

void CSimple::Disconnect(IObjDB* objDB)
{
    if (m_ObjectDB == objDB)
        m_ObjectDB = nullptr;
}

void CSimple::Open(Archetype::CRootArchetype* arch)
{
    // FUN_062b5cd0. Does not create the engine instance: every creator calls
    // Archetype::Root::create_instance itself (CPhysAttachment::Connect,
    // CArchGroup::AttachDamageObjs, CAsteroidCube::init, the Server creators, freelancer.exe
    // FUN_00539bc0). m_TypeBits (+0xe0) is seeded from the archetype (no null test).
    CObject::Open(arch);
    if (m_TypeBits == 0)
        m_TypeBits = GetArchetype()->m_ObjectType;
}

void CSimple::CachePhysicalProps()
{
    // FUN_062b5ed0. m_CachedCenterOfMass +0xd0, m_CachedRadius +0xdc. Without a body: the engine
    // extent (IEngine +0x88, no null test) transformed to world (math slot +0x28).
    if (GetBodyPtr() != nullptr)
    {
        m_CachedRadius = PhySys::GetRadiusR(this, false, m_CachedCenterOfMass);
        return;
    }

    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, 0, &m_CachedRadius,
                                     &m_CachedCenterOfMass);
    Vector world;
    // this+0x08: Orientation followed by m_WorldPosition, one Transform.
    Acquire3DMathEngine()->TransformXform(world, GetTransform(), m_CachedCenterOfMass);
    m_CachedCenterOfMass = world;
}

float CSimple::GetMaxHitPts() const
{
    // FUN_062b5fb0. No null test.
    return GetArchetype()->m_HitPts;
}

float CSimple::GetHitPts() const
{
    // FUN_062b5fc0
    return m_HitPts;
}

void CSimple::SetHitPts(float newHitPts)
{
    // FUN_062b5fd0. No clamping.
    m_HitPts = newHitPts;
}

double CSimple::GetRelativeHealth() const
{
    // FUN_062b5fe0. Unrounded in ST0; no null or zero test on the archetype.
    return (double)m_HitPts / GetArchetype()->m_HitPts;
}

void CSimple::UnmakePhysical()
{
    // FUN_062b5f60, a JMP to CObject::unmake_physical. The virtual disable_controllers must
    // run, or the controllers stay "enabled" on the dead core and are never registered on the
    // new one (ship frozen after a system switch).
    CObject::UnmakePhysical();
}

float CSimple::GetScannerInterference() const
{
    // FUN_062b5e00. The zone's own interference (zone slot +0x60, ZONE 0633ad90) scales the
    // immersion cached by update_zones; the result is clamped to 1.0 (NaN gives 1.0).
    float result = 0.0f;
    if (m_CurrentZone != nullptr)
    {
        float modifier = m_CurrentZone->GetInterference();
        if (modifier > 0.0f)
            result = modifier * m_ZoneImmersion;
    }
    if (!(result < 1.0f))
        return 1.0f;
    return result;
}

unsigned int const& CSimple::GetID() const
{
    return m_ID;
}

unsigned int CSimple::GetType() const
{
    return m_TypeBits;
}

IObjDB* CSimple::GetObjectDatabase() const
{
    return m_ObjectDB;
}

unsigned int CSimple::GetOwnerPlayer() const
{
    return m_OwnerPlayer;
}

void CSimple::SetOwnerPlayer(unsigned int playerID)
{
    // FUN_062d8920
    m_OwnerPlayer = playerID;
}

unsigned CSimple::GetName() const
{
    // FUN_062b5f70 (ICF-shared with CShip). The first get_name slot; CObject has none. No null
    // test.
    return (unsigned)GetArchetype()->m_IDsName;
}

bool CSimple::IsTargetable() const
{
    // FUN_06281190 (+0xa0 bit 0)
    return (m_SimpleFlags & SIMPLE_FLAG_TARGETABLE) != 0;
}

void CSimple::Init(CreateParms const& parms)
{
    // FUN_062b5b60. No null tests on Archetype or DALib::g_Engine. connect is vtable +0x90.
    m_ID = parms.id;
    Connect(parms.objDB);
    m_OwnerPlayer = parms.ownerPlayer;

    // -1.0f (exact bit compare) means "archetype max".
    if (parms.hitPts == HIT_PTS_USE_MAX)
    {
        m_HitPts = GetArchetype()->m_HitPts;
    }
    // NaN goes on to the max check, and is kept.
    else if (!(parms.hitPts < 0.0f))
    {
        float const archMax = GetArchetype()->m_HitPts;
        if (!(archMax < parms.hitPts))
        {
            m_HitPts = parms.hitPts;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
                  "init_hit_pts (%f) greater than max (%f)",
                  g_CSimpleSource, 0x45, GetArchetype()->m_Nickname.GetString(), m_ID,
                  (double)parms.hitPts, (double)archMax);
            m_HitPts = archMax;
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
              "Negative init_hit_pts (%f)",
              g_CSimpleSource, 0x3b, GetArchetype()->m_Nickname.GetString(), m_ID,
              (double)parms.hitPts);
        m_HitPts = HIT_PTS_NEGATIVE_FALLBACK;
    }

    m_WorldPosition = parms.pos;
    CopyMatrix9(m_Orientation, parms.orient);

    // The engine instance was made by whoever created this object (see CSimple::open).
    DALib::g_Engine->UpdateInstance(m_EngineInstanceID, 0, nullptr);

    InitPhysics(parms.velocity, parms.angularVelocity);   // vtable +0x9c
}

void CSimple::UpdateZones(float dt, unsigned int flags)
{
    // FUN_062b5d00. Neither argument is read. m_ZoneImmersion is +0xa8, m_CurrentZone +0xa4.
    (void)dt;
    (void)flags;

    if (m_ObjectDB == nullptr)
    {
        m_ZoneImmersion = 0.0f;
        m_CurrentZone = nullptr;
        return;
    }

    // A multiplayer server samples a player-owned object at the latest position its client
    // reported (the CRemotePhysicsController at +0x60, via __RTDynamicCast); otherwise, a
    // failed cast included, the local position.
    Vector pos;
    if (IsMPServer() && m_OwnerPlayer != 0)
    {
        CRemotePhysicsController* const remote =
            dynamic_cast<CRemotePhysicsController*>(GetGolemController());
        if (remote != nullptr)
        {
            // No client sample yet: only the zone is cleared; the interference is kept.
            if (remote->GetSampleCount() == 0)
            {
                m_CurrentZone = nullptr;
                return;
            }
            // Controller +0xe0 (GetLatestUpdate, inlined).
            pos = remote->GetLatestUpdate();
        }
        else
        {
            pos = m_WorldPosition;
        }
    }
    else
    {
        pos = m_WorldPosition;
    }

    // ISystem slot 11 (SYSTEM 0633b4b0); the system is used without a null check.
    Universe::ISystem const* const zoneDB = m_ObjectDB->GetZoneDB();
    Universe::IZone const* const zone = zoneDB->GetSmallestPhysicalZoneAt(&pos);
    m_CurrentZone = const_cast<Universe::IZone*>(zone);
    if (zone == nullptr)
    {
        m_ZoneImmersion = 0.0f;
        return;
    }
    m_ZoneImmersion = zone->GetImmersion(pos);   // zone slot 0
}

float CSimple::GetPhysicalRadiusR(Vector& outCenter) const
{
    // FUN_062b5e60. Recomputes the cache (vtable +0x84, cache_physical_props) while the radius
    // is still the -1.0f sentinel.
    if (m_CachedRadius == -1.0f)
        const_cast<CSimple*>(this)->CachePhysicalProps();
    outCenter = m_CachedCenterOfMass;
    return m_CachedRadius;
}

void CSimple::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    // FUN_062b5ea0. vtable +0x84 (slot 0639b908) is cache_physical_props.
    CObject::BeamObject(pos, orient, attach);
    CachePhysicalProps();
}
