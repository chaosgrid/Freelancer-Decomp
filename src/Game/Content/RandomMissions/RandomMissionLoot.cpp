// The random-mission loot tables: the bonus loot of a mission (RMLootInfo.ini), the killable
// solars (KillableSolars.ini) and the vignette critical loot (VignetteCriticalLoot.ini), and
// the pickers that the random mission generator and the vignette code use.
//
// Declared in RandomMissionLoot.h.
//
// Retail: Content.dll.

#include "RandomMissionLoot.h"

#include "RandomMissionDB.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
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
// Random-mission bonus loot
// =======================================================================================

std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;

float g_RmBonusLootDropChance = 0.0f;

// Types and helpers local to this file.
namespace
{
    // The faction key used for "all".
    unsigned int const RM_BONUS_LOOT_ALL_FACTIONS = 0xffffffff;

    // A PickRmBonusLoot candidate: the record and a copy of its weight.
    struct RmBonusLootCandidate
    {
        RmBonusLootEntry const* Record;
        float Weight;
    };

    // PickRmBonusLoot's loop over one faction list; unordered compares skip the record.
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
            if (!((record->DifficultyMin < difficulty || record->DifficultyMin == difficulty) &&
                (difficulty < record->DifficultyMax || difficulty == record->DifficultyMax)))
                continue;

            RmBonusLootCandidate candidate;
            candidate.Record = &*record;
            candidate.Weight = record->Weight;
            candidates->push_back(candidate);
        }
    }
} // namespace

// Retail: 0x06f56150
float __cdecl GetRmBonusLootDropChance()
{
    return g_RmBonusLootDropChance;
}

// Values of one [RMBonusLoot] section (the header is already read by the
// caller).
// Retail: 0x06f56160
void __cdecl LoadRmBonusLootSection(INIReader* reader)
{
    RmBonusLootEntry record;
    record.Archetype = 0;
    record.NumToDropMin = 0;
    record.NumToDropMax = 0;
    record.DifficultyMin = 0.0f;
    record.DifficultyMax = 0.0f;
    record.Weight = 0.0f;
    std::vector<unsigned int> factions;
    // Written only by GetReputationGroup, lives across the section.
    unsigned int groupID = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("archetype"))
        {
            pub::GetEquipmentID(record.Archetype, reader->GetValueString(0));
        }
        else if (reader->IsValue("num_to_drop"))
        {
            record.NumToDropMin = reader->GetValueInt(0);
            if (reader->IsValueEmpty(1))
                record.NumToDropMax = record.NumToDropMin;
            else
                record.NumToDropMax = reader->GetValueInt(1);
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
            record.DifficultyMin = reader->GetValueFloat(0);
            record.DifficultyMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("weight"))
        {
            record.Weight = (float)reader->GetValueInt(0);
        }
    }

    // Inserts or finds the faction entry, then appends the record.
    for (std::vector<unsigned int>::const_iterator it = factions.begin(); it != factions.end();
         ++it)
    {
        std::pair<std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator, bool> inserted =
            g_RmBonusLoot.insert(std::map<unsigned int, std::vector<RmBonusLootEntry>>::value_type(
                *it, std::vector<RmBonusLootEntry>()));
        inserted.first->second.push_back(record);
    }
}

// [Global] BonusLootDropChance / [RMBonusLoot].
// Retail: 0x06f566a0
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

// Weighted pick among the "all" records and then the
// faction's records whose difficulty range contains Difficulty.
// Retail: 0x06f564d0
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

    // x87: the sum is kept in double, rounded to float only for the target.
    double sum = 0.0;
    for (std::vector<RmBonusLootCandidate>::const_iterator it = candidates.begin();
         it != candidates.end(); ++it)
    {
        sum = sum + it->Weight;
    }
    float const total = (float)sum;

    // A zero total skips the draw. The original then dereferences the end iterator (reads
    // past the candidate buffer); here the result is null for that case.
    if (sum == 0.0)
        return picked;

    float const target = (float)(
        (double)std::rand() * 3.0517578125e-05 * total);
    double accumulated = 0.0;
    // Loop end without a hit also dereferences end in the original; unreachable because
    // target < total.
    for (std::vector<RmBonusLootCandidate>::const_iterator it = candidates.begin();
         it != candidates.end(); ++it)
    {
        accumulated = accumulated + it->Weight;
        if (target < accumulated || target == accumulated)
        {
            picked = it->Record;
            break;
        }
    }
    return picked;
}

