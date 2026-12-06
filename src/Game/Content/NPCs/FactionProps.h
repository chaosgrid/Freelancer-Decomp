// Per-faction data: the properties (missions\faction_prop.ini [FactionProps]), the name tables
// read from the same sections, the goods a faction trades (equipment\commodities_per_faction.ini
// [FactionGood]) and the reputation empathy tables (missions\empathy.ini [RepChangeEffects]).
//
// Retail's std::map / std::vector instantiations for these tables are the std containers
// below.
//
// Retail: Content.dll, TU48 (06f4ed80-06f55e20).

#pragma once

#include "Common/Costume.h"     // Costume
#include "Common/Watchable.h"
#include "Common/Reputation.h"

#include <list>
#include <map>
#include <vector>

class INIReader;

namespace pub
{
namespace Controller
{
struct TimerExpired;
}
}

// scan_for_cargo entry, retail 8 bytes; equality FUN_06f50140 compares both fields.
struct FactionScanCargo
{
    unsigned int archetype;     // +0x00 pub::SpaceObj::GetArchetypeID(GetGoodID(value 0))
    int level;                  // +0x04 value 1 when it is 1 or 2, else 0
};

// jump_preference values (+0x58). The value string is compared case-sensitively.
enum FactionJumpPreference
{
    FACTION_JUMP_ANY = 0,
    FACTION_JUMP_GATE = 1,        // "jumpgate"
    FACTION_JUMP_HOLE = 2         // "jumphole"
};

// Legality values (+0x94).
enum FactionLegality
{
    FACTION_LEGALITY_UNSET = 0,
    FACTION_LEGALITY_LAWFUL = 1,  // "lawful"
    FACTION_LEGALITY_UNLAWFUL = 2 // "unlawful"
};

// One [FactionProps] section, retail 0xd4 bytes: ctor FUN_06f4f060, copy ctor FUN_06f52a20,
// dtor FUN_06f501c0 (also FUN_06f502f0). The vtable 06fbb798 holds only the three
// CommReferrable import thunks, so nothing is overridden.
struct CFactionProps : public CCommReferrable
{
    CFactionProps();                                            // FUN_06f4f060

    // FUN_06f4f870: after the last section every reputation group is appended to
    // g_FactionGroups (once each).
    static void __cdecl LoadFactionProps(INIReader* reader);

    // FUN_06f503d0: the named faction's props are not null-checked (as retail).
    static void __cdecl LoadFactionGoods(INIReader* reader);

    std::vector<unsigned int> const& GetNpcShips() const { return m_NpcShips; }
    int GetJumpPreference() const { return m_JumpPreference; }
    std::vector<FactionScanCargo> const& GetScanForCargo() const { return m_ScanForCargo; }
    float GetScanChance() const { return m_ScanChance; }
    bool GetScanAnnounce() const { return m_ScanAnnounce; }
    std::vector<unsigned int> const& GetMarketGoods() const { return m_MarketGoods; }
    int GetLegality() const { return m_Legality; }
    bool HasSingularNickname() const { return m_SingularNickname; }
    int GetMcCostume() const { return m_McCostume; }

private:
    std::vector<unsigned int> m_NpcShips;             // +0x48 npc_ship, CreateID
    int m_JumpPreference;                             // +0x58 FactionJumpPreference, 0
    std::vector<FactionScanCargo> m_ScanForCargo;    // +0x5c scan_for_cargo, each pair once
    float m_ScanChance;                               // +0x6c scan_chance, 1.0f
    bool m_ScanAnnounce;                             // +0x70 scan_announce, true
    std::vector<unsigned int> m_MarketGoods;          // +0x74 commodities_per_faction MarketGood
    std::vector<unsigned int> m_AssassinateTargets;   // +0x84 assassinate_target, CreateID
    int m_Legality;                                   // +0x94 FactionLegality, 0
    bool m_SingularNickname;                         // +0x98 nickname_plurality: singular
                                                    //       true, plural false; true
    std::map<unsigned int, unsigned int> m_Formations; // +0x9c formation: CreateID(v0) ->
                                                     //       CreateID(v1), first one kept
    std::vector<Costume> m_SpaceCostumes;             // +0xb0 space_costume
    std::vector<unsigned int> m_Voices;               // +0xc0 voice, pub::GetVoiceID
    int m_McCostume;                                  // +0xd0 mc_costume, pub::GetCostumeID; 0

public:
    // FUN_06f4f3d0.
    bool GetFormation(unsigned int const* key, unsigned int* out) const;

