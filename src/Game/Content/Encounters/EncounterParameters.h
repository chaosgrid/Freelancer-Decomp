// The encounter parameters of a system: the files named by the [EncounterParameters] sections
// of the system ini, and the copies of them that the zone "encounter = id, level, chance" key
// keeps.
//
// The spawner that builds a formation from these parameters is
// EncounterParameters::SpawnFormation (EncounterParameters.cpp).
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/WeightedVector.h"

#include <list>
#include <vector>

class INIReader;
struct CContentNpcShipParams;   // ContentNpcShip.h
struct DensityRestriction;     // ZonePopulation.h (zone "density_restriction")
struct CGuideDesc;              // Guides.h
struct NpcShipArch;            // NpcArchetypes.h
struct SpaceObjPlacement;      // ContentSpaceObj.h (orientation + position)
struct SpawnPlan;              // Guides.h (the spawn placement plan)
struct SpawnRequest;           // SpacePop.h (the SpacePop population request)
struct SystemZone;             // SystemZoneEnumerator.h

// One formation reference of a permutation: [Creation] "permutation = 1 + 2* 3" gives
// {1, false}, {2, true}, {3, false}.
struct EncounterPermutationEntry
{
    int FormationIndex;         // ParseNumber, truncated
    bool Star;                 // a '*' followed the number
};

// One weighted [Creation] permutation of EncounterParameters.
struct EncounterPermutation
{
    std::vector<EncounterPermutationEntry> Entries;
    float Weight;                                      // (float) value 1
};

// One ship line of an [EncounterFormation].
struct EncounterShip
{
    // ship_by_class value 2, then the difficulty tags "diff%d" (ApplyDifficulty); each id
    // once (linear find before the insert).
    std::vector<unsigned int> ShipClasses;
    IDString NpcArch;                  // ship_by_npc_arch value 2
    // Null in both loaders; Spawn resolves the line's arch here -- NpcArch in
    // g_NpcShipArchs, else a pick for the formation's faction -- and BuildFormationBlocks
    // builds the blocks from it.
    NpcShipArch* Arch;
    IDString PilotJob;                 // pilot_job (last ship line)
    int MinCount;                       // value 0 (1 by default)
    int MaxCount;                       // value 1 (1 by default)
    std::vector<unsigned int> MakeClasses;   // make_class (last ship line), unique
    int DifficultyOffset;               // ship_by_class value 3 (0 by default)

    EncounterShip();
};

// EncounterFormation::Arrival indices, named after the "arrival" keys of ParseArrival.
// ARRIVAL_UNNAMED_2 has no key of its own ("all" sets it); PlaceAtDock reads only
// ARRIVAL_OBJECT_DOCKING_RING..ARRIVAL_OBJECT_CAPITAL.
enum ArrivalMethod
{
    ARRIVAL_TRADELANE = 1,             // "tradelane"
    ARRIVAL_UNNAMED_2 = 2,
    ARRIVAL_OBJECT_DOCKING_RING = 3,   // "object_docking_ring" (and "object_all")
    ARRIVAL_OBJECT_JUMP_GATE = 4,      // "object_jump_gate" (and "object_all")
    ARRIVAL_OBJECT_STATION = 5,        // "object_station" (and "object_all")
    ARRIVAL_OBJECT_CAPITAL = 6,        // "object_capital" (and "object_all")
    ARRIVAL_CRUISE = 7,                // "cruise"
    ARRIVAL_BUZZ = 8,                  // "buzz"
};

// EncounterFormation::RerollFrequency, the "reroll_frequency" keywords.
enum EncounterReroll
{
    ENCOUNTER_REROLL_ONCE = 0,    // "once": the first refresh only
    ENCOUNTER_REROLL_SYNCH = 1,   // "synch": with the parameters' reroll interval
    ENCOUNTER_REROLL_EVERY = 2    // "every": on every refresh (default)
};

