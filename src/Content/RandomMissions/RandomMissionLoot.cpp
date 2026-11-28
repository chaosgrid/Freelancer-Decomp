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
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"
#include "string_ids.h"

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
std::map<unsigned int, std::vector<FRmBonusLootEntry>> GRmBonusLoot;

// DAT_06fd0d84.
float GRmBonusLootDropChance = 0.0f;

namespace
{
    // .rdata DAT_06fbb9b8 -- the faction key used for "all".
    unsigned int const GRmBonusLootAllFactions = 0xffffffffu;

    // FUN_06f564d0 candidate: {record pointer, weight copied from record+0x14}.
    struct FRmBonusLootCandidate
    {
        FRmBonusLootEntry const* Record;
        float Weight;
    };

    // FUN_06f564d0 inner loop over one faction list; unordered compares skip the record.
    void CollectBonusLootCandidates(std::map<unsigned int, std::vector<FRmBonusLootEntry>>::iterator It,
                                    float Difficulty,
                                    std::vector<FRmBonusLootCandidate>* Candidates)
    {
        if (It == GRmBonusLoot.end())
            return;
        std::vector<FRmBonusLootEntry> const& Records = It->second;
        for (std::vector<FRmBonusLootEntry>::const_iterator Record = Records.begin();
             Record != Records.end(); ++Record)
        {
            if ((Record->DifficultyMin < Difficulty || Record->DifficultyMin == Difficulty) &&
                (Difficulty < Record->DifficultyMax || Difficulty == Record->DifficultyMax))
            {
                FRmBonusLootCandidate Candidate;
                Candidate.Record = &*Record;
                Candidate.Weight = Record->Weight;
                Candidates->push_back(Candidate);
            }
        }
    }
}

// FUN_06f56150.
float __cdecl GetRmBonusLootDropChance()
{
    return GRmBonusLootDropChance;
}

// FUN_06f56160: values of one [RMBonusLoot] section (the header is already read by the
// caller).
void __cdecl LoadRmBonusLootSection(INI_Reader* Reader)
{
    FRmBonusLootEntry Record;
    Record.Archetype = 0;
    Record.NumToDropMin = 0;
    Record.NumToDropMax = 0;
    Record.DifficultyMin = 0.0f;
    Record.DifficultyMax = 0.0f;
    Record.Weight = 0.0f;
    std::vector<unsigned int> Factions;
    // Written only by GetReputationGroup, lives across the section.
    unsigned int GroupId = 0;

    while (Reader->read_value())
    {
        if (Reader->is_value("archetype"))
        {
            pub::GetEquipmentID(Record.Archetype, Reader->get_value_string(0));
        }
        else if (Reader->is_value("num_to_drop"))
        {
            Record.NumToDropMin = Reader->get_value_int(0);
            if (Reader->is_value_empty(1))
                Record.NumToDropMax = Record.NumToDropMin;
            else
                Record.NumToDropMax = Reader->get_value_int(1);
        }
        else if (Reader->is_value("faction"))
        {
            if (_stricmp(Reader->get_value_string(0), "all") == 0)
            {
                AppendUnique(&Factions, GRmBonusLootAllFactions);
            }
            else
            {
                unsigned int ValueIndex = 0;
                while (!Reader->is_value_empty(ValueIndex))
                {
                    pub::Reputation::GetReputationGroup(GroupId,
                                                        Reader->get_value_string(ValueIndex));
                    AppendUnique(&Factions, GroupId);
                    ++ValueIndex;
                }
            }
        }
        else if (Reader->is_value("difficulty_range"))
        {
            Record.DifficultyMin = Reader->get_value_float(0);
            Record.DifficultyMax = Reader->get_value_float(1);
        }
        else if (Reader->is_value("weight"))
        {
            Record.Weight = static_cast<float>(Reader->get_value_int(0));
        }
    }

    // FUN_06f56780 inserts or finds the faction entry, FUN_06f56900 appends the record.
    for (std::vector<unsigned int>::const_iterator It = Factions.begin(); It != Factions.end();
         ++It)
    {
        std::pair<std::map<unsigned int, std::vector<FRmBonusLootEntry>>::iterator, bool> Inserted =
            GRmBonusLoot.insert(std::map<unsigned int, std::vector<FRmBonusLootEntry>>::value_type(
                *It, std::vector<FRmBonusLootEntry>()));
        Inserted.first->second.push_back(Record);
    }
}

