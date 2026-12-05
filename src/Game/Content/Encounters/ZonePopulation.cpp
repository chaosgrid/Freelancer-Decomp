// The zone population block of a system zone (ZonePopulation, declared in ZonePopulation.h):
// parsing a zone's "encounter" lines, validating them and spawning the encounters around a ship.
//
// Retail: Content.dll, TU30 (06ef8d40-06efb550).

#include "Bases/BaseSupport.h"
#include "Bases/BaseDB.h"
#include "Bases/GenericScripts.h"
#include "Comms/Voices.h"
#include "Bases/LootProps.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"         // CountNpcShipsNear (TU53 FUN_06f67440)
#include "NPCs/FactionProps.h"
#include "NPCs/PilotPersonalities.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"         // SpawnRequest
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"      // pub::SinglePlayer

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------
// TU30 -- the zone population block (ZonePopulation.h). The ctor FUN_06ef8f90 is the member
// initialisers of ZonePopulation.
// ---------------------------------------------------------------------------------------

// FUN_06ef9000.
bool ZonePopulation::ParseValue(INIReader* reader, CSystemInfo* inSystem, SystemZone* zone)
{
    m_System = inSystem;
    if (reader->IsValue("encounter"))
    {
        // "encounter = id, level, chance".
        unsigned int const encounterID = CreateID(reader->GetValueString(0));
        int const level = (int)reader->GetValueFloat(1);     // ftol
        float const chance = reader->GetValueFloat(2);

        // The system's parameters for that id, bound to this zone and tagged with the level.
        EncounterParameters parameters;                                    // FUN_06ef3950
        inSystem->GetEncounterParameters(encounterID, &parameters);         // FUN_06f78ef0
        parameters.m_ZoneID = zone->m_ZoneID;
        parameters.ApplyDifficulty(level);                                  // FUN_06ef39a0

        // Parameters without faction weights take the "faction = name, weight" lines that
        // follow; the first other line is put back (set_state).
        if (parameters.m_Factions.m_Items.empty())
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
                factions.m_Items.insert(factions.m_Items.end(), 1,
                                      std::pair<unsigned int, float>(faction, weight));  // FUN_06f96770
            }
            parameters.m_Factions = factions;
        }

        // The copy (FUN_06ef9e50) with its chance goes at the end.
        ZoneEncounter encounter(parameters, chance);
        m_Encounters.insert(m_Encounters.end(), 1, encounter);                  // FUN_06efa050
    }
    else if (reader->IsValue("density_restriction"))
    {
        DensityRestriction restriction;
        restriction.type.Clear();
        restriction.maxCount = reader->GetValueInt(0);
        restriction.type.m_ID = CreateID(reader->GetValueString(1));
        m_DensityRestrictions.push_back(restriction);
    }
    else if (reader->IsValue("population_additive"))
    {
        m_PopulationAdditive = reader->GetValueBool(0);
    }
    else if (reader->IsValue("tradelane_attack"))
    {
        // Double 0.01 (DAT_06fb7a88), then stored as float.
        m_TradelaneAttack = (float)((double)reader->GetValueFloat(0) * 0.01);
    }
    else if (reader->IsValue("max_battle_size"))
    {
        m_MaxBattleSize = reader->GetValueInt(0);
    }
    else if (reader->IsValue("relief_time"))
    {
        // Retail tests m_RepopTime (not m_ReliefTime): a negative repop time zeroes the relief
        // time just read.
        m_ReliefTime = reader->GetValueFloat(0);
        if (m_RepopTime < 0.0f)
            m_ReliefTime = 0.0f;
    }
    else
    {
        return false;
    }
    m_HasPopulationKeys = true;
    return true;
}

// FUN_06ef9dd0.
bool ZonePopulation::Validate()
{
    // Every encounter must refresh at time 0.
    for (std::vector<ZoneEncounter>::iterator it = m_Encounters.begin(); it != m_Encounters.end(); ++it)
    {
        if (!it->Refresh(0.0f))                                             // FUN_06ef52d0
        {
            m_Valid = false;
            return false;
        }
    }
    m_Valid = true;
    return true;
}

// TU30 static initialisers.
float g_EncounterDensityRadiusSP = 3750.0f;                                  // LAB_06ef8f40
// LAB_06ef8f50: 850.0f (DAT_06fb7a60) doubled, plus 7500.0f (DAT_06fb7a68).
float g_EncounterDensityRadiusMP = (float)(850.0 + 850.0 + 7500.0);
float g_EncounterRestrictionCone = 3750.0f;                                  // LAB_06ef8f70
float g_EncounterPlacementRange = 2700.0f;                                   // LAB_06ef8f80