// =======================================================================================
// Killable solars and vignette critical loot
// =======================================================================================

std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;
std::vector<RmCriticalLoot> g_RmCriticalLoot;

// RandomMissions\KillableSolars.ini, called by the generator ctor.
// Retail: 0x06f95040
void __cdecl LoadKillableSolars(INIReader* reader)
{
    // GetMaxHitPoints' output, one variable for every section, so a failed lookup compares
    // against the previous section's value (the original leaves it unset before the first
    // successful call; here it starts at 0).
    int maxHitPoints = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("KillableSolar"))
            continue;

        RmKillableSolar entry;
        entry.Nickname.Clear();
        entry.SolarType = -1;
        entry.StringID = 0;
        entry.AnyFaction = 0;
        entry.ArchetypeID = 0;
        entry.LoadoutID = 0;
        entry.HitpointsMin = 0.0f;
        entry.HitpointsMax = 0.0f;
        entry.DifficultyMin = 0.0f;
        entry.DifficultyMax = 0.0f;
        entry.ZoneTypeMask = 0;
        entry.PilotChoices = 1;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                entry.Nickname.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("solar_type"))
            {
                // Walk of g_RmSolarTypes (4 rows), null names skipped, case-insensitive; a
                // miss leaves SolarType.
                char const* value = reader->GetValueString();
                for (unsigned int index = 0; index < 4; ++index)
                {
                    if (g_RmSolarTypes[index].Name != nullptr &&
                        _stricmp(value, g_RmSolarTypes[index].Name) == 0)
                    {
                        entry.SolarType = g_RmSolarTypes[index].Value;
                        break;
                    }
                }
            }
            else if (reader->IsValue("string_id"))
            {
                entry.StringID = reader->GetValueInt(0);
            }
            else if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    entry.AnyFaction = 1;
                }
                else
                {
                    entry.AnyFaction = 0;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        AppendUnique(&entry.Factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                entry.ArchetypeID = pub::GetNicknameID(reader->GetValueString());
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(entry.LoadoutID, reader->GetValueString());
            }
            else if (reader->IsValue("hitpoints"))
            {
                // A missing second value copies the first.
                entry.HitpointsMin = (float)reader->GetValueInt(0);
                if (reader->IsValueEmpty(1))
                    entry.HitpointsMax = entry.HitpointsMin;
                else
                    entry.HitpointsMax = (float)reader->GetValueInt(1);
            }
            else if (reader->IsValue("difficulty"))
            {
                entry.DifficultyMin = reader->GetValueFloat(0);
                entry.DifficultyMax = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("only_allowed_in_zone_type"))
            {
                entry.ZoneTypeMask = 0;
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    char const* value = reader->GetValueString(index);
                    if (_stricmp(value, "rock") == 0)
                        entry.ZoneTypeMask |= RM_ZONE_ROCK;
                    else if (_stricmp(value, "debris") == 0)
                        entry.ZoneTypeMask |= RM_ZONE_DEBRIS;
                    else if (_stricmp(value, "ice") == 0)
                        entry.ZoneTypeMask |= RM_ZONE_ICE;
                    else if (_stricmp(value, "lava") == 0)
                        entry.ZoneTypeMask |= RM_ZONE_LAVA;
                    else if (_stricmp(value, "crystal") == 0)
                        entry.ZoneTypeMask |= RM_ZONE_CRYSTAL;
                    // The original ends with a stricmp against "all" whose result is discarded.
                }
            }
            else if (reader->IsValue("pilot_choices"))
            {
                entry.PilotChoices = reader->GetValueInt(0);
            }
        }

        // Reject incomplete or out-of-range entries; the !(...) forms keep the original's
        // unordered (NaN) outcomes.
        if (entry.Nickname.IsEmpty())
            continue;
        if (entry.SolarType == -1)
            continue;
        if (!entry.AnyFaction && entry.Factions.empty())
            continue;
        if (entry.ArchetypeID == 0 || entry.LoadoutID == 0)
            continue;
        if (!(entry.HitpointsMin > 0.0f))
            continue;
        if (!(entry.HitpointsMax >= entry.HitpointsMin))
            continue;
        if (!(entry.DifficultyMin >= 0.0f))
            continue;
        if (!(entry.DifficultyMin <= entry.DifficultyMax))
            continue;
        if (!(entry.DifficultyMax <= 100.0f))
            continue;

        // Clamp both hit point bounds to the archetype maximum when the upper bound exceeds it.
        pub::GetMaxHitPoints(entry.ArchetypeID, maxHitPoints);
        if ((double)entry.HitpointsMax > (double)maxHitPoints)
        {
            entry.HitpointsMin = (float)maxHitPoints;
            entry.HitpointsMax = (float)maxHitPoints;
        }

        // Insert-unique keyed by the nickname id.
        g_RmKillableSolars.insert(std::make_pair(entry.Nickname.ID, entry));
    }
}

