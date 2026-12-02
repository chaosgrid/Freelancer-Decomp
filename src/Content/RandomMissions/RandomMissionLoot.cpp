// The random-mission loot tables: the bonus loot of a mission (RMLootInfo.ini), the killable
// solars (KillableSolars.ini) and the vignette critical loot (VignetteCriticalLoot.ini), and
// the pickers that the random mission generator and the vignette code use.
//
// Declared in RandomMissionLoot.h.
//
// Retail: Content.dll, TU49 (06f55e20-06f56f50) and TU62 (06f94d10-06f97360).

#include "RandomMissions/RandomMissionLoot.h"

#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionInternal.h"   // AppendUnique
#include "Core/ContentInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string.h>
#include <utility>
#include <vector>

// =======================================================================================
// TU49 -- random-mission bonus loot
// =======================================================================================

// DAT_06fd0d2c (static init LAB_06f56040, atexit FUN_06f56070).
std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;

// DAT_06fd0d84.
float g_RmBonusLootDropChance = 0.0f;

namespace
{
    // .rdata DAT_06fbb9b8 -- the faction key used for "all".
    unsigned int const RM_BONUS_LOOT_ALL_FACTIONS = 0xffffffff;

    // FUN_06f564d0 candidate: {record pointer, weight copied from record+0x14}.
    struct RmBonusLootCandidate
    {
        RmBonusLootEntry const* record;
        float weight;
    };

    // FUN_06f564d0 inner loop over one faction list; unordered compares skip the record.
    void CollectBonusLootCandidates(std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator it,
                                    float difficulty,
                                    std::vector<RmBonusLootCandidate>* candidates)
    {
        if (it == g_RmBonusLoot.end())
            return;
        std::vector<RmBonusLootEntry> const& records = it->second;
        for (std::vector<RmBonusLootEntry>::const_iterator record = records.begin();
             record != records.end(); ++record)
        {
            if (!((record->difficultyMin < difficulty || record->difficultyMin == difficulty) &&
                (difficulty < record->difficultyMax || difficulty == record->difficultyMax)))
                continue;

            RmBonusLootCandidate candidate;
            candidate.record = &*record;
            candidate.weight = record->weight;
            candidates->push_back(candidate);
        }
    }
}

// FUN_06f56150.
float __cdecl GetRmBonusLootDropChance()
{
    return g_RmBonusLootDropChance;
}

// FUN_06f56160: values of one [RMBonusLoot] section (the header is already read by the
// caller).
void __cdecl LoadRmBonusLootSection(INIReader* reader)
{
    RmBonusLootEntry record;
    record.archetype = 0;
    record.numToDropMin = 0;
    record.numToDropMax = 0;
    record.difficultyMin = 0.0f;
    record.difficultyMax = 0.0f;
    record.weight = 0.0f;
    std::vector<unsigned int> factions;
    // Written only by GetReputationGroup, lives across the section.
    unsigned int groupID = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("archetype"))
        {
            pub::GetEquipmentID(record.archetype, reader->GetValueString(0));
        }
        else if (reader->IsValue("num_to_drop"))
        {
            record.numToDropMin = reader->GetValueInt(0);
            if (reader->IsValueEmpty(1))
                record.numToDropMax = record.numToDropMin;
            else
                record.numToDropMax = reader->GetValueInt(1);
        }
        else if (reader->IsValue("faction"))
        {
            if (_stricmp(reader->GetValueString(0), "all") == 0)
            {
                AppendUnique(&factions, RM_BONUS_LOOT_ALL_FACTIONS);
            }
            else
            {
                unsigned int valueIndex = 0;
                while (!reader->IsValueEmpty(valueIndex))
                {
                    pub::Reputation::GetReputationGroup(groupID,
                                                        reader->GetValueString(valueIndex));
                    AppendUnique(&factions, groupID);
                    ++valueIndex;
                }
            }
        }
        else if (reader->IsValue("difficulty_range"))
        {
            record.difficultyMin = reader->GetValueFloat(0);
            record.difficultyMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("weight"))
        {
            record.weight = (float)reader->GetValueInt(0);
        }
    }

    // FUN_06f56780 inserts or finds the faction entry, FUN_06f56900 appends the record.
    for (std::vector<unsigned int>::const_iterator it = factions.begin(); it != factions.end();
         ++it)
    {
        std::pair<std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator, bool> inserted =
            g_RmBonusLoot.insert(std::map<unsigned int, std::vector<RmBonusLootEntry>>::value_type(
                *it, std::vector<RmBonusLootEntry>()));
        inserted.first->second.push_back(record);
    }
}

