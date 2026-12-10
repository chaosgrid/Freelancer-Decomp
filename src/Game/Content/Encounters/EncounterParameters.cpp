// Parsing, refreshing and spawning of the encounter parameters and formations declared in
// EncounterParameters.h.
//
// Retail: Content.dll.

#include "EncounterParameters.h"

#include "NPCs/Cargo.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "Formations.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"
#include "SpaceSupport/SpawnPlacement.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"
#include "Port/BitCast.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

// Variables local to this file.
namespace
{
    // The source name of the error lines.
    const char g_EncounterParametersSource[] = "EncounterParameters.cpp";

    // The missing formations reported so far (one error line per formation id).
    std::set<unsigned int> g_ReportedFormations;
} // namespace

// The defaults of one ship line; ParseSection builds one per ship_by_class /
// ship_by_npc_arch line.
EncounterShip::EncounterShip()
    : Arch(nullptr)
    , MinCount(1)
    , MaxCount(1)
    , DifficultyOffset(0)
{
    NpcArch.Clear();
    PilotJob.Clear();
}

// Retail: 0x06ef5b50
EncounterFormation::EncounterFormation(INIReader* reader)
    : FeelingToFormation(0)
    , RerollFrequency(ENCOUNTER_REROLL_EVERY)
    , FeelingMask(ENCOUNTER_FEELING_ANY)
    , FeelingValue(-1)
    , Faction(NO_AFFILIATION)
    , Behavior(0)
    , ZoneCreationDistance(1500.0)
    , TimesToCreate(-1)
    , AllowSimultaneousCreation(true)
    , TimesCreated(0)
    , Longevity(0x18)
{
    Formation.Clear();
    FormationByClass.Clear();
    Arrival.resize(9, 1);
    ParseSection(reader);                           // the result is dropped
}

// Retail: 0x06ef5ca0
bool EncounterFormation::ParseSection(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("ship_by_class"))
        {
            EncounterShip ship;
            ship.MinCount = reader->GetValueInt(0);
            ship.MaxCount = reader->GetValueInt(1);
            AppendUnique(&ship.ShipClasses, CreateID(reader->GetValueString(2)));
            if (!reader->IsValueEmpty(3))
                ship.DifficultyOffset = reader->GetValueInt(3);
            Ships.insert(Ships.end(), 1, ship);
        }
        else if (reader->IsValue("ship_by_npc_arch"))
        {
            EncounterShip ship;
            ship.MinCount = reader->GetValueInt(0);
            ship.MaxCount = reader->GetValueInt(1);
            ship.NpcArch.ID = CreateID(reader->GetValueString(2));
            Ships.insert(Ships.end(), 1, ship);
        }
        else if (reader->IsValue("make_class"))
        {
            // Every value, into the last ship line.
            if (Ships.empty())
                continue;
            EncounterShip& ship = Ships.back();
            unsigned int index = 0;
            if (reader->IsValueEmpty(0))
                continue;
            do
            {
                AppendUnique(&ship.MakeClasses, CreateID(reader->GetValueString(index)));
                ++index;
            } while (!reader->IsValueEmpty(index));
        }
        else if (reader->IsValue("pilot"))
        {
            // Recognised and ignored.
        }
        else if (reader->IsValue("pilot_job"))
        {
            // Retail also calls IsEmpty on the last line's id and discards the result.
            if (Ships.empty())
                continue;
            Ships.back().PilotJob.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation"))
        {
            if (Formation.IsEmpty() && FormationByClass.IsEmpty())
                Formation.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation_by_class"))
        {
            if (FormationByClass.IsEmpty() && Formation.IsEmpty())
                FormationByClass.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("behavior"))
        {
            Behavior = ParseGuideBehavior(reader->GetValueString());
        }
        else if (reader->IsValue("arrival"))
        {
            ParseArrival(reader);
        }
        else if (reader->IsValue("longevity"))
        {
            Longevity = reader->GetValueInt(0);
        }
        else if (reader->IsValue("allow_simultaneous_creation"))
        {
            // Exact compares; any other value leaves the flag.
            if (strcmp(reader->GetValueString(), "yes") == 0 ||
                strcmp(reader->GetValueString(), "true") == 0)
                AllowSimultaneousCreation = true;
            else if (strcmp(reader->GetValueString(), "no") == 0 ||
                     strcmp(reader->GetValueString(), "false") == 0)
                AllowSimultaneousCreation = false;
        }
        else if (reader->IsValue("zone_creation_distance"))
        {
            ZoneCreationDistance = (double)reader->GetValueInt(0);
        }
        else if (reader->IsValue("times_to_create"))
        {
            if (strcmp(reader->GetValueString(), "infinite") == 0)
                TimesToCreate = -1;
            else
                TimesToCreate = reader->GetValueInt(0);
        }
        else if (reader->IsValue("feeling_to_local") || reader->IsValue("feeling_to_group") ||
                 reader->IsValue("feeling_to_formation") || reader->IsValue("explicit_group"))
        {
            if (FeelingToFormation == 0)
                ParseFeeling(reader);
        }
    }

    return !Ships.empty();
}

