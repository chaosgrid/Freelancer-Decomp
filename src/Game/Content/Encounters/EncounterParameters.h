// The encounter parameters of a system: the files named by the [EncounterParameters] sections
// of the system ini, and the copies of them that the zone "encounter = id, level, chance" key
// keeps.
//
// The spawner that builds a formation from these parameters is
// EncounterParameters::SpawnFormation (EncounterParameters.cpp).
//
// Retail: Content.dll, TU29 (06ef3630-06ef8d40); the zone copies are TU30.

#pragma once

#include "Common/FLIDMaker.h"                  // ID_String
#include "Common/WeightedVector.h"     // weighted_vector<unsigned int>

#include <list>
#include <vector>

class INIReader;
struct CContentNpcShipParams;   // ContentNpcShip.h (TU43)
struct DensityRestriction;     // ZonePopulation.h (TU30 zone "density_restriction")
struct CGuideDesc;              // Guides.h (TU37)
struct NpcShipArch;            // NpcArchetypes.h (TU42)
struct SpaceObjPlacement;      // ContentSpaceObj.h (orientation + position)
struct SpawnPlan;              // Guides.h (CGuideDesc's +0x10 block; the spawn placement plan)
struct SpawnRequest;           // SpacePop.h (the SpacePop population request)
struct SystemZone;             // SystemZoneEnumerator.h (TU64)

// One formation reference of a permutation, retail 8 bytes: [Creation] "permutation =
// 1 + 2* 3" gives {1, false}, {2, true}, {3, false}.
struct EncounterPermutationEntry
{
    int formationIndex;         // +0x00 ParseNumber + ftol
    bool star;                 // +0x04 a '*' followed the number
};

// EncounterParameters +0x18 element, retail 0x14 bytes (allocator byte, 8-byte vector,
// weight); copy FUN_06efa740, dtor = the vector.
struct EncounterPermutation
{
    std::vector<EncounterPermutationEntry> entries;   // +0x04
    float weight;                                      // +0x10 (float) value 1
};

// One ship line of an [EncounterFormation], retail 0x38 bytes (dtor FUN_06ef6330: the
// vectors at +0x24 and +0x00).
struct EncounterShip
{
    // +0x00 ship_by_class value 2, then the difficulty tags "diff%d" (FUN_06ef39a0); each id
    // once (linear find before the insert).
    std::vector<unsigned int> shipClasses;
    IDString npcArch;                  // +0x10 ship_by_npc_arch value 2
    // +0x14: 0 in both loaders; the spawn (FUN_06ef54e0) resolves the line's arch
    // here -- npcArch in g_NpcShipArchs, else a pick for the formation's faction -- and
    // FUN_06ef4780 builds the blocks from it.
    NpcShipArch* arch;
    IDString pilotJob;                 // +0x18 pilot_job (last ship line)
    int minCount;                       // +0x1c value 0 (1 by default)
    int maxCount;                       // +0x20 value 1 (1 by default)
    std::vector<unsigned int> makeClasses;   // +0x24 make_class (last ship line), unique
    int difficultyOffset;               // +0x34 ship_by_class value 3 (0 by default)

    EncounterShip();
};

// EncounterFormation::Arrival indices, named after the "arrival" keys of ParseArrival.
// Index 2 has no key of its own ("all" sets it; PlaceAtDock reads only 3..6).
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

// EncounterFormation::m_RerollFrequency, the "reroll_frequency" keywords.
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

