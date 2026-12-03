// The asteroid system: CAsteroidSystem and CAsteroidCube, plus the cube and asteroid id helpers.
//
// CAsteroidSystem keeps the asteroid fields of the universe and updates them around the
// observers each frame; a CAsteroidCube is one cell of a field that creates its asteroids
// (ids, positions, orientations) when an observer comes close. Fields are in
// common_casteroidfield.cpp, the asteroid objects in common_casteroidobj.cpp.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h" // IObjInspect
#include "Common/IObjDB.h"   // IObjDB::GetNext / GetZoneDB
#include "Common/Universe.h" // Universe::ISystem (CmnAsteroid::Update)
#include "Common/Csys.h"     // Acquire3DMathEngine (CAsteroidCube::init)
#include "X86Math/X86Math.h"         // CI3DMathEngine::TransformMatrix / MulMatrix
#include "Math/X87Trig.h"        // retail's inline FSIN / FCOS (compute_cube_orientation)

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <utility>

namespace CmnAsteroid
{

// ============================================================================
// Free functions
// ============================================================================

int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize)
{
    // FUN_062a2ff0
    if (coord > 0)
        return (coord / cubeSize) * cubeSize + halfSize;
    return (coord / cubeSize) * cubeSize - halfSize;
}

namespace
{
    // The per-axis "nudge then ftol" idiom of compute_cube_id, compute_asteroid_id and
    // CAsteroidField::create_cube_id / closest_cube_pos: +0.1f (DAT_0639d20c) when greater
    // than zero, -0.1f for less, equal and unordered. The sum stays on the x87 stack; ftol
    // truncates to 64 bits and keeps the low 32.
    inline int NudgeTruncate(float v)
    {
        double const nudged = (v > 0.0f) ? (double)v + (double)0.1f : (double)v - (double)0.1f;
        return (int)(long long)nudged;
    }
}

unsigned long __cdecl ComputeCubeID(Vector const& pos)
{
    // FUN_062a6010
    long x = NudgeTruncate(pos.x);
    long y = NudgeTruncate(pos.y);
    long z = NudgeTruncate(pos.z);

    unsigned gridX = (unsigned)std::abs(x) >> 7;
    unsigned gridY = (unsigned)std::abs(y) >> 7;
    unsigned gridZ = (unsigned)std::abs(z) >> 7;

    if (gridX >= 0x400 || gridY >= 0x200 || gridZ >= 0x400)
        return 0;

    if (x < 0)
        gridX |= 0x400;
    if (z < 0)
        gridZ |= 0x400;
    if (y < 0)
        gridY |= 0x200;

    return (gridZ << 10) | gridY | (gridX << 0x15);
}

namespace
{
    // Inlined CRT-rand()-style LCG. Retail reseeds its own holdrand (DAT_063fc290) from Seed on
    // every compute_cube_orientation call, so a local seed reproduces it without touching the
    // process-wide rand() stream.
    inline unsigned NextLcgRaw(unsigned& seed)
    {
        seed = seed * 214013 + 2531011u;
        return (seed >> 16) & 0x7fff;
    }

    // .data 063eb7f0: byte flag initialised to 1 and never written in the module; gates
    // CAsteroidSystem::update's observer scan (re-read per candidate). Its siblings 063eb7fc /
    // 063eb7fd (g_AsteroidGridSearch / g_AsteroidAheadSearch) are in common_casteroidfield.cpp.
    bool g_AsteroidObserverScan = true;

    // DAT_063fc294 (header node DAT_063fc298): the system registry, built by the dynamic
    // initialiser LAB_062a3a90 (map ctor FUN_06311d40, atexit dtor LAB_062a3ac0).
    std::map<unsigned, AsteroidSystem> g_AsteroidSystems;
}

bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* inOutOrient, AxisRotations const& rot, float freq)
{
    // FUN_062a4010. Freq is the probability of an empty cube.
    unsigned randState = seed;
    unsigned warmCount = (NextLcgRaw(randState) >> 13) & 3;
    for (; warmCount != 0; --warmCount)
        randState = randState * 214013 + 2531011u;

    if (freq >= 0.0f)
    {
        // Only an ordered "less" makes the cube empty; unordered continues.
        double const prob = (double)NextLcgRaw(randState) * (1.0f / 32768.0f);
        if (prob < freq)
            return false;
    }

    int axisIndices[3];
    for (int axis = 0; axis < 3; ++axis)
    {
        int idx = (int)((double)NextLcgRaw(randState) * (4.0f / 32768.0f));
        if (idx < 0) idx = 0;
        if (idx > 3) idx = 3;
        axisIndices[axis] = idx;
    }

    float const angle0 = rot.angles[0][axisIndices[0]];
    float const angle1 = rot.angles[1][axisIndices[1]];
    float const angle2 = rot.angles[2][axisIndices[2]];

    // Row-mixing rotations applied in place (the caller passes identity); the second axis uses
    // the opposite sign order, as in retail. FCOS is rounded to float; FSIN stays on the x87
    // stack until the row loop ends.
    double c = X87CosF((double)angle0);
    double s = X87Sin((double)angle0);
    for (int col = 0; col < 3; ++col)
    {
        float const a = inOutOrient->e[1][col];
        float const b = inOutOrient->e[2][col];
        inOutOrient->e[1][col] = (float)(a * c - b * s);
        inOutOrient->e[2][col] = (float)(b * c + a * s);
    }

    c = X87CosF((double)angle1);
    s = X87Sin((double)angle1);
    for (int col = 0; col < 3; ++col)
    {
        float const a = inOutOrient->e[0][col];
        float const b = inOutOrient->e[2][col];
        inOutOrient->e[0][col] = (float)(a * c + b * s);
        inOutOrient->e[2][col] = (float)(b * c - a * s);
    }

    c = X87CosF((double)angle2);
    s = X87Sin((double)angle2);
    for (int col = 0; col < 3; ++col)
    {
        float const a = inOutOrient->e[0][col];
        float const b = inOutOrient->e[1][col];
        inOutOrient->e[0][col] = (float)(a * c - b * s);
        inOutOrient->e[1][col] = (float)(b * c + a * s);
    }

    return true;
}

// ============================================================================
// CAsteroidCube implementation
// ============================================================================

AsteroidCube::AsteroidCube(AsteroidField* ownerField)
    : m_CubeID(0)
    , m_Owner(ownerField)
    , m_Size(0)
    , m_State(CUBE_STATE_UNKNOWN)
    , m_StateTimer(0.0f)
    , m_SystemID(0)
    , m_Empty(false)
{
    // FUN_062a6150. Deviation: retail leaves CubeId/Orient/Pos/SystemId for init() and writes a
    // leftover register into the never-read +0x44 byte; the port zero-initialises.
    m_Pos.x = 0.0f;
    m_Pos.y = 0.0f;
    m_Pos.z = 0.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            m_Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
}

AsteroidCube::~AsteroidCube()
{
    // FUN_062a6190. No null test on the asteroids.
    for (std::list<CObject*>::iterator it = m_Asteroids.begin(); it != m_Asteroids.end(); ++it)
        (*it)->Release();
    m_Asteroids.clear();
}

Vector AsteroidCube::GetPos()
{
    // FUN_062a3020
    return m_Pos;
}

Matrix AsteroidCube::GetOrient()
{
    // FUN_062a3040
    return m_Orient;
}

unsigned long AsteroidCube::GetID()
{
    // FUN_062a66a0 (+0x08)
    return m_CubeID;
}

CubeState AsteroidCube::GetState()
{
    // FUN_062a6690 (+0x40)
    return m_State;
}

void AsteroidCube::SetSize(int sizeValue)
{
    // FUN_062a66b0 (+0x3c)
    m_Size = sizeValue;
}

void AsteroidCube::SetSystem(unsigned systemIDValue)
{
    // FUN_062a3060
    m_SystemID = systemIDValue;
}

void AsteroidCube::SetState(CubeState stateValue)
{
    // FUN_062a33e0
    m_State = stateValue;
}