// Its only caller passes the four feeling_* / explicit_group keys, so the
// group_reroll_frequency branch is unreachable there; every call first resets FeelingValue.
// Retail: 0x06ef3cf0
void EncounterFormation::ParseFeeling(INIReader* reader)
{
    FeelingValue = -1;
    if (reader->IsValue("group_reroll_frequency"))
    {
        // A null value counts as "every"; an unknown one changes nothing.
        char const* value = reader->GetValueString(0);
        if (value == nullptr)
            RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "synch") == 0)
            RerollFrequency = ENCOUNTER_REROLL_SYNCH;
        else if (strcmp(value, "every") == 0)
            RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "once") == 0)
            RerollFrequency = ENCOUNTER_REROLL_ONCE;
        return;
    }
    if (!reader->IsValue("feeling_to_formation"))
        return;

    FeelingToFormation = 1;
    char const* feeling = reader->GetValueString(0);
    if (strcmp(feeling, "friendly") == 0)
        FeelingMask = ENCOUNTER_FEELING_FRIENDLY;
    else if (strcmp(feeling, "hostile") == 0)
        FeelingMask = ENCOUNTER_FEELING_HOSTILE;
    else if (strcmp(feeling, "same") == 0)
        FeelingMask = ENCOUNTER_FEELING_SAME;
    else if (strcmp(feeling, "any") == 0)
        FeelingMask = ENCOUNTER_FEELING_ANY;
    RerollFrequency = ENCOUNTER_REROLL_EVERY;
    FeelingValue = reader->GetValueInt(1);
}