// Types and helpers local to this file.
namespace
{
    // DAT_06fd1c7c: FUN_06ef9940 writes -0.01f and then the clamped chance; nothing in
    // Content reads it.
    float g_ZoneSpawnChance;

    typedef std::vector<std::pair<unsigned int, float>> EncounterPool;

    // Shared head of FUN_06ef95d0 / FUN_06ef9a60: every encounter refreshes at *Time; the
    // ones that fail are erased (bValid drops when the list becomes empty), the others spawn
    // their starred formations. Returns the ships created.
    int RefreshAndSpawnStarred(ZonePopulation* population, SpawnRequest const* request,
                               float const* time)
    {
        int created = 0;
        std::vector<ZoneEncounter>::iterator it = population->m_Encounters.begin();
        while (it != population->m_Encounters.end())
        {
            if (it->Refresh(*time))                                         // FUN_06ef52d0
            {
                bool const starred = true;
                created += it->Spawn(request, &starred, &population->m_DensityRestrictions);
                ++it;
                continue;
            }
            it = population->m_Encounters.erase(it);                          // FUN_06efa4f0 / FUN_06efa020
            if (population->m_Encounters.empty())
                population->m_Valid = false;
        }
        return created;
    }

    // {encounter index, chance} for every encounter (capacity = count).
    void BuildEncounterPool(ZonePopulation const* population, EncounterPool* pool)
    {
        pool->reserve(population->m_Encounters.size());
        for (std::vector<ZoneEncounter>::size_type index = 0; index < population->m_Encounters.size(); ++index)
        {
            pool->insert(pool->end(), 1,
                         std::pair<unsigned int, float>((unsigned int)index,
                                                        population->m_Encounters[index].chance));   // FUN_06f96770
        }
    }

    // A weighted pick; *bEmpty when the weights sum to 0 (no rand then).
    // The sum and the running total stay on the x87 stack; the sum and the scaled roll are
    // stored as floats. Returns Pool->size() when nothing is picked.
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
                                              (double)sumStored);  // DAT_06fb4448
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

// FUN_06ef95d0.
int ZonePopulation::Populate(SpawnRequest const* request, float const* time,
                              float const* densityScale, unsigned int const* maxDensity)
{
    int const starredCount = RefreshAndSpawnStarred(this, request, time);

    int drawnCount = 0;
    if (!RollSpawnChance(&request->placement, densityScale, maxDensity))  // FUN_06ef9940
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
        drawnCount = m_Encounters[pool[picked].first].Spawn(request, &starred, &m_DensityRestrictions);
        pool.erase(pool.begin() + picked);
    }
    return starredCount + drawnCount;
}

// FUN_06ef9940.
bool ZonePopulation::RollSpawnChance(SpaceObjPlacement const* placement,
                                      float const* densityScale, unsigned int const* maxDensity)
{
    g_ZoneSpawnChance = -0.01f;
    unsigned int limit = *maxDensity;
    if (limit == 0xffffffff)
        limit = (unsigned int)m_Density;
    float const* radius = pub::SinglePlayer() ? &g_EncounterDensityRadiusSP : &g_EncounterDensityRadiusMP;
    int const ships = CountNpcShipsNear(m_System, placement, radius, &g_EncounterRestrictionCone,
                                        nullptr);                            // FUN_06f67440
    if ((unsigned int)ships >= limit)                          // unsigned compare
        return false;

    // Limit is loaded as a 64-bit integer (unsigned); 1/3 = DAT_06fb7ad8. All in x87 precision.
    double const third = (double)(1.0f / 3.0f);
    double const numerator = ((double)limit * (double)(*densityScale) -
                              (double)ships) * third;
    double const denominator = (double)m_RepopTime / (double)(*densityScale) * third;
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

// FUN_06ef9a60.
int ZonePopulation::PopulateUpTo(SpawnRequest const* request, float const* time,
                                  unsigned int const* maxCount)
{
    int const starredCount = RefreshAndSpawnStarred(this, request, time);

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
        ZoneEncounter& encounter = m_Encounters[pool[picked].first];
        encounter.Refresh(*time);                                           // result ignored
        bool const starred = false;
        int const created = encounter.Spawn(request, &starred, &m_DensityRestrictions);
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
