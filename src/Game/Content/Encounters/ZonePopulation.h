// The zone population block of a system zone (ZonePopulation) with its density
// restrictions, and the encounter-density globals. The code is in ZonePopulation.cpp.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"

#include "Common/FLIDMaker.h"
#include "EncounterParameters.h"

#include <list>
#include <vector>

class INIReader;
struct CSystemInfo;
struct SystemZone;
struct SpawnRequest;

// "density_restriction = count, type" list element.
struct DensityRestriction
{
    int MaxCount;               // GetValueInt(0)
    IDString Type;             // CreateID(GetValueString(1))
};

// The population keys of one [Zone]: its encounters, density restrictions and spawn limits.
struct ZonePopulation
{
    int Density = 0;                                   // zone "density"
    float RepopTime = 10.0f;                            // zone "repop_time"
    bool Valid = false;                                // Validate result
    bool PopulationKeysRead = false;                    // set by every key ParseValue takes
    float TradelaneAttack = 0.0f;                       // "tradelane_attack" * 0.01
    std::list<DensityRestriction> DensityRestrictions; // "density_restriction"
    // The original has a float here that the constructor sets to 3.0; nothing reads it.
    // "encounter" (EncounterParameters.h).
    std::vector<ZoneEncounter> Encounters;
    // The original has a float here that the constructor sets to -1.0; nothing reads it.
    bool PopulationAdditive = true;                    // "population_additive"
    int MaxBattleSize = 0;                              // "max_battle_size"
    float ReliefTime = 15.0f;                           // "relief_time"
    CSystemInfo* System = nullptr;                      // written by ParseValue

    // One [Zone] value; false when the key is not a population key.
    bool ParseValue(INIReader* reader, CSystemInfo* inSystem, SystemZone* zone);
    // Valid = every encounter passes Refresh(0).
    bool Validate();

    // Caller SpacePop. Every encounter refreshes at *time
    // (failures are erased; Valid drops when none is left) and spawns its starred
    // formations; then, when RollSpawnChance allows, encounters are drawn by chance (rand)
    // until one spawns. Returns the number of ships created.
    int Populate(SpawnRequest const* request, float const* time, float const* densityScale,
                 unsigned int const* maxDensity);
    // The chance of a spawn -- clamp((*maxDensity * *densityScale - ships within the density
    // radius) / (RepopTime / *densityScale), 0, 1) -- against rand(). *maxDensity -1 means
    // the zone's own density. False (without rand) when the zone is already full.
    bool RollSpawnChance(SpaceObjPlacement const* placement, float const* densityScale,
                         unsigned int const* maxDensity);
    // Caller SpacePop. As Populate without the chance roll; the
    // draw repeats (a successful encounter stays in the pool) until the ships created reach
    // *maxCount or the pool empties.
    int PopulateUpTo(SpawnRequest const* request, float const* time, unsigned int const* maxCount);
    // The density; the callers compare it unsigned and widen it to 64 bits
    // before converting it to floating point.
    unsigned int GetDensity() const
    {
        return (unsigned int)Density;
    }


private:
    // Shared head of Populate / PopulateUpTo: every encounter refreshes at *time; the ones that
    // fail are erased (Valid drops when the list becomes empty), the others spawn their
    // starred formations. Returns the ships created.
    int RefreshAndSpawnStarred(SpawnRequest const* request, float const* time);
};

// The encounter-density globals.
extern float g_EncounterDensityRadiusSP;     // 3750, the single-player density radius
extern float g_EncounterDensityRadiusMP;     // 850 * 2 + 7500 = 9200
extern float g_EncounterRestrictionCone;     // 3750, the density_restriction cone range
// 2700, read by SpawnPlacement.cpp: the search range of the non-arrival spawn placement
// points.
extern float g_EncounterPlacementRange;
