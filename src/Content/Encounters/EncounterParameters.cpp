// Parsing, refreshing and spawning of the encounter parameters and formations declared in
// EncounterParameters.h.
//
// Retail: Content.dll, TU29 (06ef3630-06ef8d40).

#include "EncounterParameters.h"

#include "NPCs/Cargo.h"      // TU44 GetShipLineFactions / GetNpcArchFactions / GetFactionFeelingMask
#include "Core/StaticIDs.h"   // TU29's 16 static-init thunks
#include "Core/ContentInternal.h"    // GetContentGameTime
#include "Core/ContentPlayerState.h" // CContentPlayerShip, FindContentPlayerStateByShip (TU46)
#include "SpaceSupport/DockQueues.h"         // CountNpcShipsNear, PlaceFormationBlocks (TU53)
#include "Formations.h"         // FindFormation (TU31)
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48)
#include "Comms/Gcs.h"                // GetGcsHandler, CGcsDockHailHandler (TU25)
#include "Guides/Guides.h"
#include "NPCs/NpcNames.h"           // TU42 name generation
#include "NPCs/ContentNpcShip.h"            // CContentNpcShip, CContentNpcShipParams (TU43)
#include "NPCs/NpcArchetypes.h"           // FindNpcShipArch, g_NpcShipArchs (TU42)
#include "SpaceSupport/SpacePop.h"         // SpawnRequest, SpacePopClampBlockAttitudes (TU52)
#include "SpaceSupport/SpawnPlacement.h"     // PlaceSpawnFormation (TU53 FUN_06f65f10)
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"            // Transform
#include "Port/BitCast.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    // The unique insert of FUN_06ef5ca0 / FUN_06ef39a0: a linear find, then insert(end);
    // retail re-finds the id afterwards and discards the result (FUN_06eb5f30 +
    // FUN_06fa6e80).
    void AddUniqueID(std::vector<unsigned int>* ids, unsigned int id)
    {
        for (std::vector<unsigned int>::iterator it = ids->begin(); it != ids->end(); ++it)
        {
            if (*it == id)
                return;
        }
        ids->insert(ids->end(), id);                                        // FUN_06eae440
    }

    // FUN_06ef7430 (cdecl, hidden return): the ids of A that are also in B, each once, in
    // A's order; the result's capacity equals its size.
    std::vector<unsigned int> IntersectIDs(std::vector<unsigned int> const& a,
                                           std::vector<unsigned int> const& b)
    {
        std::vector<unsigned int> result;
        for (std::vector<unsigned int>::const_iterator it = a.begin(); it != a.end(); ++it)
        {
            bool inB = false;
            for (std::vector<unsigned int>::const_iterator other = b.begin(); other != b.end(); ++other)
            {
                if (*other == *it)
                {
                    inB = true;
                    break;
                }
            }
            if (!inB)
                continue;
            bool known = false;
            for (std::vector<unsigned int>::iterator kept = result.begin(); kept != result.end(); ++kept)
            {
                if (*kept == *it)
                {
                    known = true;
                    break;
                }
            }
            if (!known)
                result.push_back(*it);                                      // FUN_06eb5770
        }
        return std::vector<unsigned int>(result.begin(), result.end());
    }
}

// The ship locals of FUN_06ef5ca0 (inlined twice).
EncounterShip::EncounterShip()
    : arch(nullptr)
    , minCount(1)
    , maxCount(1)
    , difficultyOffset(0)
{
    npcArch.Clear();
    pilotJob.Clear();
}

// FUN_06ef5b50.
EncounterFormation::EncounterFormation(INIReader* reader)
    : m_FeelingToFormation(0)
    , m_RerollFrequency(ENCOUNTER_REROLL_EVERY)
    , m_FeelingMask(ENCOUNTER_FEELING_ANY)
    , Field_0x0c(-1)
    , m_FeelingValue(-1)
    , m_Faction(0xffffffff)
    , m_Behavior(0)
    , m_ZoneCreationDistance(1500.0)                  // 0x4097700000000000
    , m_TimesToCreate(-1)
    , m_AllowSimultaneousCreation(true)
    , m_TimesCreated(0)
    , m_Longevity(0x18)
{
    m_Formation.Clear();
    m_FormationByClass.Clear();
    m_Arrival.resize(9, 1);
    ParseSection(reader);                           // the result is dropped
}

