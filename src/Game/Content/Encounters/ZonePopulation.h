// The zone population block of a system zone (ZonePopulation, zone +0x18) with its density
// restrictions, and the TU30 encounter-density globals. The code is in ZonePopulation.cpp.
//
// Retail: Content.dll, TU30.

#pragma once

#include "NPCs/ContentSpaceObj.h"

#include "Common/FLIDMaker.h"      // ID_String
#include "EncounterParameters.h" // ZoneEncounter

#include <list>
#include <vector>

class INIReader;
struct CSystemInfo;
struct SystemZone;
struct SpawnRequest;

// "density_restriction = count, type" list element (8 bytes; FUN_06f305b0 copies it).
struct DensityRestriction
{
    int MaxCount;               // +0x00 get_value_int(0)
    IDString Type;             // +0x04 CreateID(get_value_string(1))
};

// Ctor FUN_06ef8f90, value parser FUN_06ef9000, validation FUN_06ef9dd0.
struct ZonePopulation
{
private:
    int m_Density = 0;                                   // +0x00 zone "density" (FUN_06fa7980)
    float m_RepopTime = 10.0f;                            // +0x04 zone "repop_time"
    bool m_Valid = false;                                // +0x08 FUN_06ef9dd0 result
    bool m_HasPopulationKeys = false;                    // +0x09 set by every key FUN_06ef9000 takes
    float m_TradelaneAttack = 0.0f;                       // +0x0c "tradelane_attack" * 0.01
    std::list<DensityRestriction> m_DensityRestrictions; // +0x10 "density_restriction"
    // +0x1c / +0x30 (3.0f / -1.0f): written only by the ctor FUN_06ef8f90; the TU30 population
    // functions (FUN_06ef9000, FUN_06ef95d0, FUN_06ef9dd0) do not read them.
    float Field_0x1c = 3.0f;
    // +0x20 "encounter" (EncounterParameters.h); element dtor FUN_06ef93c0 / its twin
    // FUN_06ef94e0, insert FUN_06efa050.
    std::vector<ZoneEncounter> m_Encounters;
    float Field_0x30 = -1.0f;                           // +0x30 -1.0f from the ctor FUN_06ef8f90 only; see +0x1c
    bool m_PopulationAdditive = true;                    // +0x34 "population_additive"
    int m_MaxBattleSize = 0;                              // +0x38 "max_battle_size"
    float m_ReliefTime = 15.0f;                           // +0x3c "relief_time"
    CSystemInfo* m_System = nullptr;                      // +0x40 written by FUN_06ef9000

public:
    // FUN_06ef9000: one [Zone] value; false when the key is not a population key.
    bool ParseValue(INIReader* reader, CSystemInfo* inSystem, SystemZone* zone);
    // FUN_06ef9dd0: bValid = every encounter passes FUN_06ef52d0(0).
    bool Validate();

    // FUN_06ef95d0 (caller SpacePop FUN_06f5b690): every encounter refreshes at *Time
    // (failures are erased; bValid drops when none is left) and spawns its starred
    // formations; then, when RollSpawnChance allows, encounters are drawn by chance (rand)
    // until one spawns. Returns the number of ships created.
    int Populate(SpawnRequest const* request, float const* time, float const* densityScale,
                 unsigned int const* maxDensity);
    // FUN_06ef9940: the chance of a spawn -- clamp((MaxDensity * Scale - ships
    // within the density radius) / (m_RepopTime / Scale), 0, 1) -- against rand(). MaxDensity -1
    // means the zone's own density. False (without rand) when the zone is already full.
    bool RollSpawnChance(SpaceObjPlacement const* placement, float const* densityScale,
                         unsigned int const* maxDensity);
    // FUN_06ef9a60 (caller SpacePop FUN_06f5beb0): as Populate without the chance roll; the
    // draw repeats (a successful encounter stays in the pool) until the ships created reach
    // *MaxCount or the pool empties.
    int PopulateUpTo(SpawnRequest const* request, float const* time, unsigned int const* maxCount);
    // FUN_06ef9dc0: the density; the callers compare it unsigned and widen it to 64 bits
    // before converting it to floating point.
    unsigned int GetDensity() const
    {
        return (unsigned int)m_Density;
    }

    void SetDensity(int value) { m_Density = value; }
    float GetRepopTime() const { return m_RepopTime; }
    void SetRepopTime(float value) { m_RepopTime = value; }
    bool HasPopulationKeys() const { return m_HasPopulationKeys; }
    float GetTradelaneAttack() const { return m_TradelaneAttack; }
    std::vector<ZoneEncounter> const& GetEncounters() const { return m_Encounters; }
    bool IsPopulationAdditive() const { return m_PopulationAdditive; }
    int GetMaxBattleSize() const { return m_MaxBattleSize; }
    float GetReliefTime() const { return m_ReliefTime; }

private:
    // Shared head of Populate / PopulateUpTo: every encounter refreshes at *Time; the ones that
    // fail are erased (m_Valid drops when the list becomes empty), the others spawn their
    // starred formations. Returns the ships created.
    int RefreshAndSpawnStarred(SpawnRequest const* request, float const* time);
};

// TU30 static-init globals (LAB_06ef8f40 / 8f50 / 8f70 / 8f80).
extern float g_EncounterDensityRadiusSP;     // DAT_06fcf300 = 3750 (single-player density radius)
extern float g_EncounterDensityRadiusMP;     // DAT_06fcf2fc = 850 * 2 + 7500 = 9200
extern float g_EncounterRestrictionCone;     // DAT_06fcf2f8 = 3750 (density_restriction cone range)
// DAT_06fcf2f4 = 2700: read by TU53 (SpawnPlacement.cpp): the search range of the
// non-arrival spawn placement points.
extern float g_EncounterPlacementRange;
