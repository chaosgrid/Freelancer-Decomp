// The zone population block of a system zone (FZonePopulation, declared in SystemInfo.h):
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
#include "SpaceSupport/SpacePop.h"         // FSpawnRequest
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionGen.h"
#include "Universe/SystemInfo.h"
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"      // pub::SinglePlayer

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------
// TU30 -- the zone population block (SystemInfo.h). The ctor FUN_06ef8f90 is the member
// initialisers of FZonePopulation.
// ---------------------------------------------------------------------------------------

// FUN_06ef9000.
bool FZonePopulation::ParseValue(INI_Reader* Reader, FSystemInfo* InSystem, FSystemZone* Zone)
{
    System = InSystem;
    if (Reader->is_value("encounter"))
    {
        // "encounter = id, level, chance".
        unsigned int const EncounterId = CreateID(Reader->get_value_string(0));
        int const Level = static_cast<int>(Reader->get_value_float(1));     // ftol
        float const Chance = Reader->get_value_float(2);

        // The system's parameters for that id, bound to this zone and tagged with the level.
        FEncounterParameters Parameters;                                    // FUN_06ef3950
        InSystem->GetEncounterParameters(EncounterId, &Parameters);         // FUN_06f78ef0
        Parameters.ZoneId = Zone->ZoneId;
        Parameters.ApplyDifficulty(Level);                                  // FUN_06ef39a0

        // Parameters without faction weights take the "faction = name, weight" lines that
        // follow; the first other line is put back (set_state).
        if (Parameters.Factions.Items.empty())
        {
            weighted_vector<unsigned int> Factions;
            for (;;)
            {
                INI_Reader::State Saved;
                Reader->get_state(Saved);
                if (!Reader->read_value())
                    break;
                if (!Reader->is_value("faction"))
                {
                    Reader->set_state(Saved);
                    break;
                }
                unsigned int Faction;
                pub::Reputation::GetReputationGroup(Faction, Reader->get_value_string(0));
                float const Weight = Reader->get_value_float(1);
                Factions.Items.insert(Factions.Items.end(), 1,
                                      std::pair<unsigned int, float>(Faction, Weight));  // FUN_06f96770
            }
            Parameters.Factions = Factions;
        }

        // The copy (FUN_06ef9e50) with its chance goes at the end.
        FZoneEncounter Encounter(Parameters, Chance);
        Encounters.insert(Encounters.end(), 1, Encounter);                  // FUN_06efa050
    }
    else if (Reader->is_value("density_restriction"))
    {
        FDensityRestriction Restriction;
        Restriction.Type.clear();
        Restriction.MaxCount = Reader->get_value_int(0);
        Restriction.Type.Id = CreateID(Reader->get_value_string(1));
        DensityRestrictions.push_back(Restriction);
    }
    else if (Reader->is_value("population_additive"))
    {
        bPopulationAdditive = Reader->get_value_bool(0);
    }
    else if (Reader->is_value("tradelane_attack"))
    {
        // Double 0.01 (DAT_06fb7a88), then stored as float.
        TradelaneAttack = static_cast<float>(static_cast<double>(Reader->get_value_float(0)) * 0.01);
    }
    else if (Reader->is_value("max_battle_size"))
    {
        MaxBattleSize = Reader->get_value_int(0);
    }
    else if (Reader->is_value("relief_time"))
    {
        // Retail tests RepopTime (not ReliefTime): a negative repop time zeroes the relief
        // time just read.
        ReliefTime = Reader->get_value_float(0);
        if (RepopTime < 0.0f)
            ReliefTime = 0.0f;
    }
    else
    {
        return false;
    }
    bHasPopulationKeys = true;
    return true;
}

// FUN_06ef9dd0.
bool FZonePopulation::Validate()
{
    // Every encounter must refresh at time 0.
    for (std::vector<FZoneEncounter>::iterator It = Encounters.begin(); It != Encounters.end(); ++It)
    {
        if (!It->Refresh(0.0f))                                             // FUN_06ef52d0
        {
            bValid = false;
            return false;
        }
    }
    bValid = true;
    return true;
}