// FUN_06ef5ca0.
bool EncounterFormation::ParseSection(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("ship_by_class"))
        {
            EncounterShip ship;
            ship.minCount = reader->GetValueInt(0);
            ship.maxCount = reader->GetValueInt(1);
            AddUniqueID(&ship.shipClasses, CreateID(reader->GetValueString(2)));
            if (!reader->IsValueEmpty(3))
                ship.difficultyOffset = reader->GetValueInt(3);
            m_Ships.insert(m_Ships.end(), 1, ship);                             // FUN_06ef6d60
        }
        else if (reader->IsValue("ship_by_npc_arch"))
        {
            EncounterShip ship;
            ship.minCount = reader->GetValueInt(0);
            ship.maxCount = reader->GetValueInt(1);
            ship.npcArch.m_ID = CreateID(reader->GetValueString(2));
            m_Ships.insert(m_Ships.end(), 1, ship);                             // FUN_06ef6d60
        }
        else if (reader->IsValue("make_class"))
        {
            // Every value, into the last ship line.
            if (m_Ships.empty())
                continue;
            EncounterShip& ship = m_Ships.back();
            unsigned int index = 0;
            if (reader->IsValueEmpty(0))
                continue;
            do
            {
                AddUniqueID(&ship.makeClasses, CreateID(reader->GetValueString(index)));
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
            if (m_Ships.empty())
                continue;
            m_Ships.back().pilotJob.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation"))
        {
            if (m_Formation.IsEmpty() && m_FormationByClass.IsEmpty())
                m_Formation.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation_by_class"))
        {
            if (m_FormationByClass.IsEmpty() && m_Formation.IsEmpty())
                m_FormationByClass.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("behavior"))
        {
            m_Behavior = ParseGuideBehavior(reader->GetValueString());       // FUN_06f07a80
        }
        else if (reader->IsValue("arrival"))
        {
            ParseArrival(reader);                                           // FUN_06ef6360
        }
        else if (reader->IsValue("longevity"))
        {
            m_Longevity = reader->GetValueInt(0);
        }
        else if (reader->IsValue("allow_simultaneous_creation"))
        {
            // Exact compares; any other value leaves the flag.
            if (strcmp(reader->GetValueString(), "yes") == 0 ||
                strcmp(reader->GetValueString(), "true") == 0)
                m_AllowSimultaneousCreation = true;
            else if (strcmp(reader->GetValueString(), "no") == 0 ||
                     strcmp(reader->GetValueString(), "false") == 0)
                m_AllowSimultaneousCreation = false;
        }
        else if (reader->IsValue("zone_creation_distance"))
        {
            m_ZoneCreationDistance = (double)reader->GetValueInt(0);
        }
        else if (reader->IsValue("times_to_create"))
        {
            if (strcmp(reader->GetValueString(), "infinite") == 0)
                m_TimesToCreate = -1;
            else
                m_TimesToCreate = reader->GetValueInt(0);
        }
        else if (reader->IsValue("feeling_to_local") || reader->IsValue("feeling_to_group") ||
                 reader->IsValue("feeling_to_formation") || reader->IsValue("explicit_group"))
        {
            if (m_FeelingToFormation == 0)
                ParseFeeling(reader);                                       // FUN_06ef3cf0
        }
    }

    return !m_Ships.empty();
}

// FUN_06ef3cf0. Its only caller passes the four feeling_* /
// explicit_group keys, so the group_reroll_frequency branch is unreachable there; every
// call first resets m_FeelingValue.
void EncounterFormation::ParseFeeling(INIReader* reader)
{
    m_FeelingValue = -1;
    if (reader->IsValue("group_reroll_frequency"))
    {
        // A null value counts as "every"; an unknown one changes nothing.
        char const* value = reader->GetValueString(0);
        if (value == nullptr)
            m_RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "synch") == 0)
            m_RerollFrequency = ENCOUNTER_REROLL_SYNCH;
        else if (strcmp(value, "every") == 0)
            m_RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "once") == 0)
            m_RerollFrequency = ENCOUNTER_REROLL_ONCE;
        return;
    }
    if (!reader->IsValue("feeling_to_formation"))
        return;

    m_FeelingToFormation = 1;
    char const* feeling = reader->GetValueString(0);
    if (strcmp(feeling, "friendly") == 0)
        m_FeelingMask = ENCOUNTER_FEELING_FRIENDLY;
    else if (strcmp(feeling, "hostile") == 0)
        m_FeelingMask = ENCOUNTER_FEELING_HOSTILE;
    else if (strcmp(feeling, "same") == 0)
        m_FeelingMask = ENCOUNTER_FEELING_SAME;
    else if (strcmp(feeling, "any") == 0)
        m_FeelingMask = ENCOUNTER_FEELING_ANY;
    m_RerollFrequency = ENCOUNTER_REROLL_EVERY;
    m_FeelingValue = reader->GetValueInt(1);
}

