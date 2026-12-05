// CAsteroidField: one asteroid field, read from its INI section and updated each frame.
//
// load parses the field and update creates and frees its cubes around the observers. Declared in
// AsteroidSystem.h (namespace CmnAsteroid).
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp (062a3270..062a6100).

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h" // IObjInspect
#include "Common/IObjDB.h"
#include "Common/Universe.h" // Universe::get_zone / get_non_const_zone
#include "Math/X87Trig.h"        // retail's inline FSIN / FCOS (CAsteroidField::load)

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <utility>

namespace CmnAsteroid
{

// Variables local to this file.
namespace
{
    // .data 063eb7fc / 063eb7fd: byte flags initialised to 1 and never written in the module;
    // they gate populate_asteroids' grid and look-ahead candidates. 063eb7f0
    // (g_AsteroidObserverScan) is in AsteroidSystem.cpp.
    bool g_AsteroidGridSearch = true;
    bool g_AsteroidAheadSearch = true;
} // namespace

// ============================================================================
// CAsteroidField implementation
// ============================================================================

AsteroidField::AsteroidField()
    : m_RefCount(0)
    , m_Zone(nullptr)
    , m_Changes(nullptr)
    , m_ExclusionMgr(nullptr)
    , m_SystemID(0)
    , m_CubeSize(0xfa)
    , m_FillDist(1000)
    , m_EmptyFreq(0.0f)
{
    // FUN_062a4660. archList +0x00, RefCount +0x10, cube map +0x14, Zone / Changes /
    // m_ExclusionMgr +0x28 / +0x2c / +0x30, m_LootZones +0x34. Deviation: retail leaves SystemId
    // (+0x40) uninitialised (create_field sets it).
    for (int axis = 0; axis < 3; ++axis)
    {
        m_Rotations.angles[axis][0] = 0.0f;
        m_Rotations.angles[axis][1] = 1.5707963f;
        m_Rotations.angles[axis][2] = 3.14159265f;
        m_Rotations.angles[axis][3] = 4.71238898f;
    }
}

AsteroidField::~AsteroidField()
{
    // FUN_062a47a0, in retail order; then the member destructors.
    m_Cubes.clear();
    m_LootZones.clear();
    FlushChanges();
    if (m_ExclusionMgr != nullptr)
        delete m_ExclusionMgr;
}

void AsteroidField::Load(INIReader& reader, int cubeSizeParm)
{
    // FUN_062a4940. The second parameter is the cube size (same stores as set_cube_size).
    m_CubeSize = cubeSizeParm;
    archCubeSize = cubeSizeParm;

    static const float DEG_TO_RAD = 0.017453292f;

    if (!reader.ReadHeader())
        return;

    do
    {
        if (reader.IsHeader("Cube"))
        {
            if (reader.ReadValue())
            {
                do
                {
                    // The unrounded value times DAT_0639d210, one rounding to float.
                    if (reader.IsValue("xaxis_rotation"))
                    {
                        for (unsigned index = 0; index < 4; ++index)
                            m_Rotations.angles[0][index] = (float)(reader.ValueNum(index) * DEG_TO_RAD);
                    }
                    else if (reader.IsValue("yaxis_rotation"))
                    {
                        for (unsigned index = 0; index < 4; ++index)
                            m_Rotations.angles[1][index] = (float)(reader.ValueNum(index) * DEG_TO_RAD);
                    }
                    else if (reader.IsValue("zaxis_rotation"))
                    {
                        for (unsigned index = 0; index < 4; ++index)
                            m_Rotations.angles[2][index] = (float)(reader.ValueNum(index) * DEG_TO_RAD);
                    }
                    else if (reader.IsValue("asteroid"))
                    {
                        // The archetype is used without a null test.
                        IDString nameID;
                        nameID.m_ID = CreateID(reader.GetValueString(0));
                        Archetype::CAsteroidArchetype* const arch =
                            Archetype::GetAsteroid(Archetype::GetAsteroidID(nameID));
                        arch->Load();
                        if (arch->m_Companion != nullptr)
                            Archetype::CliObjLoad(arch->m_Companion, 0);

                        // See the entry's comment in AsteroidSystem.h for the release that
                        // balances Root::load.
                        archList.push_back(AsteroidCubeArchEntry());
                        AsteroidCubeArchEntry& entry = archList.back();
                        entry.arch = arch;

                        // Values 1 and 2 are rounded to float, value 3 stays unrounded until
                        // after its clamp to [-1, 1] (unordered keeps the value). Times
                        // m_CubeSize * 0.5 (double DAT_0639df88), one rounding.
                        float extentX = reader.GetValueFloat(1);
                        float extentY = reader.GetValueFloat(2);
                        double extentZ = reader.ValueNum(3);
                        if (extentX < -1.0f)
                            extentX = -1.0f;
                        else if (extentX > 1.0f)
                            extentX = 1.0f;
                        if (extentY < -1.0f)
                            extentY = -1.0f;
                        else if (extentY > 1.0f)
                            extentY = 1.0f;
                        if (extentZ < -1.0)
                            extentZ = -1.0;
                        else if (extentZ > 1.0)
                            extentZ = 1.0;
                        double const halfCube = (double)archCubeSize * 0.5;
                        entry.extent.x = (float)(halfCube * extentX);
                        entry.extent.y = (float)(halfCube * extentY);
                        entry.extent.z = (float)(halfCube * (float)extentZ);

                        // Retail reads them in the order 5, 4, 6.
                        float angleX = 0.0f;
                        float angleY = 0.0f;
                        float angleZ = 0.0f;
                        if (reader.IsValueEmpty(4) || reader.IsValueEmpty(5) ||
                            reader.IsValueEmpty(6))
                        {
                            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                                  "E:\\FL\\Scratch\\Source\\Common\\CAsteroidSystem.cpp", 0x167,
                                  "invalid rotation specified for an asteroid");
                        }
                        else
                        {
                            angleY = reader.GetValueFloat(5);
                            angleX = reader.GetValueFloat(4);
                            angleZ = reader.GetValueFloat(6);
                        }

                        // Identity, then three row rotations. cos is rounded to float, sin
                        // and R stay unrounded.
                        Matrix& entryOrient = entry.orient;
                        for (int row = 0; row < 3; ++row)
                            for (int col = 0; col < 3; ++col)
                                entryOrient.e[row][col] = (row == col) ? 1.0f : 0.0f;
                        {
                            // Rows 1 and 2 by AngleX.
                            double const r = (double)angleX * DEG_TO_RAD;
                            double const c = X87CosF(r);
                            double const s = X87Sin(r);
                            for (int col = 0; col < 3; ++col)
                            {
                                double const a = entryOrient.e[1][col];
                                double const b = entryOrient.e[2][col];
                                entryOrient.e[1][col] = (float)(c * a - s * b);
                                entryOrient.e[2][col] = (float)(a * s + c * b);
                            }
                        }
                        {
                            // Rows 0 and 2 by AngleY.
                            double const r = (double)angleY * DEG_TO_RAD;
                            double const c = X87CosF(r);
                            double const s = X87Sin(r);
                            for (int col = 0; col < 3; ++col)
                            {
                                double const a = entryOrient.e[0][col];
                                double const b = entryOrient.e[2][col];
                                entryOrient.e[0][col] = (float)(c * a + s * b);
                                entryOrient.e[2][col] = (float)(c * b - a * s);
                            }
                        }
                        {
                            // Rows 0 and 1 by AngleZ.
                            double const r = (double)angleZ * DEG_TO_RAD;
                            double const c = X87CosF(r);
                            double const s = X87Sin(r);
                            for (int col = 0; col < 3; ++col)
                            {
                                double const a = entryOrient.e[0][col];
                                double const b = entryOrient.e[1][col];
                                entryOrient.e[0][col] = (float)(c * a - s * b);
                                entryOrient.e[1][col] = (float)(a * s + c * b);
                            }
                        }

                        entry.mine = false;
                        entry.instantKill = false;
                        if (!reader.IsValueEmpty(7))
                        {
                            char const* flag = reader.GetValueString(7);
                            if (std::strcmp(flag, "mine") == 0)
                                entry.mine = true;
                            else if (std::strcmp(flag, "instant_kill") == 0)
                                entry.instantKill = true;
                        }
                    }
                } while (reader.ReadValue());
            }
        }
        else if (reader.IsHeader("Exclusion Zones"))
        {
            if (m_ExclusionMgr == nullptr)
                m_ExclusionMgr = new Exclusion::CAsteroidExclusionZoneMgr();

            if (reader.ReadValue())
            {
                do
                {
                    if (reader.IsValue("exclusion"))
                    {
                        // Retail calls the const get_zone overload here (get_non_const_zone is
                        // used for the LootableZone "zone" key below).
                        char const* name = reader.GetValueString(0);
                        Universe::IZone const* found = Universe::GetZone(m_SystemID, name);
                        if (found == nullptr)
                        {
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: AsteroidField linked to missing Exclusion Zone (%s) in file named (%s)",
                                  "E:\\FL\\Scratch\\Source\\Common\\CAsteroidSystem.cpp", 0x18c, name,
                                  reader.GetFileName());
                        }
                        else
                        {
                            m_ExclusionMgr->push_back(found, m_Zone);
                        }
                    }
                    else if (reader.IsValue("exclude_billboards"))
                    {
                        // ftol of the unrounded value; back()+0x08.
                        int const count = (int)reader.ValueNum(0);
                        if (count > 0)
                            m_ExclusionMgr->back()->m_ExcludeBillboards = 1;
                    }
                    else if (reader.IsValue("billboard_count"))
                    {
                        // back()+0x10
                        int const count = (int)reader.ValueNum(0);
                        if (count > 0)
                            m_ExclusionMgr->back()->m_BillboardCount = (float)count;
                    }
                    else if (reader.IsValue("exclude_dynamic_asteroids"))
                    {
                        // back()+0x09, only for sphere or ellipsoid zones. No null tests.
                        int const count = (int)reader.ValueNum(0);
                        if (count > 0)
                        {
                            Exclusion::AsteroidExclusionZone* const back = m_ExclusionMgr->back();
                            unsigned const shape = back->m_ZonePtr->GetShape();
                            if (shape == Universe::ZONE_SHAPE_SPHERE || shape == Universe::ZONE_SHAPE_ELLIPSOID)
                                back->m_ExcludeDynamicAsteroids = 1;
                        }
                    }
                    else if (reader.IsValue("empty_cube_frequency"))
                    {
                        // The unrounded value is tested; below 0 or unordered is skipped.
                        // back()+0x0c.
                        double const freq = reader.ValueNum(0);
                        if (freq >= 0.0)
                            m_ExclusionMgr->back()->m_EmptyCubeFrequency = (float)freq;
                    }
                } while (reader.ReadValue());
            }
        }
        else if (reader.IsHeader("LootableZone"))
        {
            // The entry (operator new(0x28)) is allocated before the value loop and handed to
            // the zone below, whose SetLootableInfo frees the previous one with free(), hence
            // malloc. Retail quirks kept: an entry no zone takes leaks, and a failed allocation
            // crashes on the later stores.
            LootableZoneEntry* const entry = static_cast<LootableZoneEntry*>(std::malloc(sizeof(LootableZoneEntry)));
            if (entry != nullptr)
            {
                entry->asteroidLootContainerID.m_ID = 0;
                entry->dynamicLootContainerID.m_ID = 0;
                entry->asteroidLootCommodityID.m_ID = 0;
                entry->dynamicLootCommodityID.m_ID = 0;
                entry->asteroidLootCountMin = 1;
                entry->asteroidLootCountMax = 1;
                entry->dynamicLootCountMin = 1;
                entry->dynamicLootCountMax = 1;
                entry->asteroidLootDifficulty = 100;
                entry->dynamicLootDifficulty = 1;
            }

            bool hasDynamicLoot = false;
            Universe::IZone* namedZone = nullptr;

            if (reader.ReadValue())
            {
                do
                {
                    if (reader.IsValue("dynamic_loot_container"))
                    {
                        entry->dynamicLootContainerID.m_ID = CreateID(reader.GetValueString(0));
                        hasDynamicLoot = true;
                    }
                    else if (reader.IsValue("dynamic_loot_commodity"))
                    {
                        entry->dynamicLootCommodityID.m_ID = CreateID(reader.GetValueString(0));
                        hasDynamicLoot = true;
                    }
                    else if (reader.IsValue("zone"))
                    {
                        // A later "zone" line overwrites it, null included.
                        namedZone = Universe::GetNonConstZone(m_SystemID, reader.GetValueString(0));
                    }
                    else if (reader.IsValue("dynamic_loot_count"))
                    {
                        // +0x18 / +0x1c
                        int minimum = (int)reader.ValueNum(0);
                        int maximum = (int)reader.ValueNum(1);
                        if (minimum < 1)
                            minimum = 1;
                        if (maximum < 1)
                            maximum = 1;
                        if (maximum < minimum)
                            minimum = maximum;
                        entry->dynamicLootCountMin = minimum;
                        entry->dynamicLootCountMax = maximum;
                    }
                    else if (reader.IsValue("dynamic_loot_difficulty"))
                    {
                        // +0x24
                        int difficulty = (int)reader.ValueNum(0);
                        if (difficulty < 1)
                            difficulty = 1;
                        else if (difficulty > 100)
                            difficulty = 100;
                        entry->dynamicLootDifficulty = difficulty;
                    }
                    // Retail also tests "asteroid_loot_container" / "_commodity" / "_count" /
                    // "_difficulty" but stores nothing for them (see LootableZoneEntry).
                } while (reader.ReadValue());

                if (!hasDynamicLoot)
                    continue;

                if (namedZone != nullptr)
                {
                    namedZone->SetLootableInfo(entry);   // slot +0x8c
                    m_LootZones.push_back(namedZone);
                }
                else if (m_Zone != nullptr)
                {
                    // The field's own zone (+0x28) takes it; not added to m_LootZones.
                    m_Zone->SetLootableInfo(entry);
                }
                else
                {
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: loot zone information attached to asteroid field (%s) that has no zone",
                          "E:\\FL\\Scratch\\Source\\Common\\CAsteroidSystem.cpp", 0x246,
                          reader.GetFileName());
                }
            }
        }
    } while (reader.ReadHeader());
}