// FUN_06f566a0. [Global] BonusLootDropChance / [RMBonusLoot].
void __cdecl LoadRmLootInfo(INI_Reader* Reader)
{
    while (Reader->read_header())
    {
        if (Reader->is_header("Global"))
        {
            while (Reader->read_value())
            {
                if (!Reader->is_value("BonusLootDropChance"))
                    continue;

                // Stored first, then clamped; unordered -> 0.0.
                GRmBonusLootDropChance = Reader->get_value_float(0);
                if (!(GRmBonusLootDropChance > 0.0f))
                    GRmBonusLootDropChance = 0.0f;
                else if (!(GRmBonusLootDropChance < 1.0f))
                    GRmBonusLootDropChance = 1.0f;
            }
        }
        else if (Reader->is_header("RMBonusLoot"))
        {
            LoadRmBonusLootSection(Reader);
        }
    }
}

// FUN_06f564d0: weighted pick among the "all" records and then the
// faction's records whose difficulty range contains Difficulty.
FRmBonusLootEntry const* __cdecl PickRmBonusLoot(unsigned int Faction, float Difficulty)
{
    FRmBonusLootEntry const* Picked = nullptr;
    std::vector<FRmBonusLootCandidate> Candidates;

    std::map<unsigned int, std::vector<FRmBonusLootEntry>>::iterator AllIt =
        GRmBonusLoot.find(GRmBonusLootAllFactions);
    std::map<unsigned int, std::vector<FRmBonusLootEntry>>::iterator FactionIt =
        GRmBonusLoot.find(Faction);
    CollectBonusLootCandidates(AllIt, Difficulty, &Candidates);
    CollectBonusLootCandidates(FactionIt, Difficulty, &Candidates);

    if (!Candidates.empty())
    {
        // x87: the sum stays on the FPU stack, rounded to float only for the target.
        double Sum = 0.0;
        for (std::vector<FRmBonusLootCandidate>::const_iterator It = Candidates.begin();
             It != Candidates.end(); ++It)
        {
            Sum = Sum + It->Weight;
        }
        float const Total = static_cast<float>(Sum);

        // A zero total skips the draw. Retail then dereferences the end iterator (reads
        // past the candidate buffer); the port returns null for that case.
        if (Sum != 0.0)
        {
            float const Target = static_cast<float>(
                static_cast<double>(std::rand()) * 3.0517578125e-05 * Total);
            double Accumulated = 0.0;
            // Loop end without a hit also dereferences end in retail; unreachable because
            // Target < Total.
            for (std::vector<FRmBonusLootCandidate>::const_iterator It = Candidates.begin();
                 It != Candidates.end(); ++It)
            {
                Accumulated = Accumulated + It->Weight;
                if (Target < Accumulated || Target == Accumulated)
                {
                    Picked = It->Record;
                    break;
                }
            }
        }
    }
    return Picked;
}

// =======================================================================================
// TU62 -- killable solars and vignette critical loot
// =======================================================================================

std::map<unsigned int, FRmKillableSolar> GRmKillableSolars;   // DAT_06fd3c20
std::vector<FRmCriticalLoot> GRmCriticalLoot;                  // DAT_06fd3c10

std::pair<std::vector<unsigned int>::iterator, bool> __cdecl RmInsertUnique(
    std::vector<unsigned int>* Values, unsigned int const& Value)
{
    std::vector<unsigned int>::iterator It = std::find(Values->begin(), Values->end(), Value);
    if (It != Values->end())
        return std::make_pair(It, false);
    // FUN_06f937c0, then retail runs the same find again; it always hits the element just
    // appended.
    Values->insert(Values->end(), Value);
    return std::make_pair(Values->end() - 1, true);
}