// Retail: 0x06ef6360
void EncounterFormation::ParseArrival(INIReader* reader)
{
    Arrival.clear();
    Arrival.resize(9, 0);

    unsigned int index = 0;
    if (reader->IsValueEmpty(0))
        return;
    char name[0x34];
    do
    {
        // A leading '-' clears the flags instead of setting them; the rest is copied into a
        // 50-byte local, at most 49 chars.
        char const* value = reader->GetValueString(index);
        ++index;
        unsigned char set = 1;
        if (value[0] == '-')
        {
            set = 0;
            ++value;
        }
        size_t length = strlen(value);
        if (length >= 0x32)
            length = 0x31;
        memcpy(name, value, length);
        name[length] = '\0';

        // DACOM stricmp.
        if (_stricmp(name, "all") == 0)
        {
            Arrival[ARRIVAL_TRADELANE] = set;
            Arrival[ARRIVAL_UNNAMED_2] = set;
            Arrival[ARRIVAL_OBJECT_STATION] = set;
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
            Arrival[ARRIVAL_CRUISE] = set;
            Arrival[ARRIVAL_BUZZ] = set;
        }
        else if (_stricmp(name, "tradelane") == 0)
        {
            Arrival[ARRIVAL_TRADELANE] = set;
        }
        else if (_stricmp(name, "object_all") == 0)
        {
            Arrival[ARRIVAL_OBJECT_STATION] = set;
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_docking_ring") == 0)
        {
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
        }
        else if (_stricmp(name, "object_capital") == 0)
        {
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_jump_gate") == 0)
        {
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
        }
        else if (_stricmp(name, "object_station") == 0)
        {
            Arrival[ARRIVAL_OBJECT_STATION] = set;
        }
        else if (_stricmp(name, "cruise") == 0)
        {
            Arrival[ARRIVAL_CRUISE] = set;
        }
        else if (_stricmp(name, "buzz") == 0)
        {
            Arrival[ARRIVAL_BUZZ] = set;
        }
    } while (!reader->IsValueEmpty(index));
}

// Retail: 0x06ef3950
EncounterParameters::EncounterParameters()
    : m_SystemID(0)
    , m_ZoneID(0)
    , m_RerollInterval(0.0f)
    , m_LastRerollTime(0.0f)
    , m_Difficulty(0)
    , m_CurrentPermutation(nullptr)
{
    m_Nickname.Clear();
}

// Retail: 0x06ef3830
EncounterParameters::EncounterParameters(INIReader* reader, unsigned int const* id,
                                           unsigned int const* inSystemID)
    : m_SystemID(*inSystemID)
    , m_ZoneID(0)
    , m_RerollInterval(0.0f)
    , m_LastRerollTime(-1.0f)
    , m_Difficulty(-1)
    , m_CurrentPermutation(nullptr)                   // the end of the empty m_Permutations
{
    m_Nickname.ID = *id;
    Load(reader);                                   // the result is dropped
}

// Retail: 0x06ef3ab0
bool EncounterParameters::Load(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("EncounterFormation"))
        {
            // Inserted at the end.
            EncounterFormation formation(reader);
            m_Formations.insert(m_Formations.end(), formation);
        }
        else if (reader->IsHeader("Creation"))
        {
            ParseCreation(reader);
        }
    }

    // A file with no [EncounterFormation] has nothing to spawn: its permutations are dropped,
    // and the default permutation below has no entries.
    if (m_Formations.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: encounter 0x%08x has no [EncounterFormation]; it spawns "
                "nothing\n",
                g_EncounterParametersSource, __LINE__, reader->GetFileName(), m_Nickname.ID);
        m_Permutations.clear();
    }
    bool const hasShips = !m_Formations.empty() && !m_Formations[0].Ships.empty();

    // A permutation entry names a formation by its index; an index with no [EncounterFormation]
    // is left out of its permutation.
    int const formationCount = (int)m_Formations.size();
    for (unsigned int line = 0; line < m_Permutations.size(); ++line)
    {
        std::vector<EncounterPermutationEntry>& entries = m_Permutations[line].Entries;
        std::vector<EncounterPermutationEntry>::iterator entry = entries.begin();
        while (entry != entries.end())
        {
            if (entry->FormationIndex >= 0 && entry->FormationIndex < formationCount)
            {
                ++entry;
                continue;
            }
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [Creation] permutation line %u names formation %d, but "
                    "the file has %d [EncounterFormation] sections; the entry is left out\n",
                    g_EncounterParametersSource, __LINE__, reader->GetFileName(), line + 1,
                    entry->FormationIndex, formationCount);
            entry = entries.erase(entry);
        }
    }

    // feeling_to_formation names another formation by its index; with an index that has no
    // [EncounterFormation] the faction is picked as if the line were missing.
    for (unsigned int index = 0; index < m_Formations.size(); ++index)
    {
        EncounterFormation& formation = m_Formations[index];
        if (formation.FeelingToFormation != 1)
            continue;
        if (formation.FeelingValue >= 0 && formation.FeelingValue < formationCount)
            continue;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [EncounterFormation] %u names formation %d in "
                "feeling_to_formation, but the file has %d; the line is ignored\n",
                g_EncounterParametersSource, __LINE__, reader->GetFileName(), index,
                formation.FeelingValue, formationCount);
        formation.FeelingToFormation = 0;
    }

    // The first ship line of a formation gives its leader; with a minimum count below 1 a
    // spawn can have no leader, and SpawnFormation drops such a spawn.
    for (unsigned int index = 0; index < m_Formations.size(); ++index)
    {
        std::vector<EncounterShip> const& ships = m_Formations[index].Ships;
        if (ships.empty() || ships.front().MinCount >= 1)
            continue;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: the first ship line of [EncounterFormation] %u has a "
                "minimum count of %d; a spawn without a ship from it is dropped\n",
                g_EncounterParametersSource, __LINE__, reader->GetFileName(), index,
                ships.front().MinCount);
    }

    // No permutation -> one permutation {0, 1, ..., n-1}, weight 1.0.
    if (m_Permutations.empty())
    {
        std::vector<EncounterPermutationEntry> entries;
        for (unsigned int index = 0; index < m_Formations.size(); ++index)
        {
            EncounterPermutationEntry entry;
            entry.FormationIndex = static_cast<int>(index);
            entry.Star = false;
            entries.insert(entries.end(), 1, entry);
        }
        EncounterPermutation permutation;
        permutation.Entries = entries;
        permutation.Weight = 1.0f;
        m_Permutations.insert(m_Permutations.end(), 1, permutation);
    }

    // Refresh picks a permutation by weight; with weights that add up to 0 or less it picks
    // none, and Spawn spawns nothing.
    float weightSum = 0.0f;
    for (std::vector<EncounterPermutation>::const_iterator it = m_Permutations.begin();
         it != m_Permutations.end(); ++it)
        weightSum += it->Weight;
    if (!(weightSum > 0.0f))
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: the [Creation] permutation weights add up to %g; the "
                "encounter spawns nothing\n",
                g_EncounterParametersSource, __LINE__, reader->GetFileName(), (double)weightSum);
    }
    return hasShips;
}