// EncounterFormation::FeelingMask, the "feeling_to_formation" keywords. The friendly / hostile
// bits are the feelings GetFactionFeelingMask returns; "same" is no feeling: PickFaction
// matches the very faction.
enum EncounterFeeling
{
    ENCOUNTER_FEELING_FRIENDLY = 1,   // "friendly"
    ENCOUNTER_FEELING_HOSTILE = 4,    // "hostile"
    ENCOUNTER_FEELING_ANY = 7,        // "any" (default)
    ENCOUNTER_FEELING_SAME = 8        // "same"
};

// One [EncounterFormation] section of an encounter parameters file.
struct EncounterFormation
{
    // 1 once feeling_to_formation was read; while it is 0 the four feeling_* /
    // explicit_group keys go to ParseFeeling.
    int FeelingToFormation;
    int RerollFrequency;                // EncounterReroll (default ENCOUNTER_REROLL_EVERY)
    unsigned int FeelingMask;           // EncounterFeeling (default ENCOUNTER_FEELING_ANY)
    // The original has an int here that the constructor sets to -1; nothing reads it.
    int FeelingValue;                   // feeling_to_formation value 1 (-1 default)
    // The faction choices of the formation (BuildFormationFactions builds them, PickFaction
    // picks from them).
    WeightedVector<unsigned int> Factions;
    unsigned int Faction;               // the faction picked by PickFaction (NO_AFFILIATION)
    std::vector<EncounterShip> Ships;  // ship_by_class / ship_by_npc_arch
    IDString Formation;                // "formation" (set only while both are empty)
    IDString FormationByClass;         // "formation_by_class" (same rule)
    int Behavior;                       // "behavior" -> ParseGuideBehavior (0)
    // Arrival flags indexed by ArrivalMethod, always 9 bytes (1 by default; "arrival"
    // clears them first); [0] is never written.
    std::vector<unsigned char> Arrival;
    double ZoneCreationDistance;        // (double) value 0 (1500.0)
    // The space object ids created for this formation; Refresh drops the ones the system
    // no longer knows.
    std::vector<unsigned int> CreatedObjects;
    int TimesToCreate;                  // -1 = "infinite"
    bool AllowSimultaneousCreation;    // yes/true 1, no/false 0 (1)
    int TimesCreated;                     // 0; Refresh zeroes it on a reroll
    int Longevity;                      // value 0 (24)

    explicit EncounterFormation(INIReader* reader);

    // The section's values; true when it has a ship line.
    bool ParseSection(INIReader* reader);
    // group_reroll_frequency / feeling_to_formation.
    void ParseFeeling(INIReader* reader);
    // "arrival = all, -tradelane, ...".
    void ParseArrival(INIReader* reader);
};

// One encounter parameters file of a system. The CSystemInfo loader owns one per
// [EncounterParameters] section while the zones are read; the zone "encounter" key copies
// it into the zone's list.
struct EncounterParameters
{
private:
    IDString m_Nickname;                 // the [EncounterParameters] nickname id
    unsigned int m_SystemID;
    unsigned int m_ZoneID;                // 0; the zone "encounter" key writes it
    float m_RerollInterval;               // (float) value 2 of a "permutation" line (0)
    float m_LastRerollTime;               // -1.0f until Refresh runs
    int m_Difficulty;                     // -1 until ApplyDifficulty
    std::vector<EncounterPermutation> m_Permutations;   // [Creation] "permutation"
    // The permutation picked by Refresh (read by Spawn). The constructor sets it to the
    // (null) end of the empty m_Permutations; the copy constructor and
    // CSystemInfo::GetEncounterParameters copy the pointer as is, as the original does, so a
    // copy points into the source's list until its own Refresh picks again.
    EncounterPermutation* m_CurrentPermutation;
    std::vector<EncounterFormation> m_Formations;
public:
    // Faction weights; filled from the zone's "faction = name, weight" lines that
    // follow its "encounter" line (ZonePopulation::ParseValue).
    WeightedVector<unsigned int> Factions;

private:
    // CSystemInfo::GetEncounterParameters copies a loaded record into another field by field.
    friend class CSystemInfo;

public:
    void SetZoneID(unsigned int value) { m_ZoneID = value; }
    std::vector<EncounterFormation> const& GetFormations() const { return m_Formations; }

