// The client Debris game object (a flying wreck piece) and the [Debris] archetype table.
//
// The class is declared in Debris.h.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#include "Debris.h"

#include "Space/Effects/Action_Explode.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "GameFlow/ObjectShip.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/Environment/StarSys.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include <cfloat>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

// Helpers local to this file.
namespace
{
    char const g_DebrisSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Debris.cpp";

    // 1/32768, the rand() scale.
    constexpr float RAND_SCALE = 3.0517578125e-05f;

    // The [Debris] table, keyed by the nickname id (built and torn down with the program's
    // statics).
    std::map<unsigned, DebrisArch> g_DebrisArchDB;

    // The record GetDefaultDebrisArch hands out when a name is unknown.
    DebrisArch g_DefaultDebrisArch;

    // Debris.cpp's lazily acquired 3D math engine.
    CI3DMathEngine* g_DebrisMathEngine = nullptr;

    // The object narrowed by (ObjectClass & mask) == mask, null otherwise (used by
    // CreateDebrisGameobjFromArch).
    CObject* NarrowDebrisObject(CClientGameobj* gameobj, unsigned mask)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || ((unsigned)obj->ObjectClass & mask) != mask)
            return nullptr;
        return obj;
    }
} // namespace

// ===========================================================================
// The [Debris] table
// ===========================================================================

DebrisArch::DebrisArch()
{
    LifetimeMin = 0.0f;
    LifetimeMax = FLT_MAX;
    DeathMethod = 1;
    Explosion.Clear();
    Trail.Clear();
    LinearDrag = 0.0f;
    AngularDrag = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x00530a20
bool ReadDebrisArch(INIReader* reader, bool quiet)
{
    DebrisArch arch;
    IDString nickname;
    nickname.Clear();

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            nickname.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("trail"))
        {
            arch.Trail.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("lifetime"))
        {
            // The second value is read again for the store.
            arch.LifetimeMin = reader->GetValueFloat(0);
            if (reader->IsValueEmpty(1))
                arch.LifetimeMax = arch.LifetimeMin;
            else if (reader->GetValueFloat(1) < arch.LifetimeMin)
                arch.LifetimeMax = arch.LifetimeMin;
            else
                arch.LifetimeMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("explosion"))
        {
            arch.Explosion.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("death_method"))
        {
            // The original compares a 15-character copy; the cut cannot turn a longer value into
            // either name, so comparing the value itself decides the same. Any other value
            // leaves the method as it was.
            char const* const method = reader->GetValueString();
            if (method != nullptr)
            {
                if (_stricmp(method, "exploding") == 0)
                    arch.DeathMethod = 0;
                else if (_stricmp(method, "vanishing") == 0)
                    arch.DeathMethod = 1;
            }
        }
        else if (reader->IsValue("linear_drag"))
        {
            arch.LinearDrag = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("angular_drag"))
        {
            // Read as values 2, 1, 0.
            float const z = reader->GetValueFloat(2);
            float const y = reader->GetValueFloat(1);
            float const x = reader->GetValueFloat(0);
            arch.AngularDrag = {x, y, z};
        }
    }

    // An existing nickname keeps its first record (the insert does not replace), despite
    // what the warning text says.
    if (nickname.IsEmpty())
        return false;
    std::pair<std::map<unsigned, DebrisArch>::iterator, bool> const inserted =
        g_DebrisArchDB.insert(std::make_pair(nickname.ID, arch));
    if (inserted.second)
        return true;
    if (!quiet)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Duplicate [Debris] name(%s).  First overwritten with second!",
              g_DebrisSourceFile, 0xf8, nickname.GetString());
    }
    return false;
}

// Retail: 0x00530d20
int LoadDebrisArchFile(char const* path, bool quiet)
{
    size_t const sizeBefore = g_DebrisArchDB.size();
    INIReader reader;
    if (reader.Open(path, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Debris"))
                ReadDebrisArch(&reader, quiet);
        }
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open debris file[%s].",
              g_DebrisSourceFile, 0x147, path);
    }
    return (int)(g_DebrisArchDB.size() - sizeBefore);
}