// Retail: 0x06ef3ef0
void EncounterParameters::ParseCreation(INIReader* reader)
{
    std::vector<EncounterPermutationEntry> entries;
    while (reader->ReadValue())
    {
        // The local list is emptied at the top of every line.
        entries.clear();
        if (!reader->IsValue("permutation"))
            continue;

        // Skip leading spaces; the first number always goes in.
        char const* text = reader->GetValueString(0);
        int const length = (int)strlen(text);
        int position = 0;
        while (position < length && text[position] == ' ')
            ++position;
        EncounterPermutationEntry entry;
        entry.FormationIndex = (int)ParseNumber(text + position);   // truncated
        entry.Star = false;
        entries.insert(entries.end(), 1, entry);

        // Skip the digits, then ' ' and '+'; '*' marks the last entry, any other char
        // starts the next number (its digits skipped after it).
        while (position < length && text[position] >= '0' && text[position] <= '9')
            ++position;
        while (position < length)
        {
            while (position < length && (text[position] == ' ' || text[position] == '+'))
                ++position;
            if (position == length)
                break;
            if (text[position] == '*')
            {
                entries.back().Star = true;
                ++position;
                continue;
            }
            entry.FormationIndex = (int)ParseNumber(text + position);
            entry.Star = false;
            entries.insert(entries.end(), 1, entry);
            while (position < length && text[position] >= '0' && text[position] <= '9')
                ++position;
        }

        EncounterPermutation permutation;
        permutation.Weight = (float)reader->GetValueInt(1);
        permutation.Entries = entries;
        m_Permutations.insert(m_Permutations.end(), 1, permutation);

        if (!reader->IsValueEmpty(2))
            m_RerollInterval = (float)reader->GetValueInt(2);
    }
}

// Retail: 0x06ef39a0
void EncounterParameters::ApplyDifficulty(int level)
{
    if (m_Difficulty != -1)
        return;
    m_Difficulty = level;
    for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
         formation != m_Formations.end(); ++formation)
    {
        for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
             ship != formation->Ships.end(); ++ship)
        {
            if (ship->ShipClasses.empty())
                continue;
            // Formatted into a 10-char string, at most 9 chars kept.
            int tag = ship->DifficultyOffset + m_Difficulty;
            if (tag < 1)
                tag = 1;
            char buffer[0x20];
            sprintf_s(buffer, sizeof(buffer), "diff%d", tag);
            FixedString<0xa> name;
            name = buffer;
            AppendUnique(&ship->ShipClasses, CreateID(name.Data));
        }
    }
}

// Retail: 0x06ef4180
bool EncounterParameters::BuildFormationFactions(EncounterFormation* formation)
{
    formation->Factions.Items.clear();

    std::vector<unsigned int> classFactions;
    std::vector<unsigned int> archFactions;
    std::vector<unsigned int> allowed;
    std::vector<unsigned int> npcArchs;
    bool haveClassFactions = false;
    bool haveNpcArch = false;

    // Ship lines with an npc_arch are collected; the others narrow classFactions to the
    // factions that fit every such line.
    for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
         ship != formation->Ships.end(); ++ship)
    {
        if (ship->NpcArch.ID != 0)
        {
            npcArchs.insert(npcArchs.end(), ship->NpcArch.ID);
            haveNpcArch = true;
            continue;
        }
        std::vector<unsigned int> shipFactions;
        GetShipLineFactions(&*ship, &shipFactions);
        if (!haveClassFactions)
        {
            classFactions = shipFactions;
            haveClassFactions = true;
        }
        else
        {
            classFactions = IntersectIDs(classFactions, shipFactions);
        }
    }

    if (haveNpcArch)
    {
        GetNpcArchFactions(&npcArchs, &archFactions);
        if (haveClassFactions)
            allowed = IntersectIDs(classFactions, archFactions);
        else
            allowed = archFactions;
    }
    else
    {
        allowed = classFactions;
    }

    if (allowed.empty())
        return false;
    // Reserves the smaller of the two sizes, 0 when Factions is empty.
    size_t reserve = Factions.Items.size();
    if (!Factions.Items.empty() && allowed.size() < Factions.Items.size())
        reserve = allowed.size();
    formation->Factions.Items.reserve(reserve);
    // Over a by-value copy of Factions: every pair whose faction is allowed, in order.
    WeightedVector<unsigned int> const copy(Factions);
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = copy.Items.begin();
         it != copy.Items.end(); ++it)
    {
        for (std::vector<unsigned int>::iterator faction = allowed.begin(); faction != allowed.end(); ++faction)
        {
            if (*faction == it->first)
            {
                formation->Factions.Items.insert(formation->Factions.Items.end(), 1, *it);
                break;
            }
        }
    }
    return !formation->Factions.Items.empty();
}

// Both picks are WeightedVector::Pick (sum; 0 -> none; rand() * 2^-15 * sum; first running
// total >= it).
// Retail: 0x06ef44b0
bool EncounterParameters::PickFaction(EncounterFormation* formation)
{
    if (formation->Factions.Items.empty())
        return false;

    if (formation->FeelingToFormation != 1)
    {
        std::pair<unsigned int, float>* picked = formation->Factions.Pick();
        if (picked == formation->Factions.Items.data() + formation->Factions.Items.size())
            return false;
        formation->Faction = picked->first;
        return true;
    }

    // Filtered against the faction picked for formation FeelingValue (the index is not
    // checked); the by-value copy of the choices dies right after the filter.
    WeightedVector<unsigned int> matching;
    unsigned int const otherFaction = m_Formations.data()[formation->FeelingValue].Faction;
    unsigned int const mask = formation->FeelingMask;
    {
        WeightedVector<unsigned int> const choices(formation->Factions);
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it = choices.Items.begin();
             it != choices.Items.end(); ++it)
        {
            bool match;
            if (mask == ENCOUNTER_FEELING_SAME)
                match = it->first == otherFaction;                         // "same"
            else
                match = (mask & GetFactionFeelingMask(it->first, otherFaction)) != 0;
            if (match)
                matching.Items.insert(matching.Items.end(), *it);
        }
    }
    if (matching.Items.empty())
        return false;

    std::pair<unsigned int, float>* picked = matching.Pick();
    if (picked == matching.Items.data() + matching.Items.size())
        return false;
    formation->Faction = picked->first;
    return true;
}