// FUN_06ef6360.
void EncounterFormation::ParseArrival(INIReader* reader)
{
    m_Arrival.clear();
    m_Arrival.resize(9, 0);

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
            m_Arrival[ARRIVAL_TRADELANE] = set;
            m_Arrival[ARRIVAL_UNNAMED_2] = set;
            m_Arrival[ARRIVAL_OBJECT_STATION] = set;
            m_Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            m_Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            m_Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
            m_Arrival[ARRIVAL_CRUISE] = set;
            m_Arrival[ARRIVAL_BUZZ] = set;
        }
        else if (_stricmp(name, "tradelane") == 0)
        {
            m_Arrival[ARRIVAL_TRADELANE] = set;
        }
        else if (_stricmp(name, "object_all") == 0)
        {
            m_Arrival[ARRIVAL_OBJECT_STATION] = set;
            m_Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            m_Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            m_Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_docking_ring") == 0)
        {
            m_Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
        }
        else if (_stricmp(name, "object_capital") == 0)
        {
            m_Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_jump_gate") == 0)
        {
            m_Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
        }
        else if (_stricmp(name, "object_station") == 0)
        {
            m_Arrival[ARRIVAL_OBJECT_STATION] = set;
        }
        else if (_stricmp(name, "cruise") == 0)
        {
            m_Arrival[ARRIVAL_CRUISE] = set;
        }
        else if (_stricmp(name, "buzz") == 0)
        {
            m_Arrival[ARRIVAL_BUZZ] = set;
        }
    } while (!reader->IsValueEmpty(index));
}

// FUN_06ef3950.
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

// FUN_06ef3830.
EncounterParameters::EncounterParameters(INIReader* reader, unsigned int const* id,
                                           unsigned int const* inSystemID)
    : m_SystemID(*inSystemID)
    , m_ZoneID(0)
    , m_RerollInterval(0.0f)
    , m_LastRerollTime(-1.0f)
    , m_Difficulty(-1)
    , m_CurrentPermutation(nullptr)                   // retail copies +0x20 (null) into +0x28
{
    m_Nickname.m_ID = *id;
    Load(reader);                                   // the result is dropped
}

// FUN_06ef3ab0.
bool EncounterParameters::Load(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("EncounterFormation"))
        {
            // Inserted at the end (FUN_06ef69a0).
            EncounterFormation formation(reader);
            m_Formations.insert(m_Formations.end(), formation);
        }
        else if (reader->IsHeader("Creation"))
        {
            ParseCreation(reader);                                          // FUN_06ef3ef0
        }
    }

    // Retail reads the first formation's ship vector through the begin pointer without
    // testing it, so a file with no [EncounterFormation] faults there; operator[] on the
    // empty vector fails the same way.
    bool const hasShips = !m_Formations[0].m_Ships.empty();

    // No permutation -> one permutation {0, 1, ..., n-1}, weight 1.0. EH map 06fc0dd4:
    // state 4 is the local entry list, state 5 the permutation copied from it.
    if (m_Permutations.empty())
    {
        std::vector<EncounterPermutationEntry> entries;
        for (unsigned int index = 0; index < m_Formations.size(); ++index)
        {
            EncounterPermutationEntry entry;
            entry.formationIndex = static_cast<int>(index);
            entry.star = false;
            entries.insert(entries.end(), 1, entry);                        // FUN_06f96770
        }
        EncounterPermutation permutation;
        permutation.entries = entries;                                      // FUN_06ed2700
        permutation.weight = 1.0f;
        m_Permutations.insert(m_Permutations.end(), 1, permutation);            // FUN_06ef70c0
    }
    return hasShips;
}

// FUN_06ef3ef0.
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
        entry.formationIndex = (int)ParseNumber(text + position);   // ftol
        entry.star = false;
        entries.insert(entries.end(), 1, entry);                            // FUN_06f96770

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
                entries.back().star = true;
                ++position;
                continue;
            }
            entry.formationIndex = (int)ParseNumber(text + position);
            entry.star = false;
            entries.insert(entries.end(), 1, entry);
            while (position < length && text[position] >= '0' && text[position] <= '9')
                ++position;
        }

        EncounterPermutation permutation;
        permutation.weight = (float)reader->GetValueInt(1);
        permutation.entries = entries;                                      // FUN_06ed2700
        m_Permutations.insert(m_Permutations.end(), 1, permutation);            // FUN_06ef70c0

        if (!reader->IsValueEmpty(2))
            m_RerollInterval = (float)reader->GetValueInt(2);
    }
}