// EncounterParameters +0x2c element: one [EncounterFormation] section, retail 0x80 bytes.
// Ctor FUN_06ef5b50 (defaults + ParseSection), dtor FUN_06ef3e30, copy FUN_06efa7c0 (all
// member-wise).
struct EncounterFormation
{
    // +0x00: 1 once feeling_to_formation was read (FUN_06ef3cf0); while it is 0 the four
    // feeling_* / explicit_group keys go to FUN_06ef3cf0.
    int m_FeelingToFormation;
    int m_RerollFrequency;                // +0x04 once 0, synch 1, every 2 (default 2)
    unsigned int m_FeelingMask;           // +0x08 friendly 1, hostile 4, same 8, any 7 (default 7)
    int Field_0x0c;                     // +0x0c -1 from the ctor FUN_06ef5b50, then only copied;
                                        // no retail function of this TU (06ef3830-06ef7bd0) reads it
    int m_FeelingValue;                   // +0x10 feeling_to_formation value 1 (-1 default)
    // +0x14: the faction choices of the formation (FUN_06ef4180 builds them, FUN_06ef44b0
    // picks from them).
    WeightedVector<unsigned int> m_Factions;
    unsigned int m_Faction;               // +0x24 the faction picked by FUN_06ef44b0 (-1)
    std::vector<EncounterShip> m_Ships;  // +0x28 ship_by_class / ship_by_npc_arch
    IDString m_Formation;                // +0x38 "formation" (set only while both are empty)
    IDString m_FormationByClass;         // +0x3c "formation_by_class" (same rule)
    int m_Behavior;                       // +0x40 "behavior" -> ParseGuideBehavior (0)
    // +0x44: arrival flags indexed by ArrivalMethod, always 9 bytes (1 by default; "arrival"
    // clears them first); [0] is never written.
    std::vector<unsigned char> m_Arrival;
    double m_ZoneCreationDistance;        // +0x58 (double) value 0 (1500.0)
    // +0x60: the space object ids created for this formation; FUN_06ef52d0 drops the ones
    // m_SystemInfo no longer knows (FUN_06f73930).
    std::vector<unsigned int> m_CreatedObjects;
    int m_TimesToCreate;                  // +0x70 -1 = "infinite"
    bool m_AllowSimultaneousCreation;    // +0x74 yes/true 1, no/false 0 (1)
    int m_TimesCreated;                     // +0x78 0; FUN_06ef52d0 zeroes it on a reroll
    int m_Longevity;                      // +0x7c value 0 (24)

    // FUN_06ef5b50 (RET 4).
    explicit EncounterFormation(INIReader* reader);

    // FUN_06ef5ca0 (RET 4): the section's values; true when it has a ship line.
    bool ParseSection(INIReader* reader);
    // FUN_06ef3cf0 (RET 4): group_reroll_frequency / feeling_to_formation.
    void ParseFeeling(INIReader* reader);
    // FUN_06ef6360 (RET 4): "arrival = all, -tradelane, ...".
    void ParseArrival(INIReader* reader);
};

// The EncounterParameters object, retail 0x4c bytes. The m_SystemInfo loader owns one per
// [EncounterParameters] section while the zones are read (m_SystemInfo +0x120); the zone
// "encounter" key copies it (FUN_06f78ef0) into the zone's list.
// Dtor FUN_06ef93c0 and copy ctor FUN_06ef9e50 are member-wise.
struct EncounterParameters
{
private:
    IDString m_Nickname;                 // +0x00 the [EncounterParameters] nickname id
    unsigned int m_SystemID;              // +0x04
    unsigned int m_ZoneID;                // +0x08 0; the zone "encounter" key writes it
    float m_RerollInterval;               // +0x0c (float) value 2 of a "permutation" line (0)
    float m_LastRerollTime;               // +0x10 -1.0f until FUN_06ef52d0 runs
    int m_Difficulty;                     // +0x14 -1 until FUN_06ef39a0
    std::vector<EncounterPermutation> m_Permutations;   // +0x18 [Creation] "permutation"
    // +0x28: the permutation picked by FUN_06ef52d0 (read by FUN_06ef54e0). The ctor sets
    // it to the (null) end of the empty +0x18; the copy ctor copies the pointer as is.
    EncounterPermutation* m_CurrentPermutation;
    std::vector<EncounterFormation> m_Formations;       // +0x2c [EncounterFormation]
    // +0x3c: faction weights; filled from the zone's "faction = name, weight" lines that
    // follow its "encounter" line (TU30 ZonePopulation::ParseValue).
    WeightedVector<unsigned int> m_Factions;

    // CSystemInfo::GetEncounterParameters copies a loaded record into another field by field.
    friend class CSystemInfo;

public:
    void SetZoneID(unsigned int value) { m_ZoneID = value; }
    std::vector<EncounterFormation> const& GetFormations() const { return m_Formations; }
    WeightedVector<unsigned int> const& GetFactions() const { return m_Factions; }
    void SetFactions(WeightedVector<unsigned int> const& value) { m_Factions = value; }

    // FUN_06ef3950: the zone key's local; +0x04..+0x14 and +0x28 are left unset in retail
    // (the port zeroes them) and FUN_06f78ef0 overwrites every field before use.
    EncounterParameters();
    // FUN_06ef3830 (RET 0xc): defaults, then Load(Reader).
    EncounterParameters(INIReader* reader, unsigned int const* id, unsigned int const* inSystemID);