// Retail: 0x06ef52d0
bool EncounterParameters::Refresh(float time)
{
    // The -1.0f test compares the raw bits. A reroll is due unless time - m_LastRerollTime
    // is less than m_RerollInterval or unordered with it.
    unsigned int const lastBits = BitCast<unsigned int>(m_LastRerollTime);
    bool const first = lastBits == 0xbf800000;
    bool reroll;
    if (first)
        reroll = true;
    else
        reroll = (time - m_LastRerollTime) >= m_RerollInterval;

    CSystemInfo* system = FindSystemInfo(&m_SystemID);

    // The first call builds every formation's faction choices.
    if (first)
    {
        for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
             formation != m_Formations.end(); ++formation)
            BuildFormationFactions(&*formation);                            // result dropped
    }

    for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
         formation != m_Formations.end(); ++formation)
    {
        // Forget the created objects the system no longer knows.
        std::vector<unsigned int>::iterator object = formation->CreatedObjects.begin();
        while (object != formation->CreatedObjects.end())
        {
            if (system->FindShip(*object) == nullptr)
                object = formation->CreatedObjects.erase(object);
            else
                ++object;
        }
        if (reroll)
            formation->TimesCreated = 0;

        bool pick;
        switch (formation->RerollFrequency)
        {
        case ENCOUNTER_REROLL_ONCE:
            pick = first;
            break;
        case ENCOUNTER_REROLL_SYNCH:
            pick = reroll;
            break;
        case ENCOUNTER_REROLL_EVERY:
            pick = true;
            break;
        default:
            pick = false;
            break;
        }
        // Formations tied to another formation's faction wait for the second pass.
        if (pick && formation->FeelingToFormation != 1 && !PickFaction(&*formation))
            return false;
    }

    for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
         formation != m_Formations.end(); ++formation)
    {
        bool pick;
        switch (formation->RerollFrequency)
        {
        case ENCOUNTER_REROLL_ONCE:
            pick = first;
            break;
        case ENCOUNTER_REROLL_SYNCH:
            pick = reroll;
            break;
        case ENCOUNTER_REROLL_EVERY:
            pick = true;
            break;
        default:
            pick = false;
            break;
        }
        if (pick && formation->FeelingToFormation == 1 && !PickFaction(&*formation))
            return false;
    }

    // The weighted pick of a permutation; none -> end.
    if (reroll)
    {
        EncounterPermutation* const end = m_Permutations.data() + m_Permutations.size();
        EncounterPermutation* picked = end;
        float sum = 0.0f;
        for (std::vector<EncounterPermutation>::iterator it = m_Permutations.begin();
             it != m_Permutations.end(); ++it)
            sum += it->Weight;
        if (!m_Permutations.empty() && sum != 0.0f)
        {
            // 2^-15 scales rand() into [0, 1).
            float const target = (float)rand() * 3.0517578125e-05f * sum;
            float running = 0.0f;
            for (std::vector<EncounterPermutation>::iterator it = m_Permutations.begin();
                 it != m_Permutations.end(); ++it)
            {
                running += it->Weight;
                if (target <= running)
                {
                    picked = &*it;
                    break;
                }
            }
        }
        m_CurrentPermutation = picked;
    }

    m_LastRerollTime = time;
    return true;
}

// Helpers local to this file.
namespace
{
    // Copies the plan into the guide description.
    void CopyPlanToGuideDesc(SpawnPlan const* plan, CGuideDesc* desc)
    {
        desc->Plan = *plan;
    }
} // namespace

