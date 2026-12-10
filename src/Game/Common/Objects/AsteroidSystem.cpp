// The asteroid system: AsteroidSystem and AsteroidCube, plus the cube and asteroid id helpers.
//
// AsteroidSystem keeps the asteroid fields of the universe and updates them around the
// observers each frame; an AsteroidCube is one cell of a field that creates its asteroids
// (ids, positions, orientations) when an observer comes close. Fields are in
// AsteroidField.cpp, the asteroid objects in Asteroid.cpp.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#include "Common/AsteroidSystem.h"
#include "Common/Asteroid.h"
#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"        // x87 sine and cosine for ComputeCubeOrientation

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

// Retail: 0x062a2ff0
int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize)
{
    if (coord > 0)
        return (coord / cubeSize) * cubeSize + halfSize;
    return (coord / cubeSize) * cubeSize - halfSize;
}

// Helpers local to this file.
namespace
{
    // The per-axis "nudge then truncate" step of ComputeCubeID, ComputeAsteroidID and
    // AsteroidField::CreateCubeID / ClosestCubePos: +0.1f when greater than zero, -0.1f for
    // less, equal and unordered. The sum stays on the x87 stack; the conversion truncates to
    // 64 bits and keeps the low 32.
    inline int NudgeTruncate(float v)
    {
        double const nudged = (v > 0.0f) ? (double)v + (double)0.1f : (double)v - (double)0.1f;
        return (int)(long long)nudged;
    }
} // namespace