// TU30 static initialisers.
float GEncounterDensityRadiusSP = 3750.0f;                                  // LAB_06ef8f40
// LAB_06ef8f50: 850.0f (DAT_06fb7a60) doubled, plus 7500.0f (DAT_06fb7a68).
float GEncounterDensityRadiusMP = static_cast<float>(850.0 + 850.0 + 7500.0);
float GEncounterRestrictionCone = 3750.0f;                                  // LAB_06ef8f70
float GEncounterPlacementRange = 2700.0f;                                   // LAB_06ef8f80

namespace
{
    // DAT_06fd1c7c: FUN_06ef9940 writes -0.01f and then the clamped chance; nothing in
    // Content reads it.
    float GZoneSpawnChance;

    typedef std::vector<std::pair<unsigned int, float>> FEncounterPool;

    // Shared head of FUN_06ef95d0 / FUN_06ef9a60: every encounter refreshes at *Time; the
    // ones that fail are erased (bValid drops when the list becomes empty), the others spawn
    // their starred formations. Returns the ships created.
    int RefreshAndSpawnStarred(FZonePopulation* Population, FSpawnRequest const* Request,
                               float const* Time)
    {
        int Created = 0;
        std::vector<FZoneEncounter>::iterator It = Population->Encounters.begin();
        while (It != Population->Encounters.end())
        {
            if (It->Refresh(*Time))                                         // FUN_06ef52d0
            {
                bool const bStarred = true;
                Created += It->Spawn(Request, &bStarred, &Population->DensityRestrictions);
                ++It;
                continue;
            }
            It = Population->Encounters.erase(It);                          // FUN_06efa4f0 / FUN_06efa020
            if (Population->Encounters.empty())
                Population->bValid = false;
        }
        return Created;
    }

    // {encounter index, chance} for every encounter (capacity = count).
    void BuildEncounterPool(FZonePopulation const* Population, FEncounterPool* Pool)
    {
        Pool->reserve(Population->Encounters.size());
        for (std::vector<FZoneEncounter>::size_type Index = 0; Index < Population->Encounters.size(); ++Index)
        {
            Pool->insert(Pool->end(), 1,
                         std::pair<unsigned int, float>(static_cast<unsigned int>(Index),
                                                        Population->Encounters[Index].Chance));   // FUN_06f96770
        }
    }

    // A weighted pick; *bEmpty when the weights sum to 0 (no rand then).
    // The sum and the running total stay on the x87 stack; the sum and the scaled roll are
    // stored as floats. Returns Pool->size() when nothing is picked.
    FEncounterPool::size_type PickFromPool(FEncounterPool const* Pool, bool* bEmpty)
    {
        double Sum = 0.0;
        for (FEncounterPool::const_iterator It = Pool->begin(); It != Pool->end(); ++It)
            Sum += static_cast<double>(It->second);
        float const SumStored = static_cast<float>(Sum);
        // Only an exactly zero sum stops the draw (a NaN sum does not).
        *bEmpty = Sum == 0.0;
        if (*bEmpty)
            return Pool->size();
        float const Roll = static_cast<float>(static_cast<double>(rand()) *
                                              static_cast<double>(1.0f / 32768.0f) *
                                              static_cast<double>(SumStored));  // DAT_06fb4448
        double Running = 0.0;
        for (FEncounterPool::size_type Index = 0; Index < Pool->size(); ++Index)
        {
            Running += static_cast<double>((*Pool)[Index].second);
            if (static_cast<double>(Roll) <= Running)
                return Index;
        }
        return Pool->size();
    }
}