// FUN_06f95040 -- RandomMissions\KillableSolars.ini, called by the generator ctor.
void __cdecl LoadKillableSolars(INI_Reader* Reader)
{
    // GetMaxHitPoints out-slot, one frame slot for every section, so a failed lookup compares
    // against the previous section's value (retail: indeterminate before the first successful
    // call; the port starts from 0).
    int MaxHitPoints = 0;

    while (Reader->read_header())
    {
        if (!Reader->is_header("KillableSolar"))
            continue;

        FRmKillableSolar Entry;
        Entry.Nickname.clear();
        Entry.SolarType = -1;
        Entry.StringId = 0;
        Entry.bAnyFaction = 0;
        Entry.ArchetypeId = 0;
        Entry.LoadoutId = 0;
        Entry.HitpointsMin = 0.0f;
        Entry.HitpointsMax = 0.0f;
        Entry.DifficultyMin = 0.0f;
        Entry.DifficultyMax = 0.0f;
        Entry.ZoneTypeMask = 0;
        Entry.PilotChoices = 1;

        while (Reader->read_value())
        {
            if (Reader->is_value("nickname"))
            {
                Entry.Nickname.Id = CreateID(Reader->get_value_string());
            }
            else if (Reader->is_value("solar_type"))
            {
                // Inline walk of PTR_s_big_solar_06fce748 (4 rows), null names skipped, DACOM
                // stricmp; a miss leaves SolarType.
                char const* Value = Reader->get_value_string();
                for (unsigned int Index = 0; Index < 4; ++Index)
                {
                    if (GRmSolarTypes[Index].Name != nullptr &&
                        _stricmp(Value, GRmSolarTypes[Index].Name) == 0)
                    {
                        Entry.SolarType = GRmSolarTypes[Index].Value;
                        break;
                    }
                }
            }
            else if (Reader->is_value("string_id"))
            {
                Entry.StringId = Reader->get_value_int(0);
            }
            else if (Reader->is_value("faction"))
            {
                if (_stricmp(Reader->get_value_string(), "all") == 0)
                {
                    Entry.bAnyFaction = 1;
                }
                else
                {
                    Entry.bAnyFaction = 0;
                    for (unsigned int Index = 0; !Reader->is_value_empty(Index); ++Index)
                    {
                        unsigned int GroupId;
                        pub::Reputation::GetReputationGroup(GroupId, Reader->get_value_string(Index));
                        RmInsertUnique(&Entry.Factions, GroupId);
                    }
                }
            }
            else if (Reader->is_value("archetype"))
            {
                Entry.ArchetypeId = pub::GetNicknameId(Reader->get_value_string());
            }
            else if (Reader->is_value("loadout"))
            {
                pub::GetLoadoutID(Entry.LoadoutId, Reader->get_value_string());
            }
            else if (Reader->is_value("hitpoints"))
            {
                // A missing second value copies the first.
                Entry.HitpointsMin = static_cast<float>(Reader->get_value_int(0));
                if (Reader->is_value_empty(1))
                    Entry.HitpointsMax = Entry.HitpointsMin;
                else
                    Entry.HitpointsMax = static_cast<float>(Reader->get_value_int(1));
            }
            else if (Reader->is_value("difficulty"))
            {
                Entry.DifficultyMin = Reader->get_value_float(0);
                Entry.DifficultyMax = Reader->get_value_float(1);
            }
            else if (Reader->is_value("only_allowed_in_zone_type"))
            {
                Entry.ZoneTypeMask = 0;
                for (unsigned int Index = 0; !Reader->is_value_empty(Index); ++Index)
                {
                    char const* Value = Reader->get_value_string(Index);
                    if (_stricmp(Value, "rock") == 0)
                        Entry.ZoneTypeMask |= RM_ZONE_ROCK;
                    else if (_stricmp(Value, "debris") == 0)
                        Entry.ZoneTypeMask |= RM_ZONE_DEBRIS;
                    else if (_stricmp(Value, "ice") == 0)
                        Entry.ZoneTypeMask |= RM_ZONE_ICE;
                    else if (_stricmp(Value, "lava") == 0)
                        Entry.ZoneTypeMask |= RM_ZONE_LAVA;
                    else if (_stricmp(Value, "crystal") == 0)
                        Entry.ZoneTypeMask |= RM_ZONE_CRYSTAL;
                    // Retail ends with a stricmp against "all" whose result is discarded.
                }
            }
            else if (Reader->is_value("pilot_choices"))
            {
                Entry.PilotChoices = Reader->get_value_int(0);
            }
        }

        // Reject incomplete or out-of-range entries; the !(...) forms keep retail's x87
        // unordered (NaN) outcomes.
        if (Entry.Nickname.IsEmpty())
            continue;
        if (Entry.SolarType == -1)
            continue;
        if (!Entry.bAnyFaction && Entry.Factions.empty())
            continue;
        if (Entry.ArchetypeId == 0 || Entry.LoadoutId == 0)
            continue;
        if (!(Entry.HitpointsMin > 0.0f))
            continue;
        if (!(Entry.HitpointsMax >= Entry.HitpointsMin))
            continue;
        if (!(Entry.DifficultyMin >= 0.0f))
            continue;
        if (!(Entry.DifficultyMin <= Entry.DifficultyMax))
            continue;
        if (!(Entry.DifficultyMax <= 100.0f))
            continue;

        // Clamp both hit point bounds to the archetype maximum when the upper bound exceeds it.
        pub::GetMaxHitPoints(Entry.ArchetypeId, MaxHitPoints);
        if (static_cast<double>(Entry.HitpointsMax) > static_cast<double>(MaxHitPoints))
        {
            Entry.HitpointsMin = static_cast<float>(MaxHitPoints);
            Entry.HitpointsMax = static_cast<float>(MaxHitPoints);
        }

        // FUN_06f95ef0 insert-unique keyed by the nickname id.
        GRmKillableSolars.insert(std::make_pair(Entry.Nickname.Id, Entry));
    }
}