// Retail: 0x06ef54e0
int EncounterParameters::Spawn(SpawnRequest const* request, bool const* starred,
                                std::list<DensityRestriction> const* restrictions)
{
    int result = 0;
    // Refresh leaves m_CurrentPermutation at the end of the list when no weight lets it pick
    // one (Load reports such a file); then nothing is spawned.
    if (m_CurrentPermutation == nullptr ||
        m_CurrentPermutation == m_Permutations.data() + m_Permutations.size())
        return result;
    std::vector<EncounterPermutationEntry> const& entries = m_CurrentPermutation->Entries;
    for (std::vector<EncounterPermutationEntry>::const_iterator entry = entries.begin();
         entry != entries.end(); ++entry)
    {
        EncounterFormation* formation = &m_Formations[entry->FormationIndex];
        CContentPlayerShip* playerShip = request->PlayerShip;

        int const playerRep = playerShip->ReputationHandle->GetReputation();
        float standing;
        pub::Reputation::GetReputation(playerRep, formation->Faction, standing);
        // In single player a hostile faction (<= -0.6f) needs the hostile clamp flag.
        if (pub::SinglePlayer() && standing <= -0.6f && SpacePopGetHostileClamp() == 0)
            continue;
        // The player's flags refuse hostile factions or the others
        // (both tests are skipped for a NaN standing).
        unsigned int const shipID = playerShip->SpaceObjID;
        unsigned int const flags = FindContentPlayerStateByShip(&shipID)->GetFlags();
        if ((flags & PLAYER_FLAG_NO_HOSTILE_ENCOUNTERS) != 0 && standing <= -0.6f)
            continue;
        if ((flags & PLAYER_FLAG_NO_FRIENDLY_ENCOUNTERS) != 0 && standing > -0.6f)
            continue;

        // A ship in combat takes new ships only below the zone's
        // max_battle_size; otherwise relief_time must have passed since combat ended.
        if (playerShip->IsInCombat())
        {
            SystemZone* zone = FindSystemInfo(&m_SystemID)->FindZone(m_ZoneID);
            if ((unsigned int)playerShip->GetHostileContactCount() >=
                (unsigned int)zone->Population.MaxBattleSize)  // unsigned compare
                continue;
        }
        else
        {
            double elapsed = -1.0;
            if (playerShip->GetCalmSince() != -1.0)
                elapsed = GetContentGameTime() - playerShip->GetCalmSince();
            float const elapsedStored = (float)elapsed;
            if (elapsed > 0.0)
            {
                SystemZone* zone = FindSystemInfo(&m_SystemID)->FindZone(m_ZoneID);
                // Only a stored (float) time below relief_time refuses; unordered passes.
                if (elapsedStored < zone->Population.ReliefTime)
                    continue;
            }
            else if (playerShip->GetCalmSince() != -1.0)
            {
                continue;
            }
        }

        // The formation itself must be available.
        bool spawned = false;
        if (entry->Star == *starred &&
            (formation->AllowSimultaneousCreation || formation->CreatedObjects.empty()) &&
            (formation->TimesToCreate == -1 || formation->TimesCreated < formation->TimesToCreate) &&
            formation->Faction != NO_AFFILIATION && !formation->Ships.empty())
        {
            // Every ship line needs an arch -- its npc arch, else a pick for the faction
            // (PickFactionShipLineArch with level -1).
            bool archs = true;
            for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
                 ship != formation->Ships.end(); ++ship)
            {
                if (ship->NpcArch.ID == 0)
                    ship->Arch = PickFactionShipLineArch(formation->Faction, &*ship, -1);
                else
                    ship->Arch = FindNpcShipArch(&ship->NpcArch.ID, &g_NpcShipArchs);
                if (ship->Arch == nullptr)
                {
                    archs = false;
                    break;
                }
            }
            if (archs)
            {
                ++formation->TimesCreated;
                // Unstarred spawns must pass the density restrictions.
                if (*starred ||
                    CheckDensityRestrictions(&request->Placement, restrictions, formation))
                    spawned = true;
            }
        }

        if (spawned)
        {
            // The blocks, the ships created from them and the plan.
            std::list<CContentNpcShipParams> blocks;
            std::list<CContentNpcShip*> ships;
            SpawnPlan plan;
            SpawnFormation(request, &plan, formation, &blocks);
            if (!blocks.empty())
            {
                CSystemInfo* system = FindSystemInfo(&m_SystemID);
                system->FindZone(m_ZoneID);                                   // result unused
                if (plan.Kind == SPAWN_PLAN_DOCK)
                {
                    system->CreateNpcShips(&blocks, plan.DockTarget, &ships);
                }
                else
                {
                    system->CreateNpcShips(&blocks, 0, &ships);
                    if (request->Arrival)
                    {
                        // The dock hail handler keeps quiet about each new ship for 30 s.
                        int const handlerType = GCS_HANDLER_DOCK_HAIL;
                        void* const anyPhantom = nullptr;
                        CGcsDockHailHandler* handler =
                            static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType));
                        for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                        {
                            unsigned int const newShipID = (*it)->SpaceObjID;
                            handler->SuppressHail(&newShipID, &anyPhantom, 0x1e);
                        }
                    }
                }
                // Each ship remembers the encounter.
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                    (*it)->SetEncounterParamsID(m_Nickname.ID);
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                {
                    unsigned int const newShipID = (*it)->SpaceObjID;
                    formation->CreatedObjects.insert(formation->CreatedObjects.end(), 1, newShipID);
                }
            }
            // The result is the number of blocks (not of created ships).
            result = (int)blocks.size();
        }

        // An unstarred pass stops at the first spawn.
        if (result != 0 && !*starred)
            return result;
    }
    return result;
}