    // FUN_06f4f430: a random space costume whose skeleton gender is Gender; false when none
    // matches.
    bool PickSpaceCostume(int gender, Costume* out) const;

    // FUN_06f4f620: a random voice whose voice_properties record exists and supports every
    // bit of Roles; candidates that fail are removed and the draw repeats.
    bool PickVoice(unsigned int roles, unsigned int* out) const;

    // FUN_06f4f7c0: false when there is no voice; else *Out = 1 (male) with the probability
    // of the voices supporting role 1, else 2.
    bool PickGender(int* out) const;
};

// A name range "first, last" of the name keys (retail pair<int, int>, 8 bytes).
struct FactionNameRange
{
    int first;
    int last;
};

// One name key list, retail 0x14 bytes: the total name count, then the ranges.
struct FactionNameList
{
    FactionNameList();

    // Inlined five times in FUN_06f52230: value 1 defaults to value 0 when empty.
    void AddRange(INIReader* reader);

    // FUN_06f4f020: no bounds check.
    int GetName(unsigned int index) const;

    // FUN_06f4f050 (ICF-shared body).
    bool IsEmpty() const;

    int m_Count;                                  // +0x00
    std::vector<FactionNameRange> m_Ranges;      // +0x04
};

// A reserved name and its use count (retail 8 bytes).
struct FactionNameUse
{
    int name;
    int useCount;
};

// A reserved name pair (pilot first/last name, formation designation/number) and its use
// count (retail 12 bytes; found by the pair only, FUN_06f55310).
struct FactionNamePairUse
{
    int first;
    int second;
    int useCount;
};

// A name pair queued for a delayed release (list node payload, 8 bytes).
struct FactionNamePair
{
    int first;
    int second;
};

// The name tables of one [FactionProps] section, retail 0xf8 bytes, keyed by the
// section's affiliation in g_FactionNames (DAT_06fd0ca4): ctor FUN_06f50ff0, copy ctor
// FUN_06f52c70, dtor FUN_06f51160.
struct FactionNames
{
    FactionNames();                                            // FUN_06f50ff0

    // FUN_06f52230: true only for firstname_male / firstname_female / lastname /
    // formation_desig / large_ship_names; "affiliation", "large_ship_desig" and
    // "rank_desig" are read but answer false, "firstname" is ignored.
    bool ReadINIValue(INIReader* reader);

    // FUN_06f521d0.
    int GetLargeShipDesig() const;
    // FUN_06f521e0.
    unsigned int GetShortGroupName() const;
    // FUN_06f521f0.
    unsigned int GetNameID(int index) const;
    // FUN_06f52200.
    unsigned int GetRankDesig(int const* level) const;

    // FUN_06f51520: first name from the male list when Gender is 1, else the female list.
    // True when the walk from a random start ended on a free pair. Retail quirks kept: with
    // OutFirst null the key is {1, last}, with OutLast null {first, 1} and the walk uses the
    // last-name count; once every pair is used the draw is random, false, and a null OutLast
    // sets the first name to 1.
    bool PickPilotName(int* outFirst, int* outLast, int gender, bool reserve);

    // FUN_06f51920: a designation and a number 0..19; false (and a random pair) once every
    // pair is used.
    bool PickFormationDesig(int* outDesig, int* outNumber, bool reserve);

    // FUN_06f51b80: false (and a random name) once every name is used.
    bool PickLargeShipName(int* outName, bool reserve);

    // FUN_06f51db0.
    void AddFormationDesigUse(int desig, int number);

    // FUN_06f51ee0 / FUN_06f51fe0 / FUN_06f520d0: bImmediate drops one use now; otherwise the
    // name is queued and a SpaceSupport timer fires in 30 s (HandleFactionNameTimer).
    void ReleasePilotName(int first, int last, bool immediate);
    void ReleaseLargeShipName(int name, bool immediate);
    void ReleaseFormationDesig(int desig, int number, bool immediate);

    // The timer side of the three queues: the oldest queued name is released now and
    // dropped from its queue.
    void ReleaseFirstPendingPilotName();
    void ReleaseFirstPendingLargeShipName();
    void ReleaseFirstPendingFormationDesig();

