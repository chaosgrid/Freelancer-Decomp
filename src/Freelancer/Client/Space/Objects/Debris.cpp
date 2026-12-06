// The client Debris game object (a flying wreck piece) and the [Debris] archetype table.
//
// The class is declared in Debris.h.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#include "Debris.h"

#include "Space/Effects/Action_Explode.h"   // Action_Explode (FUN_005361e0)
#include "ClientObjDB.h"       // ClientObjDB_RegisterGameobj (FUN_00540c30)
#include "Common/Csys.h"        // LookMatrix, Acquire3DMathEngine
#include "Common/INIReader.h"         // INI_Reader
#include "Common/PhySys.h"
#include "Common/Universe.h"    // Archetype::GetExplosion
#include "DACOM/DACOM.h"              // FDUMP
#include "GameFlow/ObjectShip.h"     // ShipTransposeRotate (FUN_00447be0)
#include "Space/Effects/ParticleEffect.h"    // CliCreateEffectOneShot (FUN_00503070)
#include "Space/Environment/StarSys.h"           // StarSysGetActiveSystemID / StarSysFindNebula
#include "Common/Graphics/VisEffectArch.h"    // FindEffectArch (FUN_0040f080)
#include "X86Math/X86Math.h"            // CI3DMathEngine, Transform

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

    // DAT_005caeec: 1/32768, the rand() scale.
    constexpr float RAND_SCALE = 3.0517578125e-05f;

    // DAT_006754f4 -- the [Debris] table, keyed by the nickname id (the static initialiser
    // LAB_00530860 builds it, LAB_00530890 tears it down at exit).
    std::map<unsigned, DebrisArch> g_DebrisArchDB;

    // DAT_006754d0 -- the record FUN_00530a10 hands out when a name is unknown (LAB_00530960).
    DebrisArch g_DefaultDebrisArch;

    // DAT_00675514 -- Debris.cpp's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_DebrisMathEngine = nullptr;

    // The object narrowed by (m_ObjectClass & Mask) == Mask, null otherwise (inlined by
    // FUN_005306e0).
    CObject* NarrowDebrisObject(CClientGameobj* gameobj, unsigned mask)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || ((unsigned)obj->GetObjectClass() & mask) != mask)
            return nullptr;
        return obj;
    }
} // namespace

// ===========================================================================
// The [Debris] table
// ===========================================================================

DebrisArch::DebrisArch()
{
    lifetimeMin = 0.0f;
    lifetimeMax = FLT_MAX; // 0x7f7fffff
    deathMethod = 1;
    explosion.Clear();
    trail.Clear();
    linearDrag = 0.0f;
    angularDrag = {0.0f, 0.0f, 0.0f};
}

bool ReadDebrisArch(INIReader* reader, bool quiet)
{
    // FUN_00530a20
    DebrisArch arch;
    IDString nickname;
    nickname.Clear();

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            nickname.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("trail"))
        {
            arch.trail.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("lifetime"))
        {
            // The second value is read again for the store.
            arch.lifetimeMin = reader->GetValueFloat(0);
            if (reader->IsValueEmpty(1))
                arch.lifetimeMax = arch.lifetimeMin;
            else if (reader->GetValueFloat(1) < arch.lifetimeMin)
                arch.lifetimeMax = arch.lifetimeMin;
            else
                arch.lifetimeMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("explosion"))
        {
            arch.explosion.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("death_method"))
        {
            // Retail compares a 15-character copy; the cut cannot turn a longer value into
            // either name, so comparing the value itself decides the same. Any other value
            // leaves the method as it was.
            char const* const method = reader->GetValueString();
            if (method != nullptr)
            {
                if (_stricmp(method, "exploding") == 0)
                    arch.deathMethod = 0;
                else if (_stricmp(method, "vanishing") == 0)
                    arch.deathMethod = 1;
            }
        }
        else if (reader->IsValue("linear_drag"))
        {
            arch.linearDrag = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("angular_drag"))
        {
            // Read as values 2, 1, 0.
            float const z = reader->GetValueFloat(2);
            float const y = reader->GetValueFloat(1);
            float const x = reader->GetValueFloat(0);
            arch.angularDrag = {x, y, z};
        }
    }

    // An existing nickname keeps its first record (FUN_005310c0 does not replace), despite
    // what the warning text says.
    if (nickname.IsEmpty())
        return false;
    std::pair<std::map<unsigned, DebrisArch>::iterator, bool> const inserted =
        g_DebrisArchDB.insert(std::make_pair(nickname.m_ID, arch));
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

int LoadDebrisArchFile(char const* path, bool quiet)
{
    // FUN_00530d20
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

void ShutdownDebrisArchDB()
{
    // FUN_00530fa0
    g_DebrisArchDB.clear();
}

DebrisArch* FindDebrisArch(IDString const* nickname)
{
    // FUN_005309c0
    std::map<unsigned, DebrisArch>::iterator const it = g_DebrisArchDB.find(nickname->m_ID);
    if (it == g_DebrisArchDB.end())
        return nullptr;
    return &it->second;
}

DebrisArch* GetDefaultDebrisArch()
{
    // FUN_00530a10
    return &g_DefaultDebrisArch;
}

// ===========================================================================
// Debris
// ===========================================================================

CClientDebrisGameobj::CClientDebrisGameobj()
    : CClientGameobj(ClientGameobjKind::DEBRIS)
{
    // The death method and the two lifetimes are left for Init.
    m_Explosion = nullptr;
    m_Remaining = 0.0f;
    m_NeverCulled = 1;
}

CClientDebrisGameobj::~CClientDebrisGameobj()
{
    // FUN_00530160, then GameObject's destructor FUN_005394b0.
    if (m_Explosion != nullptr)
        ExplosionArchRelease(m_Explosion);
}

int CClientDebrisGameobj::GetType(Uint& outType) const
{
    // LAB_00530610
    outType = OBJ_DEBRIS;
    return 0;
}

void CClientDebrisGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_005304b0: no narrowing, no null test on the new object.
    CreateOfClass(CObject::CLASS_OBJECT, arch);
    m_Object->Open(arch);
}