// Helpers local to this file.
namespace
{
    // The nudge-then-ftol idiom (see NudgeTruncate in AsteroidSystem.cpp). Takes double
    // because populate_asteroids nudges one coordinate that is still unrounded on the x87 stack.
    inline int TruncWithEpsilon(double v)
    {
        double const nudged = (v > 0.0) ? v + (double)0.1f : v - (double)0.1f;
        return (int)(long long)nudged;
    }
} // namespace

unsigned long AsteroidField::CreateCubeID(Vector const& pos)
{
    // FUN_062a3270. The +/-0.1 nudge guards exact grid boundaries; it is not a round-to-nearest.
    int const halfSize = (int)(long long)(((double)m_CubeSize + 1.0) * 0.5);

    Vector snapped;
    snapped.x = (float)ClosestCubeCoord(TruncWithEpsilon(pos.x), m_CubeSize, halfSize);
    snapped.y = (float)ClosestCubeCoord(TruncWithEpsilon(pos.y), m_CubeSize, halfSize);
    snapped.z = (float)ClosestCubeCoord(TruncWithEpsilon(pos.z), m_CubeSize, halfSize);
    return ComputeCubeID(snapped);
}

Vector AsteroidField::ClosestCubePos(Vector const& pos)
{
    // FUN_062a5ee0. create_cube_id's snap without the hash.
    int const halfSize = (int)(long long)(((double)m_CubeSize + 1.0) * 0.5);

    Vector snapped;
    snapped.x = (float)ClosestCubeCoord(TruncWithEpsilon(pos.x), m_CubeSize, halfSize);
    snapped.y = (float)ClosestCubeCoord(TruncWithEpsilon(pos.y), m_CubeSize, halfSize);
    snapped.z = (float)ClosestCubeCoord(TruncWithEpsilon(pos.z), m_CubeSize, halfSize);
    return snapped;
}