// FUN_06ef39a0.
void EncounterParameters::ApplyDifficulty(int level)
{
    if (m_Difficulty != -1)
        return;
    m_Difficulty = level;
    for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
         formation != m_Formations.end(); ++formation)
    {
        for (std::vector<EncounterShip>::iterator ship = formation->m_Ships.begin();
             ship != formation->m_Ships.end(); ++ship)
        {
            if (ship->shipClasses.empty())
                continue;
            // TString<10> sprintf (FUN_06ef66e0: vsprintf into a local, at most 9 chars kept).
            int tag = ship->difficultyOffset + m_Difficulty;
            if (tag < 1)
                tag = 1;
            char buffer[0x20];
            sprintf_s(buffer, sizeof(buffer), "diff%d", tag);
            FixedString<0xa> name;
            name = buffer;
            AddUniqueID(&ship->shipClasses, CreateID(name.data));
        }
    }
}

// FUN_06ef4180.
bool EncounterParameters::BuildFormationFactions(EncounterFormation* formation)
{
    formation->m_Factions.m_Items.clear();

    std::vector<unsigned int> classFactions;
    std::vector<unsigned int> archFactions;
    std::vector<unsigned int> allowed;
    std::vector<unsigned int> npcArchs;
    bool haveClassFactions = false;
    bool haveNpcArch = false;

    // Ship lines with an npc_arch are collected; the others narrow ClassFactions to the
    // factions that fit every such line.
    for (std::vector<EncounterShip>::iterator ship = formation->m_Ships.begin();
         ship != formation->m_Ships.end(); ++ship)
    {
        if (ship->npcArch.m_ID != 0)
        {
            npcArchs.insert(npcArchs.end(), ship->npcArch.m_ID);              // FUN_06eae440
            haveNpcArch = true;
            continue;
        }
        std::vector<unsigned int> shipFactions;
        GetShipLineFactions(&*ship, &shipFactions);                         // FUN_06f35540
        if (!haveClassFactions)
        {
            classFactions = shipFactions;                                   // FUN_06eb6560
            haveClassFactions = true;
        }
        else
        {
            classFactions = IntersectIDs(classFactions, shipFactions);      // FUN_06ef7430
        }
    }

    if (haveNpcArch)
    {
        GetNpcArchFactions(&npcArchs, &archFactions);                       // FUN_06f35310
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
    // reserve(min(Allowed, Factions)) -- Factions' size when it is not larger than
    // Allowed's, 0 when it is empty.
    size_t reserve = m_Factions.m_Items.size();
    if (!m_Factions.m_Items.empty() && allowed.size() < m_Factions.m_Items.size())
        reserve = allowed.size();
    formation->m_Factions.m_Items.reserve(reserve);
    // FUN_06ef75a0 over a by-value copy of Factions: every pair whose faction is allowed,
    // in order.
    WeightedVector<unsigned int> const copy(m_Factions);
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = copy.m_Items.begin();
         it != copy.m_Items.end(); ++it)
    {
        for (std::vector<unsigned int>::iterator faction = allowed.begin(); faction != allowed.end(); ++faction)
        {
            if (*faction == it->first)
            {
                formation->m_Factions.m_Items.insert(formation->m_Factions.m_Items.end(), 1, *it);  // FUN_06f96770
                break;
            }
        }
    }
    return !formation->m_Factions.m_Items.empty();
}

// FUN_06ef44b0. Both picks are weighted_vector::Pick inlined (sum; 0 -> none;
// rand() * 2^-15 * sum; first running total >= it).
bool EncounterParameters::PickFaction(EncounterFormation* formation)
{
    if (formation->m_Factions.m_Items.empty())
        return false;

    if (formation->m_FeelingToFormation != 1)
    {
        std::pair<unsigned int, float>* picked = formation->m_Factions.Pick();
        if (picked == formation->m_Factions.m_Items.data() + formation->m_Factions.m_Items.size())
            return false;
        formation->m_Faction = picked->first;
        return true;
    }

    // The faction picked for formation m_FeelingValue (index read unchecked). EH map
    // 06fc0eac: the output list is state 0, the by-value copy of the choices state 1; the
    // copy dies right after the filter.
    WeightedVector<unsigned int> matching;
    unsigned int const otherFaction = m_Formations.data()[formation->m_FeelingValue].m_Faction;
    unsigned int const mask = formation->m_FeelingMask;
    {
        WeightedVector<unsigned int> const choices(formation->m_Factions);
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it = choices.m_Items.begin();
             it != choices.m_Items.end(); ++it)
        {
            bool match;
            if (mask == ENCOUNTER_FEELING_SAME)
                match = it->first == otherFaction;                         // "same"
            else
                match = (mask & GetFactionFeelingMask(it->first, otherFaction)) != 0;   // FUN_06f350f0
            if (match)
                matching.m_Items.insert(matching.m_Items.end(), *it);           // FUN_06ef6bb0
        }
    }
    if (matching.m_Items.empty())
        return false;

    std::pair<unsigned int, float>* picked = matching.Pick();
    if (picked == matching.m_Items.data() + matching.m_Items.size())
        return false;
    formation->m_Faction = picked->first;
    return true;
}