// FUN_06f956c0 -- random killable solar for (faction, solar type, zone mask, difficulty);
// callers in TU63.
FRmKillableSolar* __cdecl PickKillableSolar(unsigned int Faction, int SolarType,
                                            unsigned int ZoneTypeMask, float Difficulty)
{
    // 8-byte candidate {entry, difficulty}; the float half is written and never read.
    struct FCandidate
    {
        FRmKillableSolar* Entry;
        float Difficulty;
    };
    std::vector<FCandidate> Candidates;

    for (std::map<unsigned int, FRmKillableSolar>::iterator It = GRmKillableSolars.begin();
         It != GRmKillableSolars.end(); ++It)
    {
        FRmKillableSolar& Entry = It->second;
        if (!Entry.bAnyFaction &&
            std::find(Entry.Factions.begin(), Entry.Factions.end(), Faction) == Entry.Factions.end())
            continue;
        if (Entry.SolarType != SolarType)
            continue;
        if (!(Entry.DifficultyMin <= Difficulty))
            continue;
        if (!(Difficulty <= Entry.DifficultyMax))
            continue;
        if ((Entry.ZoneTypeMask | ZoneTypeMask) != ZoneTypeMask)
            continue;
        FCandidate Candidate;
        Candidate.Entry = &Entry;
        Candidate.Difficulty = Difficulty;
        Candidates.insert(Candidates.end(), Candidate);           // FUN_06f96770
    }

    if (Candidates.empty())
        return nullptr;
    // One candidate -> index 0 without calling rand; otherwise (rand() * Count) / 0x8000
    // (signed division).
    int Count = static_cast<int>(Candidates.size());
    int Index = 0;
    if (Count - 1 != 0)
        Index = (rand() * Count) / 0x8000;
    return Candidates[Index].Entry;
}

