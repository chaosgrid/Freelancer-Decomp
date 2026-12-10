// The zone population block of a system zone (ZonePopulation, declared in ZonePopulation.h):
// parsing a zone's "encounter" lines, validating them and spawning the encounters around a ship.
//
// Retail: Content.dll.

#include "Bases/BaseSupport.h"
#include "Bases/BaseDB.h"
#include "Bases/GenericScripts.h"
#include "Comms/Voices.h"
#include "Bases/LootProps.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/FactionProps.h"
#include "NPCs/PilotPersonalities.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------
// The zone population block (ZonePopulation.h). The constructor is the member initialisers
// of ZonePopulation.
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Reads past the "faction" lines that follow an "encounter" line; the first other line is
    // put back.
    void SkipFactionLines(INIReader* reader)
    {
        for (;;)
        {
            INIReader::State saved;
            reader->GetState(saved);
            if (!reader->ReadValue())
                return;
            if (!reader->IsValue("faction"))
            {
                reader->SetState(saved);
                return;
            }
        }
    }
} // namespace

// Retail: 0x06ef9000
bool ZonePopulation::ParseValue(INIReader* reader, CSystemInfo* inSystem, SystemZone* zone)
{
    System = inSystem;
    if (reader->IsValue("encounter"))
    {
        // "encounter = id, level, chance".
        unsigned int const encounterID = CreateID(reader->GetValueString(0));
        int const level = (int)reader->GetValueFloat(1);     // ftol
        float const chance = reader->GetValueFloat(2);

        // The system's parameters for that id, bound to this zone and tagged with the level.
        // An id with no [EncounterParameters] in the system leaves the encounter out, together
        // with the "faction" lines that follow it.
        EncounterParameters parameters;
        if (!inSystem->GetEncounterParameters(encounterID, &parameters))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s line %d: [Zone] 0x%08x names encounter %s, which has "
                    "no [EncounterParameters] in the system; the encounter is left out\n",
                    "ZonePopulation.cpp", __LINE__, reader->GetFileName(), reader->GetLineNum(),
                    zone->ZoneID, reader->GetValueString(0));
            SkipFactionLines(reader);
            PopulationKeysRead = true;
            return true;
        }
        parameters.SetZoneID(zone->ZoneID);
        parameters.ApplyDifficulty(level);

        // Parameters without faction weights take the "faction = name, weight" lines that
        // follow; the first other line is put back (SetState).
        if (parameters.Factions.Items.empty())
        {
            WeightedVector<unsigned int> factions;
            for (;;)
            {
                INIReader::State saved;
                reader->GetState(saved);
                if (!reader->ReadValue())
                    break;
                if (!reader->IsValue("faction"))
                {
                    reader->SetState(saved);
                    break;
                }
                unsigned int faction;
                pub::Reputation::GetReputationGroup(faction, reader->GetValueString(0));
                float const weight = reader->GetValueFloat(1);
                factions.Items.insert(factions.Items.end(), 1,
                                      std::pair<unsigned int, float>(faction, weight));
            }
            parameters.Factions = factions;
        }

        // The copy with its chance goes at the end.
        ZoneEncounter encounter(parameters, chance);
        Encounters.insert(Encounters.end(), 1, encounter);
    }
    else if (reader->IsValue("density_restriction"))
    {
        DensityRestriction restriction;
        restriction.Type.Clear();
        restriction.MaxCount = reader->GetValueInt(0);
        restriction.Type.ID = CreateID(reader->GetValueString(1));
        DensityRestrictions.push_back(restriction);
    }
    else if (reader->IsValue("population_additive"))
    {
        PopulationAdditive = reader->GetValueBool(0);
    }
    else if (reader->IsValue("tradelane_attack"))
    {
        // Scaled by the double 0.01, then stored as float.
        TradelaneAttack = (float)((double)reader->GetValueFloat(0) * 0.01);
    }
    else if (reader->IsValue("max_battle_size"))
    {
        MaxBattleSize = reader->GetValueInt(0);
    }
    else if (reader->IsValue("relief_time"))
    {
        // Retail tests RepopTime (not ReliefTime): a negative repop time zeroes the relief
        // time just read.
        ReliefTime = reader->GetValueFloat(0);
        if (RepopTime < 0.0f)
            ReliefTime = 0.0f;
    }
    else
    {
        return false;
    }
    PopulationKeysRead = true;
    return true;
}

// Retail: 0x06ef9dd0
bool ZonePopulation::Validate()
{
    // Every encounter must refresh at time 0.
    for (std::vector<ZoneEncounter>::iterator it = Encounters.begin(); it != Encounters.end(); ++it)
    {
        if (!it->Refresh(0.0f))
        {
            Valid = false;
            return false;
        }
    }
    Valid = true;
    return true;
}

// The encounter-density globals.
float g_EncounterDensityRadiusSP = 3750.0f;
// 850.0f doubled, plus 7500.0f.
float g_EncounterDensityRadiusMP = (float)(850.0 + 850.0 + 7500.0);
float g_EncounterRestrictionCone = 3750.0f;
float g_EncounterPlacementRange = 2700.0f;

// Types and helpers local to this file.
namespace
{
    // RollSpawnChance writes -0.01f and then the clamped chance; nothing in Content reads it.
    float g_ZoneSpawnChance;

    typedef std::vector<std::pair<unsigned int, float>> EncounterPool;