// FUN_06f566a0. [Global] BonusLootDropChance / [RMBonusLoot].
void __cdecl LoadRmLootInfo(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Global"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("BonusLootDropChance"))
                    continue;

                // Stored first, then clamped; unordered -> 0.0.
                g_RmBonusLootDropChance = reader->GetValueFloat(0);
                if (!(g_RmBonusLootDropChance > 0.0f))
                    g_RmBonusLootDropChance = 0.0f;
                else if (!(g_RmBonusLootDropChance < 1.0f))
                    g_RmBonusLootDropChance = 1.0f;
            }
        }
        else if (reader->IsHeader("RMBonusLoot"))
        {
            LoadRmBonusLootSection(reader);
        }
    }
}

// FUN_06f564d0: weighted pick among the "all" records and then the
// faction's records whose difficulty range contains Difficulty.
RmBonusLootEntry const* __cdecl PickRmBonusLoot(unsigned int faction, float difficulty)
{
    RmBonusLootEntry const* picked = nullptr;
    std::vector<RmBonusLootCandidate> candidates;

    std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator allIt =
        g_RmBonusLoot.find(RM_BONUS_LOOT_ALL_FACTIONS);
    std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator factionIt =
        g_RmBonusLoot.find(faction);
    CollectBonusLootCandidates(allIt, difficulty, &candidates);
    CollectBonusLootCandidates(factionIt, difficulty, &candidates);

    if (candidates.empty())
        return picked;

    // x87: the sum stays on the FPU stack, rounded to float only for the target.
    double sum = 0.0;
    for (std::vector<RmBonusLootCandidate>::const_iterator it = candidates.begin();
         it != candidates.end(); ++it)
    {
        sum = sum + it->weight;
    }
    float const total = (float)sum;

    // A zero total skips the draw. Retail then dereferences the end iterator (reads
    // past the candidate buffer); the port returns null for that case.
    if (sum == 0.0)
        return picked;

    float const target = (float)(
        (double)std::rand() * 3.0517578125e-05 * total);
    double accumulated = 0.0;
    // Loop end without a hit also dereferences end in retail; unreachable because
    // Target < Total.
    for (std::vector<RmBonusLootCandidate>::const_iterator it = candidates.begin();
         it != candidates.end(); ++it)
    {
        accumulated = accumulated + it->weight;
        if (target < accumulated || target == accumulated)
        {
            picked = it->record;
            break;
        }
    }
    return picked;
}

// =======================================================================================
// TU62 -- killable solars and vignette critical loot
// =======================================================================================

std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;   // DAT_06fd3c20
std::vector<RmCriticalLoot> g_RmCriticalLoot;                  // DAT_06fd3c10

std::pair<std::vector<unsigned int>::iterator, bool> __cdecl RmInsertUnique(
    std::vector<unsigned int>* values, unsigned int const& value)
{
    std::vector<unsigned int>::iterator it = std::find(values->begin(), values->end(), value);
    if (it != values->end())
        return std::make_pair(it, false);
    // FUN_06f937c0, then retail runs the same find again; it always hits the element just
    // appended.
    values->insert(values->end(), value);
    return std::make_pair(values->end() - 1, true);
}