// FUN_06f95890 -- RandomMissions\VignetteCriticalLoot.ini, called by the generator ctor.
void __cdecl LoadVignetteCriticalLoot(INI_Reader* Reader)
{
    while (Reader->read_header())
    {
        if (!Reader->is_header("critical_loot"))
            continue;

        // push_back of a fresh record, then fill the new back() element. Retail leaves
        // WhyDesired and ArchetypeId of the temporary unset (stack contents); the port zeroes
        // them. The temporary dies right after the insert (FuncInfo_06fc6c20).
        {
            FRmCriticalLoot Fresh;
            Fresh.WhyDesired[0] = 0;
            Fresh.WhyDesired[1] = 0;
            Fresh.Name = 0;
            Fresh.ArchetypeId = 0;
            Fresh.bAnyFaction = 0;
            GRmCriticalLoot.insert(GRmCriticalLoot.end(), Fresh);   // FUN_06f969c0
        }
        FRmCriticalLoot* Record = &GRmCriticalLoot.back();

        while (Reader->read_value())
        {
            if (Reader->is_value("faction"))
            {
                if (_stricmp(Reader->get_value_string(), "all") == 0)
                {
                    Record->bAnyFaction = 1;
                }
                else
                {
                    Record->bAnyFaction = 0;
                    for (unsigned int Index = 0; !Reader->is_value_empty(Index); ++Index)
                    {
                        unsigned int GroupId;
                        pub::Reputation::GetReputationGroup(GroupId, Reader->get_value_string(Index));
                        RmInsertUnique(&Record->Factions, GroupId);
                    }
                }
            }
            else if (Reader->is_value("archetype"))
            {
                pub::GetEquipmentID(Record->ArchetypeId, Reader->get_value_string(0));
            }
            else if (Reader->is_value("name"))
            {
                Record->Name = Reader->get_value_int(0);
            }
            else if (Reader->is_value("why_desired"))
            {
                Record->WhyDesired[0] = Reader->get_value_int(0);
                Record->WhyDesired[1] = Reader->get_value_int(1);
            }
            else if (Reader->is_value("type"))
            {
                // Each appended unique; other words ignored.
                for (unsigned int Index = 0; !Reader->is_value_empty(Index); ++Index)
                {
                    if (_stricmp(Reader->get_value_string(Index), "destroy") == 0)
                        RmInsertUnique(&Record->Types, RmCriticalLootDestroy);
                    else if (_stricmp(Reader->get_value_string(Index), "tractor") == 0)
                        RmInsertUnique(&Record->Types, RmCriticalLootTractor);
                    else if (_stricmp(Reader->get_value_string(Index), "return") == 0)
                        RmInsertUnique(&Record->Types, RmCriticalLootReturn);
                }
            }
        }
    }
}

// FUN_06f95cd0 -- random critical loot record for (faction, type); caller in TU63.
FRmCriticalLoot* __cdecl PickCriticalLoot(unsigned int Faction, unsigned int Type)
{
    std::vector<FRmCriticalLoot*> Candidates;
    for (std::vector<FRmCriticalLoot>::iterator It = GRmCriticalLoot.begin();
         It != GRmCriticalLoot.end(); ++It)
    {
        if (!It->bAnyFaction &&
            std::find(It->Factions.begin(), It->Factions.end(), Faction) == It->Factions.end())
            continue;
        if (std::find(It->Types.begin(), It->Types.end(), Type) == It->Types.end())
            continue;
        Candidates.insert(Candidates.end(), &*It);               // FUN_06f937c0
    }

    if (Candidates.empty())
        return nullptr;
    int Count = static_cast<int>(Candidates.size());
    int Index = 0;
    if (Count - 1 != 0)
        Index = (rand() * Count) / 0x8000;
    return Candidates[Index];
}