// Retail: 0x00530fa0
void ShutdownDebrisArchDB()
{
    g_DebrisArchDB.clear();
}

// Retail: 0x005309c0
DebrisArch* FindDebrisArch(IDString const* nickname)
{
    std::map<unsigned, DebrisArch>::iterator const it = g_DebrisArchDB.find(nickname->ID);
    if (it == g_DebrisArchDB.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x00530a10
DebrisArch* GetDefaultDebrisArch()
{
    return &g_DefaultDebrisArch;
}

// ===========================================================================
// CClientDebrisGameobj
// ===========================================================================

CClientDebrisGameobj::CClientDebrisGameobj()
    : CClientGameobj(ClientGameobjKind::DEBRIS)
{
    // The death method and the two lifetimes are left for Init.
    m_Explosion = nullptr;
    m_Remaining = 0.0f;
    m_NeverCulled = 1;
}

// Retail: 0x00530160
CClientDebrisGameobj::~CClientDebrisGameobj()
{
    // Then CClientGameobj's destructor.
    if (m_Explosion != nullptr)
        ExplosionArchRelease(m_Explosion);
}

// Retail: 0x00530610
int CClientDebrisGameobj::GetType(Uint& outType) const
{
    outType = OBJ_DEBRIS;
    return 0;
}

// Retail: 0x005304b0
void CClientDebrisGameobj::Create(Archetype::CRootArchetype* arch)
{
    // No narrowing, no null test on the new object.
    CreateOfClass(CObject::CLASS_OBJECT, arch);
    m_Object->Open(arch);
}

// Retail: 0x0053f330
bool CClientDebrisGameobj::Find(unsigned const& id)
{
    (void)id;
    return false;
}

// Retail: 0x005304d0
void CClientDebrisGameobj::Update(float dt)
{
    m_Object->Update(dt, CObject::UPDATE_DEFAULT);
    CClientGameobj::Update(dt);

    if (!(m_Remaining > 0.0f))
        return;
    m_Remaining = m_Remaining - dt;

    // A vanishing piece (method 1) with m_NeverCulled clear goes at once when it has lived
    // longer than lifetime min.
    int const method = m_DeathMethod;
    if (method == 1 && m_NeverCulled == 0)
    {
        if (m_LifetimeMax - m_Remaining > m_LifetimeMin)
            m_Remaining = 0.0f;
    }

    // At 0 or below (ordered): exploding (0) goes through Explode with no position, vanishing
    // (1) through MarkForRemoval.
    if (!(m_Remaining <= 0.0f))
        return;

    if (method == 0)
    {
        Explode(nullptr);
        return;
    }
    if (method == 1)
        MarkForRemoval(true);
}

// Retail: 0x005300f0
unsigned* CClientDebrisGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera,
                                        unsigned const* cachedLOD)
{
    // CClientGameobj's pick into a local, its return value ignored.
    unsigned lod = 0;
    CClientGameobj::PickLOD(&lod, camera, cachedLOD);
    // Unsigned low word, signed high word.
    unsigned short const lowWord = (unsigned short)(lod & 0xffff);
    short const highWord = (short)(unsigned short)(lod >> 16);
    if (lowWord < 3u || highWord >= 2)
        m_NeverCulled = 0;
    *outLOD = lod;
    return outLOD;
}

// Retail: 0x005305a0
void CClientDebrisGameobj::Explode(Vector const* pos)
{
    if (m_Explosion == nullptr)
    {
        CClientGameobj::Explode(pos);
        return;
    }
    // Unlike CClientGameobj::Explode the effect list is not cleared.
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;
    m_Actions.Add(CAction_Explode::Create(m_Explosion, this, &copy));
}

// Retail: 0x005301d0
void CClientDebrisGameobj::Init(DebrisArch const* arch)
{
    // CClientGameobj::PostCreateInit, called directly. It reads m_WatchListed only after
    // GetType, and OBJ_DEBRIS has none of the bits it tests.
    CClientGameobj::PostCreateInit();

    // The original's store of the death method overwrites the m_WatchListed byte too.
    m_DeathMethod = arch->DeathMethod;
    m_WatchListed = (unsigned char)(m_DeathMethod & 0xff);
    m_LifetimeMin = arch->LifetimeMin;
    m_LifetimeMax = arch->LifetimeMax;

    if (!arch->Explosion.IsEmpty())
    {
        m_Explosion = Archetype::GetExplosion(arch->Explosion);
        if (m_Explosion != nullptr)
            ExplosionArchAddRef(m_Explosion);
    }
    else
    {
        m_Explosion = nullptr;
    }

    float const minimum = m_LifetimeMin;
    float const maximum = m_LifetimeMax;
    m_Remaining = (float)rand() * RAND_SCALE * (maximum - minimum) + minimum;

    // The trail -- a one-shot on this game object, pointing along the velocity at the centre
    // of mass (GetPosition() without a body), expressed in the object's frame.
    if (!arch->Trail.IsEmpty())
    {
        Vector where;
        if (m_Object->BodyPtr != nullptr)
            where = m_Object->GetCenterOfMass();
        else
            where = GetPosition();
        Vector const velocity = GetVelocity();
        Matrix const look = LookMatrix(velocity);
        Transform world;
        world.rotation = look;
        world.translation = where;

        // The inverse of the object's frame: rotation transposed, translation -(M^T * P).
        Transform const& objectFrame = GetTransform();
        Matrix const& rotation = objectFrame.rotation;
        Vector objectPos;
        objectPos = objectFrame.translation;
        Vector rotated;
        ShipTransposeRotate(rotated, rotation, objectPos);
        Transform inverse;
        int row = 0;
        for (row = 0; row < 3; ++row)
        {
            int col = 0;
            for (col = 0; col < 3; ++col)
                inverse.rotation.e[row][col] = rotation.e[col][row];
        }
        inverse.translation.x = -rotated.x;
        inverse.translation.y = -rotated.y;
        inverse.translation.z = -rotated.z;

        if (g_DebrisMathEngine == nullptr)
            g_DebrisMathEngine = Acquire3DMathEngine();
        Transform local;
        g_DebrisMathEngine->MulTransform(local, inverse, world);

        // The trail id is tested again, as in the original.
        int const index = (int)GetIndex();
        if (!arch->Trail.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&arch->Trail.ID), this, index, &local, nullptr);
    }

    // Drag divided by the mass and by the moment of inertia (zero when the body is gone by the
    // second test).
    if (m_Object->BodyPtr != nullptr)
    {
        float const linear = arch->LinearDrag / m_Object->GetMass();
        Vector inertia;
        if (m_Object->BodyPtr != nullptr)
        {
            inertia = PhySys::GetMomentOfInertia(m_Object);
        }
        else
        {
            inertia = {0.0f, 0.0f, 0.0f};
        }
        Vector angular;
        angular.x = arch->AngularDrag.x / inertia.x;
        angular.y = arch->AngularDrag.y / inertia.y;
        angular.z = arch->AngularDrag.z / inertia.z;
        PhySys::SetDamping(m_Object, linear, angular);
    }

    // The nebula at GetPosition() into m_CurrentNebula, its fog factor into m_NebulaFogFactor.
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x00530620
CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch)
{
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    debris->CBase::Cobject(object);
    debris->Advise(true);
    debris->Init(arch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}

// Retail: 0x005306e0
CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos)
{
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    arch->Load();
    arch->Companion->Load(1);
    debris->Create(arch);
    arch->Release();

    // No null test on the narrowed object.
    CObject* const simple = NarrowDebrisObject(debris, CObject::CLASS_OBJECT);
    simple->SetPosition(*pos);

    // The current system is read last.
    PhySys::CreateParms parms;
    parms.SystemID = StarSysGetActiveSystemID();
    PhySys::BuildIVPReal(simple, parms);

    debris->Init(debrisArch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}