bool CClientDebrisGameobj::Find(unsigned const& id)
{
    // FUN_0053f330
    (void)id;
    return false;
}

void CClientDebrisGameobj::Update(float dt)
{
    // LAB_005304d0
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

    // At 0 or below (ordered): exploding (0) goes through slot 108 with no position,
    // vanishing (1) finishes the Gameobj (slot 87).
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

unsigned* CClientDebrisGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera,
                                        unsigned const* cachedLOD)
{
    // FUN_005300f0: GameObject's pick FUN_00539820 into a local, its return value ignored.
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

void CClientDebrisGameobj::Explode(Vector const* pos)
{
    // LAB_005305a0
    if (m_Explosion == nullptr)
    {
        CClientGameobj::Explode(pos); // FUN_0053a880
        return;
    }
    // Unlike GameObject's slot 108 the effect list is not cleared.
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;
    m_Actions.Add(CAction_Explode::Create(m_Explosion, this, &copy));
}

void CClientDebrisGameobj::Init(DebrisArch const* arch)
{
    // FUN_005301d0
    // GameObject's slot 92 FUN_00539740, called directly. It reads bWatchListed only after
    // get_type, and Debris's get_type (0x80000000) has none of the bits it tests.
    CClientGameobj::PostCreateInit();

    // The retail dword store at +0xa8 overwrites the bWatchListed byte too.
    m_DeathMethod = arch->deathMethod;
    m_WatchListed = (unsigned char)(m_DeathMethod & 0xff);
    m_LifetimeMin = arch->lifetimeMin;
    m_LifetimeMax = arch->lifetimeMax;

    if (!arch->explosion.IsEmpty())
    {
        m_Explosion = Archetype::GetExplosion(arch->explosion);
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

    // The trail -- a one-shot on this Gameobj, pointing along the velocity at the centre of
    // mass (get_position() without a body), expressed in the object's frame.
    if (!arch->trail.IsEmpty())
    {
        Vector where;
        if (m_Object->GetBodyPtr() != nullptr)
            where = m_Object->GetCenterOfMass();
        else
            where = GetPosition();
        Vector const velocity = GetVelocity();
        Matrix const look = LookMatrix(velocity);
        Transform world;
        world.rotation = look;
        world.translation = where;

        // The inverse of the object's frame: rotation transposed (FUN_00447b60), translation
        // -(M^T * P) (FUN_00447be0); FUN_00447bb0 packs the two.
        Transform const& objectFrame = reinterpret_cast<Transform const&>(GetOrientation());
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

        // The trail id is tested again (retail).
        int const index = (int)GetIndex();
        if (!arch->trail.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&arch->trail.m_ID), this, index, &local, nullptr);
    }

    // Drag divided by the mass and by the moment of inertia (zero when the body is gone by the
    // second test).
    if (m_Object->GetBodyPtr() != nullptr)
    {
        float const linear = arch->linearDrag / m_Object->GetMass();
        Vector inertia;
        if (m_Object->GetBodyPtr() != nullptr)
        {
            inertia = PhySys::GetMomentOfInertia(m_Object);
        }
        else
        {
            inertia = {0.0f, 0.0f, 0.0f};
        }
        Vector angular;
        angular.x = arch->angularDrag.x / inertia.x;
        angular.y = arch->angularDrag.y / inertia.y;
        angular.z = arch->angularDrag.z / inertia.z;
        PhySys::SetDamping(m_Object, linear, angular);
    }

    // The nebula at get_position() into +0x38, its fog factor into +0x3c (FUN_005553b0).
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch)
{
    // FUN_00530620
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    debris->CBase::Cobject(object);
    debris->Advise(true);
    debris->Init(arch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}

CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos)
{
    // FUN_005306e0
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    arch->Load();
    arch->m_Companion->Load(1);
    debris->Create(arch);
    arch->Release();

    // No null test on the narrowed object.
    CObject* const simple = NarrowDebrisObject(debris, CObject::CLASS_OBJECT);
    simple->SetPosition(*pos);

    // The current system (FUN_00554e90) is read last.
    PhySys::CreateParms parms;
    std::memset(&parms, 0, sizeof(parms));
    parms.mass = 1.0f;
    parms.linearDamping = PhySys::g_DefaultLinearDamping;
    parms.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
    parms.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
    parms.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
    parms.systemID = 0;
    parms.type = 2;
    parms.physicalUnmoveable = 0;
    parms.enableCollisions = 1;
    parms.hasInertia = 0;
    parms.inertia = {0.0f, 0.0f, 0.0f};
    parms.name[0] = '\0';
    parms.systemID = StarSysGetActiveSystemID();
    PhySys::BuildIVPReal(simple, parms);

    debris->Init(debrisArch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}