    // FUN_06ef3ab0 (RET 4): [EncounterFormation] / [Creation] sections; a missing
    // permutation list becomes one permutation of every formation (weight 1). True when
    // the first formation has a ship line.
    bool Load(INIReader* reader);
    // FUN_06ef3ef0 (RET 4): the [Creation] section.
    void ParseCreation(INIReader* reader);
    // FUN_06ef39a0 (RET 4): the first call sets Difficulty and adds "diff<n>" to every ship
    // line with ship classes (n = Difficulty + its offset, at least 1).
    void ApplyDifficulty(int level);

    // FUN_06ef52d0 (RET 4): drop the formations' dead objects, re-pick the factions of the
    // formations whose reroll_frequency asks for it, re-pick m_CurrentPermutation when the
    // reroll interval has passed; m_LastRerollTime = Time. False when a faction pick fails.
    // Callers: the zone validation FUN_06ef9dd0 (Time 0) and the TU30 spawn path.
    bool Refresh(float time);
    // FUN_06ef4180 (RET 4): Formation->Factions = the pairs of Factions whose faction may
    // fly every ship line of the formation (TU44 FUN_06f35540 / FUN_06f35310). True when
    // any remain.
    bool BuildFormationFactions(EncounterFormation* formation);
    // FUN_06ef44b0 (RET 4): Formation->Faction = a weighted pick from Formation->Factions;
    // with feeling_to_formation only among the factions whose feeling towards the faction
    // of formation m_FeelingValue matches FeelingMask ("same": that very faction).
    bool PickFaction(EncounterFormation* formation);

    // FUN_06ef54e0 (RET 0xc; callers TU30 FUN_06ef95d0 / FUN_06ef9a60): walks
    // m_CurrentPermutation and spawns the formations whose '*' flag equals *bStarred and that
    // the player's relation, the zone's battle size / relief time, simultaneous creation,
    // times_to_create, the faction, the ship archs and (unstarred) the density restrictions
    // allow. Returns the block count of the last formation spawned; unstarred, the first
    // spawn returns at once.
    int Spawn(SpawnRequest const* request, bool const* starred,
              std::list<DensityRestriction> const* restrictions);
    // FUN_06ef5a20 (RET 0xc): every restriction whose class occurs in the formation (ship
    // classes, make_class or the line's arch classes) must still have room: the NPC ships of
    // that class within the density radius / cone of Placement plus the formation's count of
    // it may not exceed MaxCount.
    bool CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                  std::list<DensityRestriction> const* restrictions,
                                  EncounterFormation const* formation);
    // FUN_06ef4eb0 (RET 0x10): the blocks of one formation, placed (TU53), named, the
    // leader's guide given the plan and, for a trade guide, cargo for the freighters /
    // transports; then laid out in its formation and clamped against SpacePop. Blocks is
    // emptied when TU53 finds no placement.
    void SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                        EncounterFormation* formation,
                        std::list<CContentNpcShipParams>* blocks);
    // FUN_06ef4780 (RET 0x10; this is not read; caller SpawnFormation): one parameter block
    // per ship of every ship line of Formation (count = min..max by rand), appended to
    // Blocks. The first ship of the first line carries a guide description of the
    // formation's behavior with Zone as its wander zone; longevity goes to +0x104 / +0x108
    // (x2).
    void BuildFormationBlocks(EncounterFormation const* formation,
                              std::list<CContentNpcShipParams>* blocks, SystemZone* zone,
                              unsigned int controllerID);
};
// FUN_06ef4cf0 (cdecl; caller SpawnFormation): every block gets a name and reputation from the
// formation's faction (TU42 name generation); the first block's name fixes the formation
// designation for the others.
void __cdecl NameFormationBlocks(std::list<CContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation);

// SystemZone population +0x20 element, retail 0x50 bytes: the parameters copied by the
// zone's "encounter" key, with its chance at +0x4c. Dtor FUN_06ef94e0 (member-wise, the
// same body as FUN_06ef93c0), copy FUN_06efa340.
struct ZoneEncounter : public EncounterParameters
{
    float chance;                       // +0x4c "encounter" value 2

    // Inlined in TU30 (06ef91ae): the base copy ctor FUN_06ef9e50, then the chance.
    ZoneEncounter(EncounterParameters const& parameters, float inChance)
        : EncounterParameters(parameters)
        , chance(inChance)
    {
    }
};
