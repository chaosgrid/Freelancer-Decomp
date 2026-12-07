// The random-mission loot tables: the bonus loot of a mission (RMLootInfo.ini), the killable
// solars (KillableSolars.ini) and the vignette critical loot (VignetteCriticalLoot.ini), and
// the pickers that the random mission generator and the vignette code use.
//
// Declared in RandomMissionLoot.h.
//
// Retail: Content.dll, TU49 (06f55e20-06f56f50) and TU62 (06f94d10-06f97360).

#include "RandomMissionLoot.h"

#include "RandomMissionDB.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"   // AppendUnique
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
// TU49 -- random-mission bonus loot
// =======================================================================================

// DAT_06fd0d2c (static init LAB_06f56040, atexit FUN_06f56070).
std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;

// DAT_06fd0d84.
float g_RmBonusLootDropChance = 0.0f;

// Types and helpers local to this file.
namespace
{
    // .rdata DAT_06fbb9b8 -- the faction key used for "all".
    unsigned int const RM_BONUS_LOOT_ALL_FACTIONS = 0xffffffff;

    // FUN_06f564d0 candidate: {record pointer, weight copied from record+0x14}.
    struct RmBonusLootCandidate
    {
        RmBonusLootEntry const* Record;
        float Weight;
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
        sum = sum + it->Weight;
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
// TU62 -- killable solars and vignette critical loot
// =======================================================================================

std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;   // DAT_06fd3c20
std::vector<RmCriticalLoot> g_RmCriticalLoot;                  // DAT_06fd3c10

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
                // Inline walk of PTR_s_big_solar_06fce748 (4 rows), null names skipped, DACOM
                // stricmp; a miss leaves SolarType.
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
                    // Retail ends with a stricmp against "all" whose result is discarded.
                }
            }
            else if (reader->IsValue("pilot_choices"))
            {
                entry.PilotChoices = reader->GetValueInt(0);
            }
        }

        // Reject incomplete or out-of-range entries; the !(...) forms keep retail's x87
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

        // FUN_06f95ef0 insert-unique keyed by the nickname id.
        g_RmKillableSolars.insert(std::make_pair(entry.Nickname.ID, entry));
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
        candidates.insert(candidates.end(), candidate);           // FUN_06f96770
    }

    if (candidates.empty())
        return nullptr;
    // One candidate -> index 0 without calling rand; otherwise (rand() * Count) / 0x8000
    // (signed division).
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index].Entry;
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
            fresh.WhyDesired[0] = 0;
            fresh.WhyDesired[1] = 0;
            fresh.Name = 0;
            fresh.ArchetypeID = 0;
            fresh.AnyFaction = 0;
            g_RmCriticalLoot.insert(g_RmCriticalLoot.end(), fresh);   // FUN_06f969c0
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

// FUN_06f95cd0 -- random critical loot record for (faction, type); caller in TU63.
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
        candidates.insert(candidates.end(), &*it);               // FUN_06f937c0
    }

    if (candidates.empty())
        return nullptr;
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index];
}