void AsteroidField::Update(float dt)
{
    // FUN_062a52a0. Far only when m_StateTimer is strictly above 3.0f (DAT_0639dfd4); unordered
    // is Near.
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end(); ++it)
    {
        AsteroidCube& cube = it->second;
        if (cube.m_State == CUBE_STATE_UNKNOWN)
        {
            cube.m_StateTimer += dt;
            cube.m_State = (cube.m_StateTimer > 3.0f) ? CUBE_STATE_FAR : CUBE_STATE_NEAR;
        }
    }
}

float AsteroidField::GetImmersion(Vector const& pos)
{
    // FUN_062a53a0. Tail jump into IZoneImmersion::GetImmersion (slot 0).
    if (m_Zone == nullptr)
        return 1.0f;
    return m_Zone->GetImmersion(pos);
}

bool AsteroidField::NearField(Vector const& pos)
{
    // FUN_062a53c0
    if (m_Zone == nullptr)
        return true;

    float const margin = (float)((double)(m_CubeSize + m_FillDist) * (double)1.74f);   // DAT_0639dfdc

    Vector const& center = m_Zone->GetPos();
    Vector delta;
    delta.x = pos.x - center.x;
    delta.y = pos.y - center.y;
    delta.z = pos.z - center.z;

    // DistSq (sum order x, z, y) is stored to a float but compared unrounded.
    double const reach = (double)m_Zone->GetRadius() + (double)margin;
    double const distSqWide = (double)delta.x * delta.x + (double)delta.z * delta.z +
                              (double)delta.y * delta.y;
    float const distSq = (float)distSqWide;
    if (distSqWide > reach * reach)
        return false;

    // The root is compared unrounded with 1e-4f (DAT_0639dfd8; unordered gives 0 excess), but
    // Dir uses the float Dist. GetRadiusAlong is slot +0x40.
    double const distWide = std::sqrt((double)distSq);
    float const dist = (float)distWide;
    double excess;
    if (distWide > (double)0.0001f)
    {
        double const invDist = 1.0 / (double)dist;
        Vector dir;
        dir.x = (float)(delta.x * invDist);
        dir.y = (float)(delta.y * invDist);
        dir.z = (float)(delta.z * invDist);
        excess = (double)dist - (double)m_Zone->GetRadiusAlong(dir);
    }
    else
    {
        excess = 0.0;
    }

    // Unordered is false.
    return excess <= (double)margin;
}