    // The zone key's local. The original leaves m_SystemID..m_Difficulty and
    // m_CurrentPermutation unset; here they start at zero. CSystemInfo::GetEncounterParameters
    // overwrites every field before use.
    EncounterParameters();
    // Defaults, then Load(reader).
    EncounterParameters(INIReader* reader, unsigned int const* id, unsigned int const* inSystemID);

    // [EncounterFormation] / [Creation] sections; a missing
    // permutation list becomes one permutation of every formation (weight 1). True when
    // the first formation has a ship line.
    bool Load(INIReader* reader);
    // The [Creation] section.
    void ParseCreation(INIReader* reader);
    // The first call sets m_Difficulty and adds "diff<n>" to every ship line with ship
    // classes (n = m_Difficulty + its DifficultyOffset, at least 1).
    void ApplyDifficulty(int level);

    // Drops the formations' dead objects, re-picks the factions of the formations whose
    // reroll_frequency asks for it, re-picks m_CurrentPermutation when the reroll interval
    // has passed; m_LastRerollTime = time. False when a faction pick fails.
    // Callers: ZonePopulation::Validate (time 0) and the zone spawn path.
    bool Refresh(float time);
    // formation->Factions = the pairs of Factions whose faction may fly every ship line of
    // the formation (GetShipLineFactions / GetNpcArchFactions). True when any remain.
    bool BuildFormationFactions(EncounterFormation* formation);
    // formation->Faction = a weighted pick from formation->Factions;
    // with feeling_to_formation only among the factions whose feeling towards the faction
    // of formation FeelingValue matches FeelingMask ("same": that very faction).
    bool PickFaction(EncounterFormation* formation);

    // Callers ZonePopulation::Populate / PopulateUpTo. Walks
    // m_CurrentPermutation and spawns the formations whose '*' flag equals *starred and that
    // the player's relation, the zone's battle size / relief time, simultaneous creation,
    // times_to_create, the faction, the ship archs and (unstarred) the density restrictions
    // allow. Returns the block count of the last formation spawned; unstarred, the first
    // spawn returns at once.
    int Spawn(SpawnRequest const* request, bool const* starred,
              std::list<DensityRestriction> const* restrictions);
    // Every restriction whose class occurs in the formation (ship
    // classes, make_class or the line's arch classes) must still have room: the NPC ships of
    // that class within the density radius / cone of placement plus the formation's count of
    // it may not exceed MaxCount.
    bool CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                  std::list<DensityRestriction> const* restrictions,
                                  EncounterFormation const* formation);
    // The blocks of one formation, placed (PlaceSpawnFormation), named, the
    // leader's guide given the plan and, for a trade guide, cargo for the freighters /
    // transports; then laid out in its formation and clamped against SpacePop. blocks is
    // emptied when PlaceSpawnFormation finds no placement.
    void SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                        EncounterFormation* formation,
                        std::list<CContentNpcShipParams>* blocks);
    // Does not read this; caller SpawnFormation. One parameter block per ship of every ship
    // line of formation (count = MinCount..MaxCount by rand), appended to blocks. The first
    // ship of the first line carries a guide description of the formation's behavior with
    // zone as its wander zone; Longevity goes to Longevity and, doubled, to InitialLifeTime.
    void BuildFormationBlocks(EncounterFormation const* formation,
                              std::list<CContentNpcShipParams>* blocks, SystemZone* zone,
                              unsigned int controllerID);
};
// Caller SpawnFormation: every block gets a name and reputation from the formation's
// faction; the first block's name fixes the formation designation for the others.
void __cdecl NameFormationBlocks(std::list<CContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation);

// ZonePopulation::Encounters element: the parameters copied by the zone's "encounter" key,
// with its chance.
struct ZoneEncounter : public EncounterParameters
{
    float Chance;                       // "encounter" value 2

    // The base copy constructor, then the chance.
    ZoneEncounter(EncounterParameters const& parameters, float inChance)
        : EncounterParameters(parameters)
        , Chance(inChance)
    {
    }
};