// FUN_06ef95d0.
int FZonePopulation::Populate(FSpawnRequest const* Request, float const* Time,
                              float const* DensityScale, unsigned int const* MaxDensity)
{
    int const StarredCount = RefreshAndSpawnStarred(this, Request, Time);

    int DrawnCount = 0;
    if (!RollSpawnChance(&Request->Placement, DensityScale, MaxDensity))  // FUN_06ef9940
        return StarredCount + DrawnCount;

    FEncounterPool Pool;
    BuildEncounterPool(this, &Pool);
    for (;;)
    {
        bool bEmpty;
        FEncounterPool::size_type const Picked = PickFromPool(&Pool, &bEmpty);
        // The loop ends on no pick or once an encounter has spawned (the roll of that extra
        // round is still drawn).
        if (bEmpty || Picked == Pool.size() || DrawnCount != 0)
            break;
        bool const bStarred = false;
        DrawnCount = Encounters[Pool[Picked].first].Spawn(Request, &bStarred, &DensityRestrictions);
        Pool.erase(Pool.begin() + Picked);
    }
    return StarredCount + DrawnCount;
}

// FUN_06ef9940.
bool FZonePopulation::RollSpawnChance(FSpaceObjPlacement const* Placement,
                                      float const* DensityScale, unsigned int const* MaxDensity)
{
    GZoneSpawnChance = -0.01f;
    unsigned int Limit = *MaxDensity;
    if (Limit == 0xffffffffu)
        Limit = static_cast<unsigned int>(Density);
    float const* Radius = pub::SinglePlayer() ? &GEncounterDensityRadiusSP : &GEncounterDensityRadiusMP;
    int const Ships = CountNpcShipsNear(System, Placement, Radius, &GEncounterRestrictionCone,
                                        nullptr);                            // FUN_06f67440
    if (static_cast<unsigned int>(Ships) >= Limit)                          // unsigned compare
        return false;

    // Limit is loaded as a 64-bit integer (unsigned); 1/3 = DAT_06fb7ad8. All in x87 precision.
    double const Third = static_cast<double>(1.0f / 3.0f);
    double const Numerator = (static_cast<double>(Limit) * static_cast<double>(*DensityScale) -
                              static_cast<double>(Ships)) * Third;
    double const Denominator = static_cast<double>(RepopTime) / static_cast<double>(*DensityScale) * Third;
    float Chance = static_cast<float>(Numerator / Denominator);
    if (Chance > 0.0f)
    {
        if (!(Chance < 1.0f))
            Chance = 1.0f;
    }
    else
    {
        Chance = 0.0f;
    }
    GZoneSpawnChance = Chance;
    // A roll at or above the chance fails.
    return static_cast<double>(rand()) * static_cast<double>(1.0f / 32768.0f) <
           static_cast<double>(Chance);
}

// FUN_06ef9a60.
int FZonePopulation::PopulateUpTo(FSpawnRequest const* Request, float const* Time,
                                  unsigned int const* MaxCount)
{
    int const StarredCount = RefreshAndSpawnStarred(this, Request, Time);

    int DrawnCount = 0;
    FEncounterPool Pool;
    BuildEncounterPool(this, &Pool);
    for (;;)
    {
        bool bEmpty;
        FEncounterPool::size_type const Picked = PickFromPool(&Pool, &bEmpty);
        if (bEmpty || Picked == Pool.size())
            break;
        // The total compares unsigned.
        if (static_cast<unsigned int>(DrawnCount + StarredCount) >= *MaxCount)
            break;
        FZoneEncounter& Encounter = Encounters[Pool[Picked].first];
        Encounter.Refresh(*Time);                                           // result ignored
        bool const bStarred = false;
        int const Created = Encounter.Spawn(Request, &bStarred, &DensityRestrictions);
        if (Created != 0)
        {
            // A successful encounter stays in the pool.
            DrawnCount += Created;
            continue;
        }
        Pool.erase(Pool.begin() + Picked);
    }
    return StarredCount + DrawnCount;
}