void AsteroidCube::Init(Vector const& posIn, unsigned long cubeIDValue,
                          AsteroidCubeArch* cubeArch,
                          AxisRotations const& rot, float freq)
{
    // FUN_062a6260
    m_CubeID = cubeIDValue;
    m_Pos = posIn;
    m_StateTimer = 0.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            m_Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;

    // m_Empty (+0x54): no spawn.
    m_Empty = !ComputeCubeOrientation(m_CubeID, &m_Orient, rot, freq);
    if (m_Empty)
        return;

    // Per-archetype spawn loop (hand-traced from the listing; Ghidra has no .c for it).
    FLIDMaker* maker = FLIDMaker::GetInstance();

    std::list<AsteroidCubeArchEntry> const& archList = cubeArch->archList;
    for (std::list<AsteroidCubeArchEntry>::const_iterator it = archList.begin(); it != archList.end(); ++it)
    {
        AsteroidCubeArchEntry const& entry = *it;

        // Retail resets the record every iteration (FUN_062a6560), matching CreateParms'
        // default member initialisers; the CAsteroid-specific fields are set below.
        CAsteroid::CreateParms parms;
        parms.markedByPlayerID = 0;
        // +0x60 CubeId is copied by CAsteroid::init to CAsteroid+0xec.
        parms.asteroidID = 0;
        parms.cubeID = m_CubeID;

        // CI3DMathEngine +0x2c: the rock's offset from the cube centre.
        Vector localOffset;
        Acquire3DMathEngine()->TransformMatrix(localOffset, m_Orient, entry.extent);

        // The id is computed from the offset, before Pos is added.
        unsigned long asteroidLocalID = 0;
        if (!ComputeAsteroidID(localOffset, asteroidLocalID))
            continue;

        // The rock's FLID nickname.
        char nameBuf[64];
        std::sprintf(nameBuf, "%i%i", (int)m_CubeID, (int)asteroidLocalID);
        parms.id = maker->CreateStaticID(nameBuf); // no null test on Maker

        parms.ownerField = m_Owner;
        // FUN_062887d0, a plain Vector add.
        parms.pos.x = m_Pos.x + localOffset.x;
        parms.pos.y = m_Pos.y + localOffset.y;
        parms.pos.z = m_Pos.z + localOffset.z;
        // CI3DMathEngine +0x20 MulMatrix.
        Matrix rockOrient;
        Acquire3DMathEngine()->MulMatrix(rockOrient, m_Orient, entry.orient);
        parms.orient = rockOrient;
        parms.asteroidID = asteroidLocalID;
        parms.mine = entry.mine;
        parms.instantKill = entry.instantKill;

        // No null test on Alloc. SystemId (+0xf4) is set directly, not via CreateParms.
        // create_instance's result is discarded (the engine writes the id through
        // initialize_instance).
        CObject* newObj = CObject::Alloc(CObject::CLASS_ASTEROID);
        CAsteroid* newAsteroid = static_cast<CAsteroid*>(newObj);
        newAsteroid->m_SystemID = m_SystemID;
        newAsteroid->Open(entry.arch);
        entry.arch->CreateInstance(newObj);
        newAsteroid->Init(parms); // non-virtual CAsteroid::init

        m_Asteroids.push_back(newObj);   // retail list at +0x48/+0x4c
    }
}

AsteroidMarker* AsteroidCube::GetChanges()
{
    // FUN_062a65c0. Only Active or Far cubes report: one marker (operator_new(0x14)) per
    // asteroid, in list order, linked through Next.
    if (m_Empty)
        return nullptr;

    AsteroidMarker* head = nullptr;
    if (m_State != CUBE_STATE_ACTIVE && m_State != CUBE_STATE_FAR)
        return head;

    AsteroidMarker* prev = nullptr;
    for (std::list<CObject*>::iterator it = m_Asteroids.begin(); it != m_Asteroids.end(); ++it)
    {
        CAsteroid* const rock = static_cast<CAsteroid*>(*it);
        AsteroidMarker* marker = new AsteroidMarker();
        marker->cubeID = m_CubeID;
        marker->asteroidID = rock->m_AsteroidID;
        marker->objID = rock->m_ID;
        marker->cubeActive = (m_State == CUBE_STATE_ACTIVE);
        marker->mine = rock->m_Mine;
        marker->instantKill = rock->m_InstantKill;
        if (head == nullptr)
            head = marker;
        else
            prev->next = marker;
        prev = marker;
    }
    return head;
}

bool AsteroidCube::ComputeAsteroidID(Vector const& posIn, unsigned long& outID)
{
    // FUN_062a66c0. Does not touch *this. Packs abs(nudged coord) >> 1 per axis (10 bits, sign
    // in bit 9); OutId is written only on success.
    int const roundedX = NudgeTruncate(posIn.x);
    int const roundedY = NudgeTruncate(posIn.y);
    int const roundedZ = NudgeTruncate(posIn.z);

    unsigned idX = (unsigned)std::abs(roundedX) >> 1;
    unsigned idY = (unsigned)std::abs(roundedY) >> 1;
    unsigned idZ = (unsigned)std::abs(roundedZ) >> 1;

    if (idX >= 0x200 || idY >= 0x200 || idZ >= 0x200)
        return false;

    if (roundedX < 0)
        idX |= 0x200;
    if (roundedY < 0)
        idY |= 0x200;
    if (roundedZ < 0)
        idZ |= 0x200;

    outID = idZ | (idY << 10) | (idX << 0x14);
    return true;
}

// ============================================================================
// CAsteroidSystem implementation
// ============================================================================

AsteroidSystem::AsteroidSystem()
    : m_RefCount(0)
    , m_SystemID(0)
{
    // FUN_062a4250. Deviation: retail leaves m_FindIter (+0x14) uninitialised; end() makes
    // FindNext before any FindFirst deterministic.
    m_FindIter = m_Fields.end();
}

