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
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"            // Transform
#include "Port/BitCast.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// The ship locals of FUN_06ef5ca0 (inlined twice).
EncounterShip::EncounterShip()
    : Arch(nullptr)
    , MinCount(1)
    , MaxCount(1)
    , DifficultyOffset(0)
{
    NpcArch.Clear();
    PilotJob.Clear();
}

// FUN_06ef5b50.
EncounterFormation::EncounterFormation(INIReader* reader)
    : FeelingToFormation(0)
    , RerollFrequency(ENCOUNTER_REROLL_EVERY)
    , FeelingMask(ENCOUNTER_FEELING_ANY)
    , Field_0x0c(-1)
    , FeelingValue(-1)
    , Faction(0xffffffff)
    , Behavior(0)
    , ZoneCreationDistance(1500.0)                  // 0x4097700000000000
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

// FUN_06ef5ca0.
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
            Ships.insert(Ships.end(), 1, ship);                             // FUN_06ef6d60
        }
        else if (reader->IsValue("ship_by_npc_arch"))
        {
            EncounterShip ship;
            ship.MinCount = reader->GetValueInt(0);
            ship.MaxCount = reader->GetValueInt(1);
            ship.NpcArch.ID = CreateID(reader->GetValueString(2));
            Ships.insert(Ships.end(), 1, ship);                             // FUN_06ef6d60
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
            Behavior = ParseGuideBehavior(reader->GetValueString());       // FUN_06f07a80
        }
        else if (reader->IsValue("arrival"))
        {
            ParseArrival(reader);                                           // FUN_06ef6360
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
                ParseFeeling(reader);                                       // FUN_06ef3cf0
        }
    }

    return !Ships.empty();
}

// FUN_06ef3cf0. Its only caller passes the four feeling_* /
// explicit_group keys, so the group_reroll_frequency branch is unreachable there; every
// call first resets feelingValue.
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