float AsteroidField::NearFieldFraction(Vector const& pos, float dist)
{
    // FUN_062a54e0
    if (m_Zone == nullptr)
        return 1.0f;

    // Non-positive or unordered Dist takes the default (DAT_0639dfe0 = 1.2f).
    if (!(dist > 0.0f))
        dist = (float)((double)(m_FillDist + m_CubeSize) * (double)1.2f);

    Vector const& center = m_Zone->GetPos();
    Vector delta;
    delta.x = pos.x - center.x;
    delta.y = pos.y - center.y;
    delta.z = pos.z - center.z;

    double const reach = (double)m_Zone->GetRadius() + (double)dist;
    double const distSqWide = (double)delta.x * delta.x + (double)delta.z * delta.z +
                              (double)delta.y * delta.y;
    float const distSq = (float)distSqWide;
    if (distSqWide > reach * reach)
        return 0.0f;

    // Unlike near_field: no small-length test, and the reciprocal is of the unrounded root.
    double const lenWide = std::sqrt((double)distSq);
    float const len = (float)lenWide;
    double const invLen = 1.0 / lenWide;
    Vector dir;
    dir.x = (float)(delta.x * invLen);
    dir.y = (float)(delta.y * invLen);
    dir.z = (float)(delta.z * invLen);
    double const excess = (double)len - (double)m_Zone->GetRadiusAlong(dir);

    // Unordered gives 0. Retail leaves the result unrounded in ST0; its only consumer
    // (freelancer.exe 0052241f) stores it as a float at once.
    if (!(excess <= (double)dist))
        return 0.0f;
    return (float)(1.0 - excess / (double)dist);
}