// FUN_06f95040 -- RandomMissions\KillableSolars.ini, called by the generator ctor.
void __cdecl LoadKillableSolars(INIReader* reader)
{
    // GetMaxHitPoints out-slot, one frame slot for every section, so a failed lookup compares
    // against the previous section's value (retail: indeterminate before the first successful
    // call; the port starts from 0).
    int maxHitPoints = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("KillableSolar"))
            continue;

        RmKillableSolar entry;
        entry.nickname.Clear();
        entry.solarType = -1;
        entry.stringID = 0;
        entry.anyFaction = 0;
        entry.archetypeID = 0;
        entry.loadoutID = 0;
        entry.hitpointsMin = 0.0f;
        entry.hitpointsMax = 0.0f;
        entry.difficultyMin = 0.0f;
        entry.difficultyMax = 0.0f;
        entry.zoneTypeMask = 0;
        entry.pilotChoices = 1;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                entry.nickname.m_ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("solar_type"))
            {
                // Inline walk of PTR_s_big_solar_06fce748 (4 rows), null names skipped, DACOM
                // stricmp; a miss leaves SolarType.
                char const* value = reader->GetValueString();
                for (unsigned int index = 0; index < 4; ++index)
                {
                    if (g_RmSolarTypes[index].name != nullptr &&
                        _stricmp(value, g_RmSolarTypes[index].name) == 0)
                    {
                        entry.solarType = g_RmSolarTypes[index].value;
                        break;
                    }
                }
            }
            else if (reader->IsValue("string_id"))
            {
                entry.stringID = reader->GetValueInt(0);
            }
            else if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    entry.anyFaction = 1;
                }
                else
                {
                    entry.anyFaction = 0;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        RmInsertUnique(&entry.factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                entry.archetypeID = pub::GetNicknameID(reader->GetValueString());
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(entry.loadoutID, reader->GetValueString());
            }
            else if (reader->IsValue("hitpoints"))
            {
                // A missing second value copies the first.
                entry.hitpointsMin = (float)reader->GetValueInt(0);
                if (reader->IsValueEmpty(1))
                    entry.hitpointsMax = entry.hitpointsMin;
                else
                    entry.hitpointsMax = (float)reader->GetValueInt(1);
            }
            else if (reader->IsValue("difficulty"))
            {
                entry.difficultyMin = reader->GetValueFloat(0);
                entry.difficultyMax = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("only_allowed_in_zone_type"))
            {
                entry.zoneTypeMask = 0;
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    char const* value = reader->GetValueString(index);
                    if (_stricmp(value, "rock") == 0)
                        entry.zoneTypeMask |= RM_ZONE_ROCK;
                    else if (_stricmp(value, "debris") == 0)
                        entry.zoneTypeMask |= RM_ZONE_DEBRIS;
                    else if (_stricmp(value, "ice") == 0)
                        entry.zoneTypeMask |= RM_ZONE_ICE;
                    else if (_stricmp(value, "lava") == 0)
                        entry.zoneTypeMask |= RM_ZONE_LAVA;
                    else if (_stricmp(value, "crystal") == 0)
                        entry.zoneTypeMask |= RM_ZONE_CRYSTAL;
                    // Retail ends with a stricmp against "all" whose result is discarded.
                }
            }
            else if (reader->IsValue("pilot_choices"))
            {
                entry.pilotChoices = reader->GetValueInt(0);
            }
        }

        // Reject incomplete or out-of-range entries; the !(...) forms keep retail's x87
        // unordered (NaN) outcomes.
        if (entry.nickname.IsEmpty())
            continue;
        if (entry.solarType == -1)
            continue;
        if (!entry.anyFaction && entry.factions.empty())
            continue;
        if (entry.archetypeID == 0 || entry.loadoutID == 0)
            continue;
        if (!(entry.hitpointsMin > 0.0f))
            continue;
        if (!(entry.hitpointsMax >= entry.hitpointsMin))
            continue;
        if (!(entry.difficultyMin >= 0.0f))
            continue;
        if (!(entry.difficultyMin <= entry.difficultyMax))
            continue;
        if (!(entry.difficultyMax <= 100.0f))
            continue;

        // Clamp both hit point bounds to the archetype maximum when the upper bound exceeds it.
        pub::GetMaxHitPoints(entry.archetypeID, maxHitPoints);
        if ((double)entry.hitpointsMax > (double)maxHitPoints)
        {
            entry.hitpointsMin = (float)maxHitPoints;
            entry.hitpointsMax = (float)maxHitPoints;
        }

        // FUN_06f95ef0 insert-unique keyed by the nickname id.
        g_RmKillableSolars.insert(std::make_pair(entry.nickname.m_ID, entry));
    }
}