// FUN_06ef6360.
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
    m_Nickname.ID = *id;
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
    bool const hasShips = !m_Formations[0].Ships.empty();

    // No permutation -> one permutation {0, 1, ..., n-1}, weight 1.0. EH map 06fc0dd4:
    // state 4 is the local entry list, state 5 the permutation copied from it.
    if (m_Permutations.empty())
    {
        std::vector<EncounterPermutationEntry> entries;
        for (unsigned int index = 0; index < m_Formations.size(); ++index)
        {
            EncounterPermutationEntry entry;
            entry.FormationIndex = static_cast<int>(index);
            entry.Star = false;
            entries.insert(entries.end(), 1, entry);                        // FUN_06f96770
        }
        EncounterPermutation permutation;
        permutation.Entries = entries;                                      // FUN_06ed2700
        permutation.Weight = 1.0f;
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
        entry.FormationIndex = (int)ParseNumber(text + position);   // ftol
        entry.Star = false;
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
        permutation.Entries = entries;                                      // FUN_06ed2700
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
        for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
             ship != formation->Ships.end(); ++ship)
        {
            if (ship->ShipClasses.empty())
                continue;
            // TString<10> sprintf (FUN_06ef66e0: vsprintf into a local, at most 9 chars kept).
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

// FUN_06ef4180.
bool EncounterParameters::BuildFormationFactions(EncounterFormation* formation)
{
    formation->Factions.Items.clear();

    std::vector<unsigned int> classFactions;
    std::vector<unsigned int> archFactions;
    std::vector<unsigned int> allowed;
    std::vector<unsigned int> npcArchs;
    bool haveClassFactions = false;
    bool haveNpcArch = false;

    // Ship lines with an npc_arch are collected; the others narrow ClassFactions to the
    // factions that fit every such line.
    for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
         ship != formation->Ships.end(); ++ship)
    {
        if (ship->NpcArch.ID != 0)
        {
            npcArchs.insert(npcArchs.end(), ship->NpcArch.ID);              // FUN_06eae440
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
    size_t reserve = m_Factions.Items.size();
    if (!m_Factions.Items.empty() && allowed.size() < m_Factions.Items.size())
        reserve = allowed.size();
    formation->Factions.Items.reserve(reserve);
    // FUN_06ef75a0 over a by-value copy of Factions: every pair whose faction is allowed,
    // in order.
    WeightedVector<unsigned int> const copy(m_Factions);
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = copy.Items.begin();
         it != copy.Items.end(); ++it)
    {
        for (std::vector<unsigned int>::iterator faction = allowed.begin(); faction != allowed.end(); ++faction)
        {
            if (*faction == it->first)
            {
                formation->Factions.Items.insert(formation->Factions.Items.end(), 1, *it);  // FUN_06f96770
                break;
            }
        }
    }
    return !formation->Factions.Items.empty();
}

// FUN_06ef44b0. Both picks are weighted_vector::Pick inlined (sum; 0 -> none;
// rand() * 2^-15 * sum; first running total >= it).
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

    // The faction picked for formation feelingValue (index read unchecked). EH map
    // 06fc0eac: the output list is state 0, the by-value copy of the choices state 1; the
    // copy dies right after the filter.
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
                match = (mask & GetFactionFeelingMask(it->first, otherFaction)) != 0;   // FUN_06f350f0
            if (match)
                matching.Items.insert(matching.Items.end(), *it);           // FUN_06ef6bb0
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
        std::vector<unsigned int>::iterator object = formation->CreatedObjects.begin();
        while (object != formation->CreatedObjects.end())
        {
            if (system->FindShip(*object) == nullptr)                       // FUN_06f73930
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
            // 2^-15 = DAT_06fb4448.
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
    // FUN_06ef4eb0: 0xe dwords of the plan into the guide description's +0x10..+0x47 block.
    void CopyPlanToGuideDesc(SpawnPlan const* plan, CGuideDesc* desc)
    {
        desc->Plan = *plan;
    }
} // namespace

// FUN_06ef54e0.
int EncounterParameters::Spawn(SpawnRequest const* request, bool const* starred,
                                std::list<DensityRestriction> const* restrictions)
{
    int result = 0;
    // m_CurrentPermutation is dereferenced as is (Refresh leaves it at the end of the list
    // only when every weight is 0).
    std::vector<EncounterPermutationEntry> const& entries = m_CurrentPermutation->Entries;
    for (std::vector<EncounterPermutationEntry>::const_iterator entry = entries.begin();
         entry != entries.end(); ++entry)
    {
        EncounterFormation* formation = &m_Formations[entry->FormationIndex];
        CContentPlayerShip* playerShip = request->PlayerShip;

        int const playerRep = playerShip->GetReputationHandle()->GetReputation();  // FUN_06f33f80
        float standing;
        pub::Reputation::GetReputation(playerRep, formation->Faction, standing);
        // In single player a hostile faction (<= -0.6f, DAT_06fb7830) needs the hostile
        // clamp flag.
        if (pub::SinglePlayer() && standing <= -0.6f && SpacePopGetHostileClamp() == 0)
            continue;
        // The player's flags refuse hostile factions or the others
        // (both tests are skipped for a NaN standing).
        unsigned int const shipID = playerShip->GetSpaceObjID();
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
                (unsigned int)zone->Population.GetMaxBattleSize())  // unsigned compare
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
                if (elapsedStored < zone->Population.GetReliefTime())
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
            formation->Faction != 0xffffffff && !formation->Ships.empty())
        {
            // Every ship line needs an arch -- its npc arch, else a pick for the faction
            // (FUN_06f35890 with level -1).
            bool archs = true;
            for (std::vector<EncounterShip>::iterator ship = formation->Ships.begin();
                 ship != formation->Ships.end(); ++ship)
            {
                if (ship->NpcArch.ID == 0)
                    ship->Arch = PickFactionShipLineArch(formation->Faction, &*ship, -1);
                else
                    ship->Arch = FindNpcShipArch(&ship->NpcArch.ID, &g_NpcShipArchs);   // FUN_06f32480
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
            SpawnFormation(request, &plan, formation, &blocks);             // FUN_06ef4eb0
            if (!blocks.empty())
            {
                CSystemInfo* system = FindSystemInfo(&m_SystemID);
                system->FindZone(m_ZoneID);                                   // result unused
                if (plan.Kind == SPAWN_PLAN_DOCK)
                {
                    system->CreateNpcShips(&blocks, plan.DockTarget, &ships);   // FUN_06f73810
                }
                else
                {
                    system->CreateNpcShips(&blocks, 0, &ships);
                    if (request->Arrival)
                    {
                        // The dock hail handler keeps quiet about each new ship for 30 s.
                        int const handlerType = GCS_HANDLER_DOCK_HAIL;
                        void* const anyPhantom = nullptr;                   // DAT_06fb7834
                        CGcsDockHailHandler* handler =
                            static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType));   // FUN_06ee93f0
                        for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                        {
                            unsigned int const newShipID = (*it)->GetSpaceObjID();
                            handler->SuppressHail(&newShipID, &anyPhantom, 0x1e);   // FUN_06ee9b70
                        }
                    }
                }
                // Each ship remembers the encounter (+0x5ac).
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                    (*it)->SetEncounterParamsID(m_Nickname.ID);
                for (std::list<CContentNpcShip*>::iterator it = ships.begin(); it != ships.end(); ++it)
                {
                    unsigned int const newShipID = (*it)->GetSpaceObjID();
                    formation->CreatedObjects.insert(formation->CreatedObjects.end(), 1, newShipID);   // FUN_06f937c0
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
                                           &type);                           // FUN_06f67440
        if (count >= 1 && nearValue + count > restriction->MaxCount)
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
    BuildFormationBlocks(formation, blocks, zone, request->ControllerID);   // FUN_06ef4780
    // Arrivals in single player: the first block's +0x108 = 76.0f.
    if (pub::SinglePlayer() && request->Arrival && !blocks->empty())
        blocks->front().InitialLifeTime = 76.0f;

    // TU53 places the blocks and fills the plan.
    bool const placed = PlaceSpawnFormation(request, system, zone,
                                             &formation->ZoneCreationDistance, formation->Arrival,
                                             plan, &formation->Faction, blocks);    // FUN_06f65f10
    if (!placed)
    {
        blocks->clear();
        return;
    }

    NameFormationBlocks(blocks, formation);                                 // FUN_06ef4cf0
    SetLeaderGuideTargets(system, plan, &blocks->front());                  // FUN_06f63cc0
    CContentNpcShipParams& leader = blocks->front();
    // The encounter path always gives the leader an CGuideDesc (BuildFormationBlocks).
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader.GuideDesc.Pointer);
    if (desc != nullptr)
    {
        CopyPlanToGuideDesc(plan, desc);
        if (desc->Type == GUIDE_TYPE_TRADE)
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
                    if (!Contains(block->ClassIDs, CreateID("class_freighter")) &&
                        !Contains(block->ClassIDs, CreateID("class_transport")))
                        continue;
                    cargo.front().Count = 1;
                    FitCargoToHold(block->ShipArchID, &cargo);             // FUN_06f35bf0
                    for (std::vector<CargoPick>::const_iterator pick = cargo.begin(); pick != cargo.end(); ++pick)
                    {
                        pub::SpaceObj::CargoDesc const entry = {pick->GoodID, pick->Count};
                        block->Cargo.insert(block->Cargo.end(), 1, entry); // FUN_06f96770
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
            placement.rotation.e[row][column] = leader.Orientation.e[row][column];
    }
    placement.translation = leader.Position;

    // formation_by_class through the faction's formations, else formation.
    IDString formationID;
    formationID.Clear();
    if (!formation->FormationByClass.IsEmpty())
        GetFactionProps(&formation->Faction)->GetFormation(&formation->FormationByClass.ID,
                                                           &formationID.ID);   // FUN_06f50650 / FUN_06f4f3d0
    else if (!formation->Formation.IsEmpty())
        formationID.ID = formation->Formation.ID;
    if (!formationID.IsEmpty() && blocks->size() > 1)
        PlaceFormationBlocks(blocks, FindFormation(&formationID.ID), &placement);   // FUN_06f66c80

    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
        SpacePopClampBlockAttitudes(request->PlayerShip, &*block);          // FUN_06f5a5d0
}

// FUN_06ef4780.
void EncounterParameters::BuildFormationBlocks(EncounterFormation const* formation,
                                               std::list<CContentNpcShipParams>* blocks,
                                               SystemZone* zone, unsigned int controllerID)
{
    int lineIndex = 0;
    for (std::vector<EncounterShip>::const_iterator line = formation->Ships.begin();
         line != formation->Ships.end(); ++line, ++lineIndex)
    {
        // A fresh block with a new guide description (held once).
        CContentNpcShipParams params;                                       // FUN_06f33500
        params.ControllerID = controllerID;
        CGuideDesc* desc = new CGuideDesc();                                // FUN_06f061b0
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
                             line->PilotJob.IsEmpty() ? nullptr : &line->PilotJob);   // FUN_06f348f0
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
                    params.ClassIDs.insert(params.ClassIDs.end(), *classObject);  // FUN_06eae440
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
    NpcNameRequest request(blocks->front().GuideDesc->Type, (int)blocks->size(),
                            0, 0, 0);                                        // FUN_06f31670
    for (std::list<CContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
    {
        request.RankLevel = block->Level;                                   // +0x500
        request.ShipArchID = block->ShipArchID;                             // +0x74
        NpcNameParams name;
        PickNpcNameGender(formation->Faction, &name);                       // FUN_06f319b0
        if (BuildNpcName(formation->Faction, &request, &name, true))        // FUN_06f319d0
        {
            ApplyNpcShipFaction(formation->Faction, name.Gender, &*block);  // FUN_06f34a80
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->ReputationHandle);       // FUN_06f31910
        }
        // The leader's name fixes the designation of the others.
        if (block == blocks->begin())
        {
            GetFirstNameValue(&name.First, &name.Second, &request.Desig);   // FUN_06f32350
            GetFirstNameLastValue(&name.First, &name.Second, &request.DesigNumber);   // FUN_06f323c0
        }
        ++request.EscortNumber;
    }
}