void AsteroidField::FlushChanges()
{
    // FUN_062a5600. Far cubes are erased (FUN_062a6c60), the others reset to Unknown; then the
    // cached marker chain (+0x2c) is freed (recursive dtor FUN_062a56e0).
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end();)
    {
        if (it->second.m_State == CUBE_STATE_FAR)
        {
            it = m_Cubes.erase(it);
        }
        else
        {
            it->second.m_State = CUBE_STATE_UNKNOWN;
            ++it;
        }
    }
    if (m_Changes != nullptr)
        delete m_Changes;
    m_Changes = nullptr;
}

AsteroidMarker* AsteroidField::GetChanges()
{
    // FUN_062a5300. Builds and caches (+0x2c) the concatenation of every cube's markers in tree
    // order.
    if (m_Changes != nullptr)
        return m_Changes;

    AsteroidMarker* tail = nullptr;
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end(); ++it)
    {
        AsteroidMarker* cubeChanges = it->second.GetChanges();
        if (cubeChanges == nullptr)
            continue;
        if (m_Changes == nullptr)
        {
            m_Changes = cubeChanges;
            tail = cubeChanges;
        }
        else
        {
            while (tail->next != nullptr)
                tail = tail->next;
            tail->next = cubeChanges;
        }
    }
    return m_Changes;
}