    // {encounter index, chance} for every encounter (capacity = count).
    void BuildEncounterPool(ZonePopulation const* population, EncounterPool* pool)
    {
        pool->reserve(population->Encounters.size());
        for (std::vector<ZoneEncounter>::size_type index = 0; index < population->Encounters.size(); ++index)
        {
            pool->insert(pool->end(), 1,
                         std::pair<unsigned int, float>((unsigned int)index,
                                                        population->Encounters[index].Chance));
        }
    }

    // A weighted pick; *empty when the weights sum to 0 (no rand then).
    // The sum and the running total stay in x87 precision; the sum and the scaled roll are
    // stored as floats. Returns pool->size() when nothing is picked.
    EncounterPool::size_type PickFromPool(EncounterPool const* pool, bool* empty)
    {
        double sum = 0.0;
        for (EncounterPool::const_iterator it = pool->begin(); it != pool->end(); ++it)
            sum += (double)it->second;
        float const sumStored = (float)sum;
        // Only an exactly zero sum stops the draw (a NaN sum does not).
        *empty = sum == 0.0;
        if (*empty)
            return pool->size();
        float const roll = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f) *
                                              (double)sumStored);
        double running = 0.0;
        for (EncounterPool::size_type index = 0; index < pool->size(); ++index)
        {
            running += (double)(*pool)[index].second;
            if ((double)roll <= running)
                return index;
        }
        return pool->size();
    }
} // namespace

// Shared head of Populate / PopulateUpTo: every encounter refreshes at *time; the
// ones that fail are erased (Valid drops when the list becomes empty), the others spawn
// their starred formations. Returns the ships created.
int ZonePopulation::RefreshAndSpawnStarred(SpawnRequest const* request, float const* time)
{
    int created = 0;
    std::vector<ZoneEncounter>::iterator it = Encounters.begin();
    while (it != Encounters.end())
    {
        if (it->Refresh(*time))
        {
            bool const starred = true;
            created += it->Spawn(request, &starred, &DensityRestrictions);
            ++it;
            continue;
        }
        it = Encounters.erase(it);
        if (Encounters.empty())
            Valid = false;
    }
    return created;
}

// Retail: 0x06ef95d0
int ZonePopulation::Populate(SpawnRequest const* request, float const* time,
                              float const* densityScale, unsigned int const* maxDensity)
{
    int const starredCount = RefreshAndSpawnStarred(request, time);

    int drawnCount = 0;
    if (!RollSpawnChance(&request->Placement, densityScale, maxDensity))
        return starredCount + drawnCount;

    EncounterPool pool;
    BuildEncounterPool(this, &pool);
    for (;;)
    {
        bool empty;
        EncounterPool::size_type const picked = PickFromPool(&pool, &empty);
        // The loop ends on no pick or once an encounter has spawned (the roll of that extra
        // round is still drawn).
        if (empty || picked == pool.size() || drawnCount != 0)
            break;
        bool const starred = false;
        drawnCount = Encounters[pool[picked].first].Spawn(request, &starred, &DensityRestrictions);
        pool.erase(pool.begin() + picked);
    }
    return starredCount + drawnCount;
}

// Retail: 0x06ef9940
bool ZonePopulation::RollSpawnChance(SpaceObjPlacement const* placement,
                                      float const* densityScale, unsigned int const* maxDensity)
{
    g_ZoneSpawnChance = -0.01f;
    unsigned int limit = *maxDensity;
    if (limit == 0xffffffff)
        limit = (unsigned int)Density;
    float const* radius = pub::SinglePlayer() ? &g_EncounterDensityRadiusSP : &g_EncounterDensityRadiusMP;
    int const ships = CountNpcShipsNear(System, placement, radius, &g_EncounterRestrictionCone,
                                        nullptr);
    if ((unsigned int)ships >= limit)                          // unsigned compare
        return false;

    // limit is converted as an unsigned 64-bit integer. All in x87 precision.
    double const third = (double)(1.0f / 3.0f);
    double const numerator = ((double)limit * (double)(*densityScale) -
                              (double)ships) * third;
    double const denominator = (double)RepopTime / (double)(*densityScale) * third;
    float chance = (float)(numerator / denominator);
    if (chance > 0.0f)
    {
        if (!(chance < 1.0f))
            chance = 1.0f;
    }
    else
    {
        chance = 0.0f;
    }
    g_ZoneSpawnChance = chance;
    // A roll at or above the chance fails.
    return (double)rand() * (double)(1.0f / 32768.0f) <
           (double)chance;
}

// Retail: 0x06ef9a60
int ZonePopulation::PopulateUpTo(SpawnRequest const* request, float const* time,
                                  unsigned int const* maxCount)
{
    int const starredCount = RefreshAndSpawnStarred(request, time);

    int drawnCount = 0;
    EncounterPool pool;
    BuildEncounterPool(this, &pool);
    for (;;)
    {
        bool empty;
        EncounterPool::size_type const picked = PickFromPool(&pool, &empty);
        if (empty || picked == pool.size())
            break;
        // The total compares unsigned.
        if ((unsigned int)(drawnCount + starredCount) >= *maxCount)
            break;
        ZoneEncounter& encounter = Encounters[pool[picked].first];
        encounter.Refresh(*time);                                           // result ignored
        bool const starred = false;
        int const created = encounter.Spawn(request, &starred, &DensityRestrictions);
        if (created != 0)
        {
            // A successful encounter stays in the pool.
            drawnCount += created;
            continue;
        }
        pool.erase(pool.begin() + picked);
    }
    return starredCount + drawnCount;
}