// Random killable solar for (faction, solar type, zone mask, difficulty); the random
// mission generator calls it.
// Retail: 0x06f956c0
RmKillableSolar* __cdecl PickKillableSolar(unsigned int faction, int solarType,
                                            unsigned int zoneTypeMask, float difficulty)
{
    // Candidate {entry, difficulty}; the difficulty is written and never read.
    struct Candidate
    {
        RmKillableSolar* Entry;
        float Difficulty;
    };
    std::vector<Candidate> candidates;

    for (std::map<unsigned int, RmKillableSolar>::iterator it = g_RmKillableSolars.begin();
         it != g_RmKillableSolars.end(); ++it)
    {
        RmKillableSolar& entry = it->second;
        if (!entry.AnyFaction &&
            std::find(entry.Factions.begin(), entry.Factions.end(), faction) == entry.Factions.end())
            continue;
        if (entry.SolarType != solarType)
            continue;
        if (!(entry.DifficultyMin <= difficulty))
            continue;
        if (!(difficulty <= entry.DifficultyMax))
            continue;
        if ((entry.ZoneTypeMask | zoneTypeMask) != zoneTypeMask)
            continue;
        Candidate candidate;
        candidate.Entry = &entry;
        candidate.Difficulty = difficulty;
        candidates.insert(candidates.end(), candidate);
    }

    if (candidates.empty())
        return nullptr;
    // One candidate -> index 0 without calling rand; otherwise (rand() * count) / 0x8000
    // (signed division).
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index].Entry;
}

// RandomMissions\VignetteCriticalLoot.ini, called by the generator ctor.
// Retail: 0x06f95890
void __cdecl LoadVignetteCriticalLoot(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("critical_loot"))
            continue;

        // push_back of a fresh record, then fill the new back() element. The original leaves
        // WhyDesired and ArchetypeID of the temporary unset; here they are zeroed. The
        // temporary dies right after the insert.
        {
            RmCriticalLoot fresh;
            fresh.WhyDesired[0] = 0;
            fresh.WhyDesired[1] = 0;
            fresh.Name = 0;
            fresh.ArchetypeID = 0;
            fresh.AnyFaction = 0;
            g_RmCriticalLoot.insert(g_RmCriticalLoot.end(), fresh);
        }
        RmCriticalLoot* record = &g_RmCriticalLoot.back();

        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    record->AnyFaction = 1;
                }
                else
                {
                    record->AnyFaction = 0;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        AppendUnique(&record->Factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                pub::GetEquipmentID(record->ArchetypeID, reader->GetValueString(0));
            }
            else if (reader->IsValue("name"))
            {
                record->Name = reader->GetValueInt(0);
            }
            else if (reader->IsValue("why_desired"))
            {
                record->WhyDesired[0] = reader->GetValueInt(0);
                record->WhyDesired[1] = reader->GetValueInt(1);
            }
            else if (reader->IsValue("type"))
            {
                // Each appended unique; other words ignored.
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    if (_stricmp(reader->GetValueString(index), "destroy") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_DESTROY);
                    else if (_stricmp(reader->GetValueString(index), "tractor") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_TRACTOR);
                    else if (_stricmp(reader->GetValueString(index), "return") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_RETURN);
                }
            }
        }
    }
}

// Random critical loot record for (faction, type); the random mission generator calls it.
// Retail: 0x06f95cd0
RmCriticalLoot* __cdecl PickCriticalLoot(unsigned int faction, unsigned int type)
{
    std::vector<RmCriticalLoot*> candidates;
    for (std::vector<RmCriticalLoot>::iterator it = g_RmCriticalLoot.begin();
         it != g_RmCriticalLoot.end(); ++it)
    {
        if (!it->AnyFaction &&
            std::find(it->Factions.begin(), it->Factions.end(), faction) == it->Factions.end())
            continue;
        if (std::find(it->Types.begin(), it->Types.end(), type) == it->Types.end())
            continue;
        candidates.insert(candidates.end(), &*it);
    }

    if (candidates.empty())
        return nullptr;
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index];
}