AsteroidCube* AsteroidField::FindCube(unsigned long cubeIDValue)
{
    // FUN_062a6100
    std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.find(cubeIDValue);
    if (it == m_Cubes.end())
        return nullptr;
    return &it->second;
}

void AsteroidField::PopulateAsteroidsInternal(Vector const& pos, Vector const& candidate, float distSqThreshold)
{
    // FUN_062a5ab0. An exclusion zone's "empty_cube_frequency" (returned through
    // is_excluded's out value) overrides m_EmptyFreq when it is >= 0 (NaN does not). An existing
    // cube that is not Active/Near is marked Near when within the threshold; a new cube is
    // created when within the threshold and the zone immersion is nonzero.
    float freqOverride = m_EmptyFreq;
    bool notExcluded = true;
    if (m_ExclusionMgr != nullptr)
    {
        float outDist = -1.0f;
        notExcluded = !m_ExclusionMgr->IsExcluded(candidate, Exclusion::EOT_CMN_ASTEROID, &outDist);
        if (notExcluded && outDist >= 0.0f)
            freqOverride = outDist;
    }

    // The cube id is computed before either bail-out is tested.
    unsigned long const cubeIDValue = ComputeCubeID(candidate);
    if (cubeIDValue == 0)
        return;
    if (!notExcluded)
        return;

    AsteroidCube* existing = FindCube(cubeIDValue);
    if (existing != nullptr)
    {
        if (existing->m_State == CUBE_STATE_ACTIVE || existing->m_State == CUBE_STATE_NEAR)
            return;

        // FUN_06288800 rounds each component to float; the sum (z, y, x order) is not rounded.
        Vector delta;
        delta.x = pos.x - candidate.x;
        delta.y = pos.y - candidate.y;
        delta.z = pos.z - candidate.z;
        double distSq = (double)delta.z * delta.z + (double)delta.y * delta.y;
        distSq += (double)delta.x * delta.x;
        // Strictly below; NaN leaves the cube alone.
        if (distSq < (double)distSqThreshold)
        {
            existing->m_State = CUBE_STATE_NEAR;
            existing->m_StateTimer = 0.0f;
        }
        return;
    }

    Vector delta;
    delta.x = pos.x - candidate.x;
    delta.y = pos.y - candidate.y;
    delta.z = pos.z - candidate.z;
    double distSq = (double)delta.z * delta.z + (double)delta.y * delta.y;
    distSq += (double)delta.x * delta.x;
    if (!(distSq < (double)distSqThreshold))
        return;

    // No null test on Zone. Only an exact 0.0f bails; NaN builds the cube.
    if (m_Zone->GetImmersion(candidate) == 0.0f)
        return;

    // Retail builds a temporary cube, copies it into a (CubeId, cube) pair (copy ctor
    // FUN_062a3070) and inserts that (FUN_062a6a50); building in place gives the same node.
    AsteroidCube& newCube = m_Cubes.emplace(std::piecewise_construct,
        std::forward_as_tuple(cubeIDValue), std::forward_as_tuple(this)).first->second;
    newCube.m_State = CUBE_STATE_ACTIVE;
    newCube.m_Size = m_CubeSize;
    newCube.m_SystemID = m_SystemID;
    newCube.Init(candidate, cubeIDValue, this, m_Rotations, freqOverride);
}