// Retail: 0x06ef5a20
bool EncounterParameters::CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                                    std::list<DensityRestriction> const* restrictions,
                                                    EncounterFormation const* formation)
{
    for (std::list<DensityRestriction>::const_iterator restriction = restrictions->begin();
         restriction != restrictions->end(); ++restriction)
    {
        unsigned int const type = restriction->Type.ID;
        int count = 0;
        for (std::vector<EncounterShip>::const_iterator ship = formation->Ships.begin();
             ship != formation->Ships.end(); ++ship)
        {
            if (Contains(ship->ShipClasses, type) || Contains(ship->MakeClasses, type))
            {
                ++count;
                continue;
            }
            if (ship->NpcArch.ID == 0)
                continue;
            // The arch record is not null-tested.
            NpcShipArch const* arch = FindNpcShipArch(&ship->NpcArch.ID, &g_NpcShipArchs);
            if (Contains(arch->NpcClasses, type))
                ++count;
        }
        // Counted for every restriction; signed compares.
        int const nearValue = CountNpcShipsNear(FindSystemInfo(&m_SystemID), placement,
                                           &g_EncounterDensityRadiusSP, &g_EncounterRestrictionCone,
                                           &type);
        if (count >= 1 && nearValue + count > restriction->MaxCount)
            return false;
    }
    return true;
}

// Retail: 0x06ef4eb0
void EncounterParameters::SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                                          EncounterFormation* formation,
                                          std::list<CContentNpcShipParams>* blocks)
{
    CSystemInfo* system = FindSystemInfo(&m_SystemID);
    SystemZone* zone = system->FindZone(m_ZoneID);
    BuildFormationBlocks(formation, blocks, zone, request->ControllerID);
    // The first block leads the formation and carries its guide description. When the first
    // ship line gives no ship (Load reports a minimum count below 1), no block can lead and
    // nothing is spawned.
    if (blocks->empty() || blocks->front().GuideDesc.Pointer == nullptr)
    {
        blocks->clear();
        return;
    }
    // Arrivals in single player: the first block's InitialLifeTime = 76.0f.
    if (pub::SinglePlayer() && request->Arrival && !blocks->empty())
        blocks->front().InitialLifeTime = 76.0f;

    // PlaceSpawnFormation places the blocks and fills the plan.
    bool const placed = PlaceSpawnFormation(request, system, zone,
                                             &formation->ZoneCreationDistance, formation->Arrival,
                                             plan, &formation->Faction, blocks);
    if (!placed)
    {
        blocks->clear();
        return;
    }

    // A patrol_path leader follows the path of its placement; a placement other than cruising
    // gives it none, and the formation is then not spawned.
    CGuideDescBase const* leaderDesc = blocks->front().GuideDesc.Pointer;
    if (leaderDesc != nullptr && leaderDesc->Type == GUIDE_TYPE_PATROL_PATH && plan->Path == nullptr)
    {
        // One error line per encounter.
        static std::set<unsigned int> s_ReportedPathlessEncounters;
        if (s_ReportedPathlessEncounters.insert(m_Nickname.ID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Encounter 0x%08x has behavior patrol_path and an arrival "
                    "other than cruise; a formation placed that way has no path and is not "
                    "spawned\n",
                    g_EncounterParametersSource, __LINE__, m_Nickname.ID);
        }
        blocks->clear();
        return;
    }

    NameFormationBlocks(blocks, formation);
    SetLeaderGuideTargets(system, plan, &blocks->front());
    CContentNpcShipParams& leader = blocks->front();
    // The encounter path always gives the leader a CGuideDesc (BuildFormationBlocks).
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader.GuideDesc.Pointer);
    if (desc != nullptr)
    {
        CopyPlanToGuideDesc(plan, desc);
        if (desc->Type == GUIDE_TYPE_TRADE)
        {
            // A trade guide -- the leader's cargo pick, one unit fitted to each freighter /
            // transport of the formation BEHIND the leader. GenerateCargo has already appended
            // the leader's own fitted load to leader.Cargo, so the loop starts at the SECOND
            // block. Starting at begin() would give the leader a second CargoDesc, which the
            // server's transport loadout turns into a second pod + stack per cargo hardpoint,
            // and later an FLServer crash in CECargo::GetEquipDesc (stacks pointing at freed
            // pods).
            std::vector<CargoPick> cargo;
            GenerateCargo(system, &leader, &cargo);
            if (!cargo.empty())
            {
                std::list<CContentNpcShipParams>::iterator block = blocks->begin();
                for (++block; block != blocks->end(); ++block)
                {
                    if (!Contains(block->ClassIDs, CreateID("class_freighter")) &&
                        !Contains(block->ClassIDs, CreateID("class_transport")))
                        continue;
                    cargo.front().Count = 1;
                    FitCargoToHold(block->ShipArchID, &cargo);
                    for (std::vector<CargoPick>::const_iterator pick = cargo.begin(); pick != cargo.end(); ++pick)
                    {
                        pub::SpaceObj::CargoDesc const entry = {pick->GoodID, pick->Count};
                        block->Cargo.insert(block->Cargo.end(), 1, entry);
                    }
                }
            }
        }
    }

    // The leader's placement.
    Transform placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.rotation.e[row][column] = leader.Orientation.e[row][column];
    }
    placement.translation = leader.Position;

    // formation_by_class through the faction's formations, else formation.
    IDString formationID;
    formationID.Clear();
    if (!formation->FormationByClass.IsEmpty())
        GetFactionProps(&formation->Faction)->GetFormation(&formation->FormationByClass.ID,
                                                           &formationID.ID);
    else if (!formation->Formation.IsEmpty())
        formationID.ID = formation->Formation.ID;
    if (!formationID.IsEmpty() && blocks->size() > 1)
    {
        // A formation that formations.ini does not define cannot lay the ships out; the
        // formation is not spawned.
        Formation* const layout = FindFormation(&formationID.ID);
        if (layout == nullptr)
        {
            if (g_ReportedFormations.insert(formationID.ID).second)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: Encounter 0x%08x names formation 0x%08x, which does "
                        "not exist; the encounter formation is not spawned\n",
                        g_EncounterParametersSource, __LINE__, m_Nickname.ID, formationID.ID);
            }
            blocks->clear();
            return;
        }
        PlaceFormationBlocks(blocks, layout, &placement);
    }

    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
        SpacePopClampBlockAttitudes(request->PlayerShip, &*block);
}