// Retail: 0x062a6010
unsigned long __cdecl ComputeCubeID(Vector const& pos)
{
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

// Helpers local to this file.
namespace
{
    // CRT-rand()-style LCG. The original reseeds its own state from the seed on every
    // ComputeCubeOrientation call, so a local seed reproduces it without touching the
    // process-wide rand() stream.
    inline unsigned NextLcgRaw(unsigned& seed)
    {
        seed = seed * 214013 + 2531011u;
        return (seed >> 16) & 0x7fff;
    }

    // Flag that starts true and is never written; gates AsteroidSystem::Update's observer scan
    // (re-read per candidate). Its siblings g_AsteroidGridSearch / g_AsteroidAheadSearch are in
    // AsteroidField.cpp.
    bool g_AsteroidObserverScan = true;

    // The system registry, keyed by system id.
    std::map<unsigned, AsteroidSystem> g_AsteroidSystems;
} // namespace

// Retail: 0x062a4010
bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* inOutOrient, AxisRotations const& rot, float freq)
{
    // freq is the probability of an empty cube.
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

    float const angle0 = rot.Angles[0][axisIndices[0]];
    float const angle1 = rot.Angles[1][axisIndices[1]];
    float const angle2 = rot.Angles[2][axisIndices[2]];

    // Row-mixing rotations applied in place (the caller passes identity); the second axis uses
    // the opposite sign order, as in the original. The cosine is rounded to float; the sine
    // stays on the x87 stack until the row loop ends.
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
// AsteroidCube implementation
// ============================================================================

// Retail: 0x062a6150
AsteroidCube::AsteroidCube(AsteroidField* ownerField)
    : CubeID(0)
    , Owner(ownerField)
    , Size(0)
    , State(CUBE_STATE_UNKNOWN)
    , StateTimer(0.0f)
    , SystemID(0)
    , Empty(false)
{
    // The original leaves CubeID, Orient, Pos and SystemID for Init() and writes a stale value
    // into a byte nothing reads; here they start at zero, Orient at identity.
    Pos.x = 0.0f;
    Pos.y = 0.0f;
    Pos.z = 0.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
}

// Retail: 0x062a6190
AsteroidCube::~AsteroidCube()
{
    // No null test on the asteroids.
    for (std::list<CObject*>::iterator it = Asteroids.begin(); it != Asteroids.end(); ++it)
        (*it)->Release();
    Asteroids.clear();
}

// Retail: 0x062a3020
Vector AsteroidCube::GetPos()
{
    return Pos;
}

// Retail: 0x062a3040
Matrix AsteroidCube::GetOrient()
{
    return Orient;
}

// Retail: 0x062a66a0
unsigned long AsteroidCube::GetID()
{
    return CubeID;
}

// Retail: 0x062a6690
CubeState AsteroidCube::GetState()
{
    return State;
}

// Retail: 0x062a66b0
void AsteroidCube::SetSize(int sizeValue)
{
    Size = sizeValue;
}

// Retail: 0x062a3060
void AsteroidCube::SetSystem(unsigned systemIDValue)
{
    SystemID = systemIDValue;
}

// Retail: 0x062a33e0
void AsteroidCube::SetState(CubeState stateValue)
{
    State = stateValue;
}

// Retail: 0x062a6260
void AsteroidCube::Init(Vector const& posIn, unsigned long cubeIDValue,
                          AsteroidCubeArch* cubeArch,
                          AxisRotations const& rot, float freq)
{
    CubeID = cubeIDValue;
    Pos = posIn;
    StateTimer = 0.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;

    // An empty cube spawns nothing.
    Empty = !ComputeCubeOrientation(CubeID, &Orient, rot, freq);
    if (Empty)
        return;

    // Per-archetype spawn loop.
    FLIDMaker* maker = FLIDMaker::GetInstance();

    std::list<AsteroidCubeArchEntry> const& archList = cubeArch->ArchList;
    for (std::list<AsteroidCubeArchEntry>::const_iterator it = archList.begin(); it != archList.end(); ++it)
    {
        AsteroidCubeArchEntry const& entry = *it;

        // The record is reset every iteration through CreateParms' default member
        // initialisers; the CAsteroid-specific fields are set below.
        CAsteroid::CreateParms parms;
        parms.MarkedByPlayerID = 0;
        // CAsteroid::Init copies CubeID to m_CubeID.
        parms.AsteroidID = 0;
        parms.CubeID = CubeID;

        // The rock's offset from the cube centre.
        Vector localOffset;
        Acquire3DMathEngine()->TransformMatrix(localOffset, Orient, entry.Extent);

        // The id is computed from the offset, before Pos is added.
        unsigned long asteroidLocalID = 0;
        if (!ComputeAsteroidID(localOffset, asteroidLocalID))
            continue;

        // The rock's FLID nickname.
        char nameBuf[64];
        std::sprintf(nameBuf, "%i%i", (int)CubeID, (int)asteroidLocalID);
        parms.ID = maker->CreateStaticID(nameBuf); // no null test on maker

        parms.OwnerField = Owner;
        parms.Pos.x = Pos.x + localOffset.x;
        parms.Pos.y = Pos.y + localOffset.y;
        parms.Pos.z = Pos.z + localOffset.z;
        // The rock's orientation.
        Matrix rockOrient;
        Acquire3DMathEngine()->MulMatrix(rockOrient, Orient, entry.Orient);
        parms.Orient = rockOrient;
        parms.AsteroidID = asteroidLocalID;
        parms.Mine = entry.Mine;
        parms.InstantKill = entry.InstantKill;

        // No null test on Alloc. The system id is set directly, not via CreateParms.
        // CreateInstance's result is discarded (the engine writes the id through
        // InitializeInstance).
        CObject* newObj = CObject::Alloc(CObject::CLASS_ASTEROID);
        CAsteroid* newAsteroid = static_cast<CAsteroid*>(newObj);
        newAsteroid->SetSystem(SystemID);
        newAsteroid->Open(entry.Arch);
        entry.Arch->CreateInstance(newObj);
        newAsteroid->Init(parms); // non-virtual CAsteroid::Init

        Asteroids.push_back(newObj);
    }
}

// Retail: 0x062a65c0
AsteroidMarker* AsteroidCube::GetChanges()
{
    // Only CUBE_STATE_ACTIVE or CUBE_STATE_FAR cubes report: one marker per asteroid, in list
    // order, linked through Next.
    if (Empty)
        return nullptr;

    AsteroidMarker* head = nullptr;
    if (State != CUBE_STATE_ACTIVE && State != CUBE_STATE_FAR)
        return head;

    AsteroidMarker* prev = nullptr;
    for (std::list<CObject*>::iterator it = Asteroids.begin(); it != Asteroids.end(); ++it)
    {
        CAsteroid* const rock = static_cast<CAsteroid*>(*it);
        AsteroidMarker* marker = new AsteroidMarker();
        marker->CubeID = CubeID;
        marker->AsteroidID = rock->GetAsteroidID();
        marker->ObjID = rock->GetID();
        marker->CubeActive = (State == CUBE_STATE_ACTIVE);
        marker->Mine = rock->IsMine();
        marker->InstantKill = rock->IsInstantKill();
        if (head == nullptr)
            head = marker;
        else
            prev->Next = marker;
        prev = marker;
    }
    return head;
}

// Retail: 0x062a66c0
bool AsteroidCube::ComputeAsteroidID(Vector const& posIn, unsigned long& outID)
{
    // Does not touch *this. Packs abs(nudged coord) >> 1 per axis (10 bits, sign in bit 9);
    // outID is written only on success.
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
// AsteroidSystem implementation
// ============================================================================

// Retail: 0x062a4250
AsteroidSystem::AsteroidSystem()
    : RefCount(0)
    , SystemID(0)
{
    // The original leaves FindIter unset; here it starts at end(), so FindNext before any
    // FindFirst returns null.
    FindIter = Fields.end();
}

// Retail: 0x062a42b0
AsteroidSystem::~AsteroidSystem()
{
    SystemID = 0;
    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->Release();
}

// Retail: 0x062a4410
AsteroidField* AsteroidSystem::CreateField()
{
    Fields.push_back(new AsteroidField());
    AsteroidField* field = Fields.back();
    ++field->m_RefCount;
    field->m_SystemID = SystemID;
    return field;
}

// Retail: 0x062a44c0
void AsteroidSystem::Update(IObjDB* objDB, float dt)
{
    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->FlushChanges();

    // Observer scan, re-tested against g_AsteroidObserverScan before every candidate.
    {
        // The IObjDB::GetNext cursor, built once.
        ObjDBCursor cursor(OBJ_SHIP_MASK);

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
            // dir is the negated third column of the rotation.
            Matrix const& rotation = candidate->GetTransform().rotation;
            Vector dir;
            dir.x = -rotation.e[0][2];
            dir.y = -rotation.e[1][2];
            dir.z = -rotation.e[2][2];

            // At most two nearby fields are populated per observer.
            int populatedCount = 0;
            for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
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

    for (std::list<AsteroidField*>::iterator it = Fields.begin(); it != Fields.end(); ++it)
        (*it)->Update(dt);
}

// Retail: 0x062a4600
int AsteroidSystem::AddRef()
{
    return ++RefCount;
}

// Retail: 0x062a4610
int AsteroidSystem::Release()
{
    // No self-delete at zero; CmnAsteroid::Unload handles that.
    return --RefCount;
}

// Retail: 0x062a4620
AsteroidField* AsteroidSystem::FindFirst()
{
    FindIter = Fields.begin();
    if (FindIter == Fields.end())
        return nullptr;
    return *FindIter;
}

// Retail: 0x062a4640
AsteroidField* AsteroidSystem::FindNext()
{
    if (FindIter == Fields.end())
        return nullptr;
    ++FindIter;
    if (FindIter == Fields.end())
        return nullptr;
    return *FindIter;
}

// ============================================================================
// Global registry (CmnAsteroid::Load/Unload/Find/Update/CreateAsteroidField)
// ============================================================================

// Retail: 0x062a3bb0
int __cdecl Load(unsigned systemID)
{
    // Returns 2 when already loaded, 1 when newly inserted.
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it != g_AsteroidSystems.end())
    {
        ++it->second.RefCount;
        return 2;
    }
    it = g_AsteroidSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                  std::forward_as_tuple()).first;
    ++it->second.RefCount;
    it->second.SystemID = systemID;
    return 1;
}

// Retail: 0x062a3e80
int __cdecl Unload(unsigned systemID)
{
    // Returns 0 when not found, 2 when still referenced, 1 when erased.
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
        return 0;
    if (--it->second.RefCount != 0)
        return 2;
    g_AsteroidSystems.erase(it);
    return 1;
}

// Retail: 0x062a3ef0
void __cdecl Update(IObjDB* objDB, float dt)
{
    // Only the system the object database belongs to is updated.
    Universe::ISystem const* const system = objDB->GetZoneDB();
    unsigned const currentSystemID = system->GetID();
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(currentSystemID);
    if (it != g_AsteroidSystems.end())
        it->second.Update(objDB, dt);
}

// Retail: 0x062a3f60
AsteroidField* __cdecl CreateAsteroidField(unsigned systemID)
{
    // An unregistered system is loaded and the caller gets no field this call.
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
    {
        Load(systemID);
        return nullptr;
    }
    return it->second.CreateField();
}

// Retail: 0x062a3fc0
AsteroidSystem* __cdecl Find(unsigned systemID)
{
    std::map<unsigned, AsteroidSystem>::iterator it = g_AsteroidSystems.find(systemID);
    if (it == g_AsteroidSystems.end())
        return nullptr;
    return &it->second;
}

}
