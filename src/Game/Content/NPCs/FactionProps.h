// Per-faction data: the properties (missions\faction_prop.ini [FactionProps]), the name tables
// read from the same sections, the goods a faction trades (equipment\commodities_per_faction.ini
// [FactionGood]) and the reputation empathy tables (missions\empathy.ini [RepChangeEffects]).
//
// Retail: Content.dll.

#pragma once

#include "Common/Costume.h"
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

// scan_for_cargo entry; equality compares both fields.
struct FactionScanCargo
{
    unsigned int Archetype;     // pub::SpaceObj::GetArchetypeID(GetGoodID(value 0))
    int Level;                  // value 1 when it is 1 or 2, else 0
};

// jump_preference values (CFactionProps::JumpPreference). The value string is compared
// case-sensitively.
enum FactionJumpPreference
{
    FACTION_JUMP_ANY = 0,
    FACTION_JUMP_GATE = 1,        // "jumpgate"
    FACTION_JUMP_HOLE = 2         // "jumphole"
};

// Legality values (CFactionProps::Legality).
enum FactionLegality
{
    FACTION_LEGALITY_UNSET = 0,
    FACTION_LEGALITY_LAWFUL = 1,  // "lawful"
    FACTION_LEGALITY_UNLAWFUL = 2 // "unlawful"
};

// One [FactionProps] section. Nothing of CCommReferrable is overridden.
struct CFactionProps : public CCommReferrable
{
    CFactionProps();

    // After the last section every reputation group is appended to
    // g_FactionGroups (once each).
    static void __cdecl LoadFactionProps(INIReader* reader);

    // The named faction's props are not null-checked (as retail).
    static void __cdecl LoadFactionGoods(INIReader* reader);


    std::vector<unsigned int> NpcShips;             // npc_ship, CreateID
    int JumpPreference;                             // FactionJumpPreference, 0
    std::vector<FactionScanCargo> ScanForCargo;    // scan_for_cargo, each pair once
    float ScanChance;                               // scan_chance, 1.0f
    bool ScanAnnounce;                             // scan_announce, true
    std::vector<unsigned int> MarketGoods;          // commodities_per_faction MarketGood
    std::vector<unsigned int> AssassinateTargets;   // assassinate_target, CreateID
    int Legality;                                   // FactionLegality, 0
    // nickname_plurality: singular true, plural false; true
    bool SingularNickname;
    // formation: CreateID(v0) -> CreateID(v1), first one kept
    std::map<unsigned int, unsigned int> Formations;
    std::vector<Costume> SpaceCostumes;             // space_costume
    std::vector<unsigned int> Voices;               // voice, pub::GetVoiceID
    int McCostume;                                  // mc_costume, pub::GetCostumeID; 0

    bool GetFormation(unsigned int const* key, unsigned int* out) const;

    // A random space costume whose skeleton gender is gender; false when none
    // matches.
    bool PickSpaceCostume(int gender, Costume* out) const;

    // A random voice whose voice_properties record exists and supports every
    // bit of roles; candidates that fail are removed and the draw repeats.
    bool PickVoice(unsigned int roles, unsigned int* out) const;

    // False when there is no voice; else *out = 1 (male) with the probability
    // of the voices supporting role 1, else 2.
    bool PickGender(int* out) const;
};

// A name range "first, last" of the name keys.
struct FactionNameRange
{
    int First;
    int Last;
};

// One name key list: the total name count, then the ranges.
struct FactionNameList
{
    FactionNameList();

    // Value 1 defaults to value 0 when empty.
    void AddRange(INIReader* reader);

    // No bounds check.
    int GetName(unsigned int index) const;

    bool IsEmpty() const;

    int Count;
    std::vector<FactionNameRange> Ranges;
};

// A reserved name and its use count.
struct FactionNameUse
{
    int Name;
    int UseCount;
};

// A reserved name pair (pilot first/last name, formation designation/number) and its use
// count (found by the pair only).
struct FactionNamePairUse
{
    int First;
    int Second;
    int UseCount;
};

// A name pair queued for a delayed release.
struct FactionNamePair
{
    int First;
    int Second;
};

// The name tables of one [FactionProps] section, keyed by the section's affiliation in
// g_FactionNames.
struct FactionNames
{
    FactionNames();

    // True only for firstname_male / firstname_female / lastname /
    // formation_desig / large_ship_names; "affiliation", "large_ship_desig" and
    // "rank_desig" are read but answer false, "firstname" is ignored.
    bool ReadINIValue(INIReader* reader);

    int GetLargeShipDesig() const;
    unsigned int GetShortGroupName() const;
    unsigned int GetNameID(int index) const;
    unsigned int GetRankDesig(int const* level) const;