// Retail: 0x06ef4780
void EncounterParameters::BuildFormationBlocks(EncounterFormation const* formation,
                                               std::list<CContentNpcShipParams>* blocks,
                                               SystemZone* zone, unsigned int controllerID)
{
    int lineIndex = 0;
    for (std::vector<EncounterShip>::const_iterator line = formation->Ships.begin();
         line != formation->Ships.end(); ++line, ++lineIndex)
    {
        // A fresh block with a new guide description (held once).
        CContentNpcShipParams params;
        params.ControllerID = controllerID;
        CGuideDesc* desc = new CGuideDesc();
        params.GuideDesc = desc;
        NpcShipArch* arch = line->Arch;
        params.Level = arch->Level;
        if (lineIndex == 0)
        {
            // The leader's guide wanders in the zone with the behavior.
            desc->WanderZone = &zone->ZoneID;
            desc->Type = formation->Behavior;
        }
        else if (params.GuideDesc != nullptr)
        {
            params.GuideDesc->Release();
            params.GuideDesc = nullptr;
        }
        // The doubled lifetime is computed in x87 precision before the float store.
        params.Longevity = (float)formation->Longevity;
        params.InitialLifeTime = (float)((double)formation->Longevity * 2.0);

        int const count = RandomIndex(line->MaxCount - line->MinCount + 1) + line->MinCount;
        for (int shipIndex = 0; shipIndex < count; ++shipIndex)
        {
            ApplyNpcShipArch(&params, arch, nullptr,
                             line->PilotJob.IsEmpty() ? nullptr : &line->PilotJob);
            if (shipIndex > 0 && params.GuideDesc != nullptr)
            {
                params.GuideDesc->Release();
                params.GuideDesc = nullptr;
            }
            // make_class ids join the block's classes uniquely.
            for (std::vector<unsigned int>::const_iterator classObject = line->MakeClasses.begin();
                 classObject != line->MakeClasses.end(); ++classObject)
            {
                if (!Contains(params.ClassIDs, *classObject))
                    params.ClassIDs.insert(params.ClassIDs.end(), *classObject);
            }
            blocks->push_back(params);
        }
    }
}

// Retail: 0x06ef4cf0
void __cdecl NameFormationBlocks(std::list<CContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation)
{
    // The leader's guide type and the block count; the guide is not null-tested.
    NpcNameRequest request(blocks->front().GuideDesc->Type, (int)blocks->size(),
                            0, 0, 0);
    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
    {
        request.RankLevel = block->Level;
        request.ShipArchID = block->ShipArchID;
        NpcNameParams name;
        PickNpcNameGender(formation->Faction, &name);
        if (BuildNpcName(formation->Faction, &request, &name, true))
        {
            ApplyNpcShipFaction(formation->Faction, name.Gender, &*block);
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->ReputationHandle);
        }
        // The leader's name fixes the designation of the others.
        if (block == blocks->begin())
        {
            GetFirstNameValue(&name.First, &name.Second, &request.Desig);
            GetFirstNameLastValue(&name.First, &name.Second, &request.DesigNumber);
        }
        ++request.EscortNumber;
    }
}