AsteroidSystem::~AsteroidSystem()
{
    // FUN_062a42b0, with CAsteroidField::Release inlined.
    m_SystemID = 0;
    for (std::list<AsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
        (*it)->Release();
}

AsteroidField* AsteroidSystem::CreateField()
{
    // FUN_062a4410. operator new(0x80).
    m_Fields.push_back(new AsteroidField());
    AsteroidField* field = m_Fields.back();
    ++field->m_RefCount;
    field->m_SystemID = m_SystemID;
    return field;
}

void AsteroidSystem::Update(IObjDB* objDB, float dt)
{
    // FUN_062a44c0
    for (std::list<AsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
        (*it)->FlushChanges();

    // Observer scan, re-tested against DAT_063eb7f0 before every candidate.
    {
        // The IObjDB::GetNext cursor, built once.
        struct IterState
        {
            unsigned unused0;
            unsigned unused1;
            unsigned mask;
        };
        IterState cursor = { 0, 0, OBJ_SHIP_MASK };

        while (g_AsteroidObserverScan)
        {
            IObjRW* candidate = objDB->GetNext(&cursor);
            if (candidate == nullptr)
                break;

            // Objects on a trade lane are skipped.
            bool usingTradelane = false;
            (void)candidate->IsUsingTradelane(&usingTradelane);
            if (usingTradelane)
                continue;

            Vector pos = candidate->GetPosition();
            // Dir is the negated third column of the rotation.
            Matrix const& rotation = candidate->GetTransform().rotation;
            Vector dir;
            dir.x = -rotation.e[0][2];
            dir.y = -rotation.e[1][2];
            dir.z = -rotation.e[2][2];

            // At most two nearby fields are populated per observer.
            int populatedCount = 0;
            for (std::list<AsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
            {
                if (!(*it)->NearField(pos))
                    continue;
                ++populatedCount;
                (*it)->PopulateAsteroids(pos, dir);
                if (populatedCount >= 2)
                    break;
            }
        }
    }

    for (std::list<AsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
        (*it)->Update(dt);
}

int AsteroidSystem::AddRef()
{
    // FUN_062a4600
    return ++m_RefCount;
}

int AsteroidSystem::Release()
{
    // FUN_062a4610. No self-delete at zero; CmnAsteroid::Unload handles that.
    return --m_RefCount;
}

AsteroidField* AsteroidSystem::FindFirst()
{
    // FUN_062a4620
    m_FindIter = m_Fields.begin();
    if (m_FindIter == m_Fields.end())
        return nullptr;
    return *m_FindIter;
}

AsteroidField* AsteroidSystem::FindNext()
{
    // FUN_062a4640
    if (m_FindIter == m_Fields.end())
        return nullptr;
    ++m_FindIter;
    if (m_FindIter == m_Fields.end())
        return nullptr;
    return *m_FindIter;
}

// ============================================================================
// Global registry (CmnAsteroid::Load/Unload/Find/Update/CreateAsteroidField)
// ============================================================================

int __cdecl Load(unsigned systemID)
{
    // FUN_062a3bb0. Returns 2 when already loaded, 1 when newly inserted (insert FUN_062a72f0).
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it != g_AsteroidSystems.end())
    {
        ++it->second.m_RefCount;
        return 2;
    }
    it = g_AsteroidSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                  std::forward_as_tuple()).first;
    ++it->second.m_RefCount;
    it->second.m_SystemID = systemID;
    return 1;
}

int __cdecl Unload(unsigned systemID)
{
    // FUN_062a3e80. 0 not found, 2 still referenced, 1 erased (FUN_062a7500).
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
        return 0;
    if (--it->second.m_RefCount != 0)
        return 2;
    g_AsteroidSystems.erase(it);
    return 1;
}

void __cdecl Update(IObjDB* objDB, float dt)
{
    // FUN_062a3ef0. Only the system the object database belongs to is updated.
    Universe::ISystem const* const system = objDB->GetZoneDB();
    unsigned const currentSystemID = system->GetID();
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(currentSystemID);
    if (it != g_AsteroidSystems.end())
        it->second.Update(objDB, dt);
}

AsteroidField* __cdecl CreateAsteroidField(unsigned systemID)
{
    // FUN_062a3f60. An unregistered system is loaded and the caller gets no field this call.
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
    {
        Load(systemID);
        return nullptr;
    }
    return it->second.CreateField();
}

AsteroidSystem* __cdecl Find(unsigned systemID)
{
    // FUN_062a3fc0
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
        return nullptr;
    return &it->second;
}

}