    // First name from the male list when gender is GENDER_MALE, else the female list.
    // True when the walk from a random start ended on a free pair. Quirks of the original
    // kept: with outFirst null the key is {1, last}, with outLast null {first, 1} and the walk
    // uses the last-name count; once every pair is used the draw is random, false, and a null
    // outLast sets the first name to 1.
    bool PickPilotName(int* outFirst, int* outLast, int gender, bool reserve);

    // A designation and a number 0..19; false (and a random pair) once every
    // pair is used.
    bool PickFormationDesig(int* outDesig, int* outNumber, bool reserve);

    // False (and a random name) once every name is used.
    bool PickLargeShipName(int* outName, bool reserve);

    void AddFormationDesigUse(int desig, int number);

    // immediate drops one use now; otherwise the name is queued and a SpaceSupport timer
    // fires in 30 s (HandleFactionNameTimer).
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
    unsigned int m_Group;                            // affiliation (not set by the ctor)
    FactionNameList m_FemaleFirstNames;              // firstname_female
    FactionNameList m_MaleFirstNames;                // firstname_male
    FactionNameList m_LastNames;                     // lastname
    FactionNameList m_FormationDesigs;               // formation_desig
    FactionNameList m_LargeShipNames;                // large_ship_names
    int m_LargeShipDesig;                             // large_ship_desig value 0
    unsigned int m_ShortGroupName;                    // pub::Reputation::GetShortGroupName
    unsigned int m_RankDesig[3];                      // rank_desig values 0..2
    // The formation name word per guide type (GuideType, BuildNpcName's NameIndex). The loader
    // writes "Convoy" for GUIDE_TYPE_TRADE and "Patrol" (lawful) / "Raiders" (unlawful) for
    // GUIDE_TYPE_PATROL_PATH, GUIDE_TYPE_WANDER and GUIDE_TYPE_PATROL_GUIDE; the rest stay 0.
    unsigned int m_NameIDs[8];
    int m_RankThreshold[2];                           // rank_desig values 3, 4
    std::vector<FactionNameUse> m_LargeShipNameUses;
    std::vector<FactionNamePairUse> m_PilotNameUses;
    std::vector<FactionNamePairUse> m_FormationDesigUses;
    std::list<FactionNamePair> m_PendingPilotNames;
    std::list<int> m_PendingLargeShipNames;
    std::list<FactionNamePair> m_PendingFormationDesigs;
};

typedef std::map<unsigned int, CFactionProps> FactionPropsMap;
typedef std::map<unsigned int, FactionNames> FactionNamesMap;

// One [RepChangeEffects] section of missions\empathy.ini, the value of g_FactionEmpathy:
// the empathy rates sorted by rate, then the four event rates.
struct FactionEmpathyRate
{
    unsigned int Group;         // empathy_rate value 0, GetReputationGroup
    float Rate;                 // empathy_rate value 1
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
    std::vector<FactionEmpathyRate> EmpathyRates;  // ascending Rate
    float EventRates[4];                            // FactionEmpathyEvent
};

typedef std::map<unsigned int, FactionEmpathy> FactionEmpathyMap;

extern FactionPropsMap g_FactionProps;
extern FactionNamesMap g_FactionNames;
extern FactionEmpathyMap g_FactionEmpathy;
extern std::vector<unsigned int> g_FactionGroups;

// Opens relativePath itself.
void __cdecl LoadFactionEmpathy(char const* relativePath);

void __cdecl UnloadFactionProps();

void __cdecl UnloadFactionEmpathy();

// Null when absent.
CFactionProps* __cdecl GetFactionProps(unsigned int const* group);

// Null when absent.
FactionNames* __cdecl GetFactionNames(unsigned int const* group);

// Called from the SpaceSupport timer case, before the message router: the group's oldest
// queued name of that kind is released now. The group lookup is not null-checked (as in the
// original).
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer);

std::vector<unsigned int>* __cdecl GetFactionGroups();

// Clamped to [-0.9, 0.9]; with empathy also delta * rate to every group of
// group's empathy list. Nothing when delta is 0 or group is -1.
void __cdecl ApplyFactionReputationChange(int vibeHandle, float delta, unsigned int group,
                                          bool empathy);

// The leading groups of group's empathy list whose rate is below zero, -1 for
// the rest of the count slots; out untouched when group has no list.
void __cdecl GetFactionHostileGroups(unsigned int group, unsigned int* out, unsigned int count);

// 0.0f when group has no list.
float __cdecl GetFactionEventRate(unsigned int group, int event);