    FactionNameList const& GetMaleFirstNames() const { return m_MaleFirstNames; }
    void SetNameID(int index, unsigned int value) { m_NameIDs[index] = value; }

private:
    unsigned int m_Group;                            // +0x00 affiliation (not set by the ctor)
    FactionNameList m_FemaleFirstNames;              // +0x04 firstname_female
    FactionNameList m_MaleFirstNames;                // +0x18 firstname_male
    FactionNameList m_LastNames;                     // +0x2c lastname
    FactionNameList m_FormationDesigs;               // +0x40 formation_desig
    FactionNameList m_LargeShipNames;                // +0x54 large_ship_names
    int m_LargeShipDesig;                             // +0x68 large_ship_desig value 0
    unsigned int m_ShortGroupName;                    // +0x6c pub::Reputation::GetShortGroupName
    unsigned int m_RankDesig[3];                      // +0x70 rank_desig values 0..2
    // +0x7c: eight name ids. The loader writes [2] = 0x4076 and [3], [4], [7] = 0x4074
    // (lawful) / 0x4075 (unlawful) after the section; TODO: meaning of the index.
    unsigned int m_NameIDs[8];
    int m_RankThreshold[2];                           // +0x9c rank_desig values 3, 4
    std::vector<FactionNameUse> m_LargeShipNameUses;         // +0xa4
    std::vector<FactionNamePairUse> m_PilotNameUses;         // +0xb4
    std::vector<FactionNamePairUse> m_FormationDesigUses;    // +0xc4
    std::list<FactionNamePair> m_PendingPilotNames;          // +0xd4
    std::list<int> m_PendingLargeShipNames;                   // +0xe0
    std::list<FactionNamePair> m_PendingFormationDesigs;     // +0xec
};

typedef std::map<unsigned int, CFactionProps> FactionPropsMap;
typedef std::map<unsigned int, FactionNames> FactionNamesMap;

// One [RepChangeEffects] section of missions\empathy.ini, the value of g_FactionEmpathy
// (map node value 0x20 bytes): the empathy rates sorted by rate, then the four event
// rates.
struct FactionEmpathyRate
{
    unsigned int group;         // empathy_rate value 0, GetReputationGroup
    float rate;                 // empathy_rate value 1
};

enum FactionEmpathyEvent
{
    FACTION_EVENT_OBJECT_DESTRUCTION = 0,
    FACTION_EVENT_RANDOM_MISSION_SUCCESS = 1,
    FACTION_EVENT_RANDOM_MISSION_FAILURE = 2,
    FACTION_EVENT_RANDOM_MISSION_ABORTION = 3
};

struct FactionEmpathy
{
    std::vector<FactionEmpathyRate> empathyRates;  // +0x00, ascending Rate
    float eventRates[4];                            // +0x10 FactionEmpathyEvent
};

typedef std::map<unsigned int, FactionEmpathy> FactionEmpathyMap;

extern FactionPropsMap g_FactionProps;              // DAT_06fd0cb8
extern FactionNamesMap g_FactionNames;              // DAT_06fd0ca4
extern FactionEmpathyMap g_FactionEmpathy;          // DAT_06fd0c90
extern std::vector<unsigned int> g_FactionGroups;    // DAT_06fd0cdc

// FUN_06f50880: opens RelativePath itself.
void __cdecl LoadFactionEmpathy(char const* relativePath);

// FUN_06f506a0.
void __cdecl UnloadFactionProps();

// FUN_06f50ed0.
void __cdecl UnloadFactionEmpathy();

// FUN_06f50650: null when absent.
CFactionProps* __cdecl GetFactionProps(unsigned int const* group);

// FUN_06f51370: null when absent.
FactionNames* __cdecl GetFactionNames(unsigned int const* group);

// FUN_06f513c0 (SpaceSupport timer case, before the message router): the group's oldest
// queued name of that kind is released now. The group lookup is not null-checked (as
// retail).
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer);

// FUN_06f50760.
std::vector<unsigned int>* __cdecl GetFactionGroups();

// FUN_06f50c50: clamped to [-0.9, 0.9]; with bEmpathy also Delta * rate to every group of
// Group's empathy list. Nothing when Delta is 0 or Group is -1.
void __cdecl ApplyFactionReputationChange(int vibeHandle, float delta, unsigned int group,
                                          bool empathy);

// FUN_06f50e10: the leading groups of Group's empathy list whose rate is below zero, -1 for
// the rest of the Count slots; Out untouched when Group has no list.
void __cdecl GetFactionHostileGroups(unsigned int group, unsigned int* out, unsigned int count);

// FUN_06f50f90: 0.0f when Group has no list.
float __cdecl GetFactionEventRate(unsigned int group, int event);