void AsteroidField::PopulateAsteroids(Vector const& pos, Vector const& dir)
{
    // FUN_062a5710. Pos and Dir are an observer's position and negated forward axis. Populates
    // the 2x2x2 grid cubes around Pos, then one cube ahead along Dir. The grid threshold uses
    // 0.99 (double DAT_0639dfe8).
    Vector const grid = ClosestCubePos(pos);
    double const scaledSize = (double)m_CubeSize * 0.99;
    float const distSqThresholdGrid = (float)(scaledSize * scaledSize);

    if (g_AsteroidGridSearch)                                     // DAT_063eb7fc
    {
        // Unordered gives -m_CubeSize.
        int const offsetX = (pos.x > grid.x) ? m_CubeSize : -m_CubeSize;
        int const offsetY = (pos.y > grid.y) ? m_CubeSize : -m_CubeSize;
        int const offsetZ = (pos.z > grid.z) ? m_CubeSize : -m_CubeSize;

        // z outer, y middle, x inner (retail order).
        for (int cz = 0; cz < 2; ++cz)
        {
            for (int cy = 0; cy < 2; ++cy)
            {
                for (int cx = 0; cx < 2; ++cx)
                {
                    Vector candidate;
                    candidate.x = (cx != 0) ? (float)((double)offsetX + grid.x) : grid.x;
                    candidate.y = (cy != 0) ? (float)((double)offsetY + grid.y) : grid.y;
                    candidate.z = (cz != 0) ? (float)((double)offsetZ + grid.z) : grid.z;
                    PopulateAsteroidsInternal(pos, candidate, distSqThresholdGrid);
                }
            }
        }
    }

    if (g_AsteroidAheadSearch)                                    // DAT_063eb7fd
    {
        // x87 rounding differs per axis, as in retail: x rounds once, y keeps the final sum
        // unrounded, z rounds every step. 1.25f is DAT_0639dfe4.
        double const c = (double)m_CubeSize;
        float const aheadX = (float)(c * dir.x * 1.25 + pos.x);
        float const scaledY = (float)(c * dir.y);
        double const aheadYWide = (double)scaledY * 1.25 + pos.y;
        float const scaledZ = (float)(c * dir.z);
        float const scaledZ125 = (float)((double)scaledZ * 1.25);
        float const aheadZ = (float)((double)scaledZ125 + pos.z);

        int const snapX = TruncWithEpsilon(aheadX);
        int const snapY = TruncWithEpsilon(aheadYWide);
        int const snapZ = TruncWithEpsilon(aheadZ);
        int const halfSize = (int)(long long)((c + 1.0) * 0.5);
        Vector candidate;
        candidate.x = (float)ClosestCubeCoord(snapX, m_CubeSize, halfSize);
        candidate.y = (float)ClosestCubeCoord(snapY, m_CubeSize, halfSize);
        candidate.z = (float)ClosestCubeCoord(snapZ, m_CubeSize, halfSize);

        PopulateAsteroidsInternal(pos, candidate, 1000000.0f);
    }
}

int AsteroidField::GetCubeSize()
{
    // FUN_062a33b0
    return m_CubeSize;
}

void AsteroidField::SetSystem(unsigned systemIDValue)
{
    // FUN_062a33e0 (+0x40)
    m_SystemID = systemIDValue;
}

AxisRotations& AsteroidField::GetAxisRotations()
{
    // FUN_0629d990 (+0x50)
    return m_Rotations;
}

Exclusion::CAsteroidExclusionZoneMgr* AsteroidField::GetExclusionMgr()
{
    // FUN_063275a0 (+0x30)
    return m_ExclusionMgr;
}

Universe::IZone const* AsteroidField::GetLootableZone(Vector const& pos) const
{
    // FUN_062a5e80. The first m_LootZones entry (+0x38) with nonzero immersion at Pos.
    for (std::list<Universe::IZone*>::const_iterator it = m_LootZones.begin();
         it != m_LootZones.end(); ++it)
    {
        if ((*it)->GetImmersion(pos) != 0.0f)
            return *it;
    }

    // Zone slot 0x7c (FUN_06262dd0, +0x84) is the loot entry installed by slot 0x8c. Retail
    // dereferences Zone unconditionally.
    if (m_Zone->GetLootableInfo() != nullptr)
        return m_Zone;
    return nullptr;
}

void AsteroidField::SetCubeSize(int size)
{
    // FUN_062a33a0 (+0x44 and +0x0c)
    m_CubeSize = size;
    archCubeSize = size;
}

void AsteroidField::SetFillDist(int dist)
{
    // FUN_062a33c0
    m_FillDist = dist;
}

void AsteroidField::SetEmptyFreq(float freq)
{
    // FUN_062a33d0
    m_EmptyFreq = freq;
}

void AsteroidField::SetZone(Universe::IZone const* inZone)
{
    // FUN_0633bae0 (ICF-folded with CECargo::SetCount), +0x28
    m_Zone = const_cast<Universe::IZone*>(inZone);
}

int AsteroidField::AddRef()
{
    // FUN_062a5e40
    return ++m_RefCount;
}

int AsteroidField::Release()
{
    // FUN_062a5e50
    int newCount = --m_RefCount;
    if (newCount == 0)
        delete this;
    return newCount;
}

}