// FUN_06ef52d0.
bool EncounterParameters::Refresh(float time)
{
    // The -1.0f tests compare the raw bits (0xbf800000). A reroll is due unless
    // Time - m_LastRerollTime < m_RerollInterval (x87 C0 test).
    unsigned int const lastBits = BitCast<unsigned int>(m_LastRerollTime);
    bool const first = lastBits == 0xbf800000;
    bool reroll;
    if (first)
        reroll = true;
    else
        reroll = (time - m_LastRerollTime) >= m_RerollInterval;

    CSystemInfo* system = FindSystemInfo(&m_SystemID);                         // FUN_06f75f30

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
        std::vector<unsigned int>::iterator object = formation->m_CreatedObjects.begin();
        while (object != formation->m_CreatedObjects.end())
        {
            if (system->FindShip(*object) == nullptr)                       // FUN_06f73930
                object = formation->m_CreatedObjects.erase(object);
            else
                ++object;
        }
        if (reroll)
            formation->m_TimesCreated = 0;

        bool pick;
        switch (formation->m_RerollFrequency)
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
        if (pick && formation->m_FeelingToFormation != 1 && !PickFaction(&*formation))
            return false;
    }

    for (std::vector<EncounterFormation>::iterator formation = m_Formations.begin();
         formation != m_Formations.end(); ++formation)
    {
        bool pick;
        switch (formation->m_RerollFrequency)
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
        if (pick && formation->m_FeelingToFormation == 1 && !PickFaction(&*formation))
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
            sum += it->weight;
        if (!m_Permutations.empty() && sum != 0.0f)
        {
            // 2^-15 = DAT_06fb4448.
            float const target = (float)rand() * 3.0517578125e-05f * sum;
            float running = 0.0f;
            for (std::vector<EncounterPermutation>::iterator it = m_Permutations.begin();
                 it != m_Permutations.end(); ++it)
            {
                running += it->weight;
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

namespace
{
    // The linear finds of FUN_06ef5a20 / FUN_06ef4eb0 (FUN_06eb5f30): Id in Ids.
    bool ContainsID(std::vector<unsigned int> const* ids, unsigned int id)
    {
        for (std::vector<unsigned int>::const_iterator it = ids->begin(); it != ids->end(); ++it)
        {
            if (*it == id)
                return true;
        }
        return false;
    }

    // FUN_06ef4eb0: 0xe dwords of the plan into the guide description's +0x10..+0x47 block.
    void CopyPlanToGuideDesc(SpawnPlan const* plan, CGuideDesc* desc)
    {
        desc->m_Plan = *plan;
    }
}

// FUN_06ef54e0.
int EncounterParameters::Spawn(SpawnRequest const* request, bool const* starred,
                                std::list<DensityRestriction> const* restrictions)
{
    int result = 0;
    // m_CurrentPermutation is dereferenced as is (Refresh leaves it at the end of the list
    // only when every weight is 0).
    std::vector<EncounterPermutationEntry> const& entries = m_CurrentPermutation->entries;
    for (std::vector<EncounterPermutationEntry>::const_iterator entry = entries.begin();
         entry != entries.end(); ++entry)
    {
        EncounterFormation* formation = &m_Formations[entry->formationIndex];
        CContentPlayerShip* playerShip = request->playerShip;

        int const playerRep = playerShip->m_ReputationHandle->GetReputation();  // FUN_06f33f80
        float standing;
        pub::Reputation::GetReputation(playerRep, formation->m_Faction, standing);
        // In single player a hostile faction (<= -0.6f, DAT_06fb7830) needs the hostile
        // clamp flag.
        if (pub::SinglePlayer() && standing <= -0.6f && SpacePopGetHostileClamp() == 0)
            continue;
        // The player's flags refuse hostile factions or the others
        // (both tests are skipped for a NaN standing).
        unsigned int const shipID = playerShip->m_SpaceObjID;
        unsigned int const flags = FindContentPlayerStateByShip(&shipID)->GetFlags();   // FUN_06f49bc0
        if ((flags & PLAYER_FLAG_NO_HOSTILE_ENCOUNTERS) != 0 && standing <= -0.6f)
            continue;
        if ((flags & PLAYER_FLAG_NO_FRIENDLY_ENCOUNTERS) != 0 && standing > -0.6f)
            continue;

        // A ship in combat (slot 2, +0x11c) takes new ships only below the zone's
        // max_battle_size; otherwise relief_time must have passed since combat ended.
        if (playerShip->IsInCombat())
        {
            SystemZone* zone = FindSystemInfo(&m_SystemID)->FindZone(m_ZoneID);
            if ((unsigned int)playerShip->GetHostileContactCount() >=
                (unsigned int)zone->m_Population.m_MaxBattleSize)  // unsigned compare
                continue;
        }
        else
        {
            double elapsed = -1.0;                                          // DAT_06fb78f0
            if (playerShip->GetCalmSince() != -1.0)
                elapsed = GetContentGameTime() - playerShip->GetCalmSince();   // FUN_06efec10
            float const elapsedStored = (float)elapsed;
            if (elapsed > 0.0)
            {
                SystemZone* zone = FindSystemInfo(&m_SystemID)->FindZone(m_ZoneID);
                // Only a stored (float) time below relief_time refuses; unordered passes.
                if (elapsedStored < zone->m_Population.m_ReliefTime)
                    continue;
            }
            else if (playerShip->GetCalmSince() != -1.0)
            {
                continue;
            }
        }

        // The formation itself must be available.
        bool spawned = false;
        if (entry->star == *starred &&
            (formation->m_AllowSimultaneousCreation || formation->m_CreatedObjects.empty()) &&
            (formation->m_TimesToCreate == -1 || formation->m_TimesCreated < formation->m_TimesToCreate) &&
            formation->m_Faction != 0xffffffff && !formation->m_Ships.empty())
        {
            // Every ship line needs an arch -- its npc arch, else a pick for the faction
            // (FUN_06f35890 with level -1).
            bool archs = true;
            for (std::vector<EncounterShip>::iterator ship = formation->m_Ships.begin();
                 ship != formation->m_Ships.end(); ++ship)
            {
                if (ship->npcArch.m_ID == 0)
                    ship->arch = PickFactionShipLineArch(formation->m_Faction, &*ship, -1);
                else
                    ship->arch = FindNpcShipArch(&ship->npcArch.m_ID, &g_NpcShipArchs);   // FUN_06f32480
                if (ship->arch == nullptr)
                {
                    archs = false;
                    break;
                }
            }
            if (archs)
            {
                ++formation->m_TimesCreated;
                // Unstarred spawns must pass the density restrictions.
                if (*starred ||
                    CheckDensityRestrictions(&request->placement, restrictions, formation))
                    spawned = true;
            }
        }

        if (spawned)
        {
            // The blocks, the ships created from them and the plan.
            std::list<CContentNpcShipParams> blocks;
            std::list<CContentNpcShip*> ships;
            SpawnPlan plan;
            SpawnFormation(request, &plan, formation, &blocks);             // FUN_06ef4eb0
            if (!blocks.empty())
            {
                CSystemInfo* system = FindSystemInfo(&m_SystemID);
                system->FindZone(m_ZoneID);                                   // result unused
                if (plan.kind == SPAWN_PLAN_DOCK)
                {
                    system->CreateNpcShips(&blocks, plan.dockTarget, &ships);   // FUN_06f73810
                }
                else
                {
                    system->CreateNpcShips(&blocks, 0, &ships);
                    if (request->arrival)
                    {
                        // The dock hail handler keeps quiet about each new ship for 30 s.
                        int const handlerType = GCS_HANDLER_DOCK_HAIL;
                        void* const anyPhantom = nullptr;                   // DAT_06fb7834
                        CGcsDockHailHandler* handler =
                            static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType));   // FUN_06ee93f0
                        for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                        {
                            unsigned int const newShipID = (*it)->m_SpaceObjID;
                            handler->SuppressHail(&newShipID, &anyPhantom, 0x1e);   // FUN_06ee9b70
                        }
                    }
                }
                // Each ship remembers the encounter (+0x5ac).
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                    (*it)->m_EncounterParamsID.m_ID = m_Nickname.m_ID;
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                {
                    unsigned int const newShipID = (*it)->m_SpaceObjID;
                    formation->m_CreatedObjects.insert(formation->m_CreatedObjects.end(), 1, newShipID);   // FUN_06f937c0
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

// FUN_06ef5a20.
bool EncounterParameters::CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                                    std::list<DensityRestriction> const* restrictions,
                                                    EncounterFormation const* formation)
{
    for (std::list<DensityRestriction>::const_iterator restriction = restrictions->begin();
         restriction != restrictions->end(); ++restriction)
    {
        unsigned int const type = restriction->type.m_ID;
        int count = 0;
        for (std::vector<EncounterShip>::const_iterator ship = formation->m_Ships.begin();
             ship != formation->m_Ships.end(); ++ship)
        {
            if (ContainsID(&ship->shipClasses, type) || ContainsID(&ship->makeClasses, type))
            {
                ++count;
                continue;
            }
            if (ship->npcArch.m_ID == 0)
                continue;
            // The arch record is not null-tested.
            NpcShipArch const* arch = FindNpcShipArch(&ship->npcArch.m_ID, &g_NpcShipArchs);
            if (ContainsID(&arch->m_NpcClasses, type))
                ++count;
        }
        // Counted for every restriction; signed compares.
        int const nearValue = CountNpcShipsNear(FindSystemInfo(&m_SystemID), placement,
                                           &g_EncounterDensityRadiusSP, &g_EncounterRestrictionCone,
                                           &type);                           // FUN_06f67440
        if (count >= 1 && nearValue + count > restriction->maxCount)
            return false;
    }
    return true;
}

// FUN_06ef4eb0.
void EncounterParameters::SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                                          EncounterFormation* formation,
                                          std::list<CContentNpcShipParams>* blocks)
{
    CSystemInfo* system = FindSystemInfo(&m_SystemID);
    SystemZone* zone = system->FindZone(m_ZoneID);
    BuildFormationBlocks(formation, blocks, zone, request->controllerID);   // FUN_06ef4780
    // Arrivals in single player: the first block's +0x108 = 76.0f.
    if (pub::SinglePlayer() && request->arrival && !blocks->empty())
        blocks->front().m_InitialLifeTime = 76.0f;

    // TU53 places the blocks and fills the plan.
    bool const placed = PlaceSpawnFormation(request, system, zone,
                                             &formation->m_ZoneCreationDistance, formation->m_Arrival,
                                             plan, &formation->m_Faction, blocks);    // FUN_06f65f10
    if (!placed)
    {
        blocks->clear();
        return;
    }

    NameFormationBlocks(blocks, formation);                                 // FUN_06ef4cf0
    SetLeaderGuideTargets(system, plan, &blocks->front());                  // FUN_06f63cc0
    CContentNpcShipParams& leader = blocks->front();
    // The encounter path always gives the leader an CGuideDesc (BuildFormationBlocks).
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader.m_GuideDesc.pointer);
    if (desc != nullptr)
    {
        CopyPlanToGuideDesc(plan, desc);
        if (desc->m_Type == GUIDE_TYPE_TRADE)
        {
            // A trade guide -- the leader's cargo pick, one unit fitted to each freighter /
            // transport of the formation BEHIND the leader. GenerateCargo has already appended
            // the leader's own fitted load to Leader.Cargo (+0x80), so retail starts the loop
            // at the SECOND node (06ef5028). Starting at begin() would give the leader a second
            // CargoDesc, which Server SpaceObj_BuildTransportLoadout (06d5f990) turns into a
            // second pod + stack per cargo hardpoint, and later an FLServer crash in
            // CECargo::GetEquipDesc (stacks pointing at freed pods).
            std::vector<CargoPick> cargo;
            GenerateCargo(system, &leader, &cargo);                         // FUN_06f36050
            if (!cargo.empty())
            {
                std::list<CContentNpcShipParams>::iterator block = blocks->begin();
                for (++block; block != blocks->end(); ++block)
                {
                    if (!ContainsID(&block->m_ClassIDs, CreateID("class_freighter")) &&
                        !ContainsID(&block->m_ClassIDs, CreateID("class_transport")))
                        continue;
                    cargo.front().count = 1;
                    FitCargoToHold(block->m_ShipArchID, &cargo);             // FUN_06f35bf0
                    for (std::vector<CargoPick>::const_iterator pick = cargo.begin(); pick != cargo.end(); ++pick)
                    {
                        pub::SpaceObj::CargoDesc const entry = {pick->goodID, pick->count};
                        block->m_Cargo.insert(block->m_Cargo.end(), 1, entry); // FUN_06f96770
                    }
                }
            }
        }
    }

    // The leader's placement (+0x90 orientation, +0xb4 position).
    Transform placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.rotation.e[row][column] = leader.m_Orientation.e[row][column];
    }
    placement.translation = leader.m_Position;

    // formation_by_class through the faction's formations, else formation.
    IDString formationID;
    formationID.Clear();
    if (!formation->m_FormationByClass.IsEmpty())
        GetFactionProps(&formation->m_Faction)->GetFormation(&formation->m_FormationByClass.m_ID,
                                                           &formationID.m_ID);   // FUN_06f50650 / FUN_06f4f3d0
    else if (!formation->m_Formation.IsEmpty())
        formationID.m_ID = formation->m_Formation.m_ID;
    if (!formationID.IsEmpty() && blocks->size() > 1)
        PlaceFormationBlocks(blocks, FindFormation(&formationID.m_ID), &placement);   // FUN_06f66c80

    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
        SpacePopClampBlockAttitudes(request->playerShip, &*block);          // FUN_06f5a5d0
}

// FUN_06ef4780.
void EncounterParameters::BuildFormationBlocks(EncounterFormation const* formation,
                                               std::list<CContentNpcShipParams>* blocks,
                                               SystemZone* zone, unsigned int controllerID)
{
    int lineIndex = 0;
    for (std::vector<EncounterShip>::const_iterator line = formation->m_Ships.begin();
         line != formation->m_Ships.end(); ++line, ++lineIndex)
    {
        // A fresh block with a new guide description (held once).
        CContentNpcShipParams params;                                       // FUN_06f33500
        params.m_ControllerID = controllerID;
        CGuideDesc* desc = new CGuideDesc();                                // FUN_06f061b0
        params.m_GuideDesc = desc;
        NpcShipArch* arch = line->arch;
        params.m_Level = arch->m_Level;
        if (lineIndex == 0)
        {
            // The leader's guide wanders in the zone with the behavior.
            desc->m_WanderZone = &zone->m_ZoneID;
            desc->m_Type = formation->m_Behavior;
        }
        else if (params.m_GuideDesc != nullptr)
        {
            params.m_GuideDesc->Release();
            params.m_GuideDesc = nullptr;
        }
        // The doubled lifetime is computed in x87 precision before the float store.
        params.m_Longevity = (float)formation->m_Longevity;
        params.m_InitialLifeTime = (float)((double)formation->m_Longevity * 2.0);

        int const count = rand() * (line->maxCount - line->minCount + 1) / 0x8000 + line->minCount;
        for (int shipIndex = 0; shipIndex < count; ++shipIndex)
        {
            ApplyNpcShipArch(&params, arch, nullptr,
                             line->pilotJob.IsEmpty() ? nullptr : &line->pilotJob);   // FUN_06f348f0
            if (shipIndex > 0 && params.m_GuideDesc != nullptr)
            {
                params.m_GuideDesc->Release();
                params.m_GuideDesc = nullptr;
            }
            // make_class ids join the block's classes uniquely.
            for (std::vector<unsigned int>::const_iterator classObject = line->makeClasses.begin();
                 classObject != line->makeClasses.end(); ++classObject)
            {
                if (!ContainsID(&params.m_ClassIDs, *classObject))
                    params.m_ClassIDs.insert(params.m_ClassIDs.end(), *classObject);  // FUN_06eae440
            }
            blocks->push_back(params);                                      // FUN_06ef6b80 + FUN_06ef7bd0
        }
    }
}

// FUN_06ef4cf0.
void __cdecl NameFormationBlocks(std::list<CContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation)
{
    // The leader's guide type and the block count; the guide is not null-tested.
    NpcNameRequest request(blocks->front().m_GuideDesc->m_Type, (int)blocks->size(),
                            0, 0, 0);                                        // FUN_06f31670
    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
    {
        request.rankLevel = block->m_Level;                                   // +0x500
        request.shipArchID = block->m_ShipArchID;                             // +0x74
        NpcNameParams name;
        PickNpcNameGender(formation->m_Faction, &name);                       // FUN_06f319b0
        if (BuildNpcName(formation->m_Faction, &request, &name, true))        // FUN_06f319d0
        {
            ApplyNpcShipFaction(formation->m_Faction, name.gender, &*block);  // FUN_06f34a80
            if (block->m_ReputationHandle != nullptr)
            {
                block->m_ReputationHandle->Release();
                block->m_ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->m_ReputationHandle);       // FUN_06f31910
        }
        // The leader's name fixes the designation of the others.
        if (block == blocks->begin())
        {
            GetFirstNameValue(&name.first, &name.second, &request.desig);   // FUN_06f32350
            GetFirstNameLastValue(&name.first, &name.second, &request.desigNumber);   // FUN_06f323c0
        }
        ++request.escortNumber;
    }
}