// FUN_06f956c0 -- random killable solar for (faction, solar type, zone mask, difficulty);
// callers in TU63.
RmKillableSolar* __cdecl PickKillableSolar(unsigned int faction, int solarType,
                                            unsigned int zoneTypeMask, float difficulty)
{
    // 8-byte candidate {entry, difficulty}; the float half is written and never read.
    struct Candidate
    {
        RmKillableSolar* entry;
        float difficulty;
    };
    std::vector<Candidate> candidates;

    for (std::map<unsigned int, RmKillableSolar>::iterator it = g_RmKillableSolars.begin();
         it != g_RmKillableSolars.end(); ++it)
    {
        RmKillableSolar& entry = it->second;
        if (!entry.anyFaction &&
            std::find(entry.factions.begin(), entry.factions.end(), faction) == entry.factions.end())
            continue;
        if (entry.solarType != solarType)
            continue;
        if (!(entry.difficultyMin <= difficulty))
            continue;
        if (!(difficulty <= entry.difficultyMax))
            continue;
        if ((entry.zoneTypeMask | zoneTypeMask) != zoneTypeMask)
            continue;
        Candidate candidate;
        candidate.entry = &entry;
        candidate.difficulty = difficulty;
        candidates.insert(candidates.end(), candidate);           // FUN_06f96770
    }

    if (candidates.empty())
        return nullptr;
    // One candidate -> index 0 without calling rand; otherwise (rand() * Count) / 0x8000
    // (signed division).
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = (rand() * count) / 0x8000;
    return candidates[index].entry;
}

// FUN_06f95890 -- RandomMissions\VignetteCriticalLoot.ini, called by the generator ctor.
void __cdecl LoadVignetteCriticalLoot(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("critical_loot"))
            continue;

        // push_back of a fresh record, then fill the new back() element. Retail leaves
        // whyDesired and ArchetypeId of the temporary unset (stack contents); the port zeroes
        // them. The temporary dies right after the insert (FuncInfo_06fc6c20).
        {
            RmCriticalLoot fresh;
            fresh.whyDesired[0] = 0;
            fresh.whyDesired[1] = 0;
            fresh.name = 0;
            fresh.archetypeID = 0;
            fresh.anyFaction = 0;
            g_RmCriticalLoot.insert(g_RmCriticalLoot.end(), fresh);   // FUN_06f969c0
        }
        RmCriticalLoot* record = &g_RmCriticalLoot.back();

        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    record->anyFaction = 1;
                }
                else
                {
                    record->anyFaction = 0;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        RmInsertUnique(&record->factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                pub::GetEquipmentID(record->archetypeID, reader->GetValueString(0));
            }
            else if (reader->IsValue("name"))
            {
                record->name = reader->GetValueInt(0);
            }
            else if (reader->IsValue("why_desired"))
            {
                record->whyDesired[0] = reader->GetValueInt(0);
                record->whyDesired[1] = reader->GetValueInt(1);
            }
            else if (reader->IsValue("type"))
            {
                // Each appended unique; other words ignored.
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    if (_stricmp(reader->GetValueString(index), "destroy") == 0)
                        RmInsertUnique(&record->types, RM_CRITICAL_LOOT_DESTROY);
                    else if (_stricmp(reader->GetValueString(index), "tractor") == 0)
                        RmInsertUnique(&record->types, RM_CRITICAL_LOOT_TRACTOR);
                    else if (_stricmp(reader->GetValueString(index), "return") == 0)
                        RmInsertUnique(&record->types, RM_CRITICAL_LOOT_RETURN);
                }
            }
        }
    }
}

// FUN_06f95cd0 -- random critical loot record for (faction, type); caller in TU63.
RmCriticalLoot* __cdecl PickCriticalLoot(unsigned int faction, unsigned int type)
{
    std::vector<RmCriticalLoot*> candidates;
    for (std::vector<RmCriticalLoot>::iterator it = g_RmCriticalLoot.begin();
         it != g_RmCriticalLoot.end(); ++it)
    {
        if (!it->anyFaction &&
            std::find(it->factions.begin(), it->factions.end(), faction) == it->factions.end())
            continue;
        if (std::find(it->types.begin(), it->types.end(), type) == it->types.end())
            continue;
        candidates.insert(candidates.end(), &*it);               // FUN_06f937c0
    }

    if (candidates.empty())
        return nullptr;
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = (rand() * count) / 0x8000;
    return candidates[index];
}
