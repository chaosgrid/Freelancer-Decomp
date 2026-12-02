// The random-mission generator: the generator root object, the vignette node tree, the
// difficulty and money tables, the offer walk and the building of the offer.
//
// TU63. The generator root (DAT_06fd3c78; its ctor FUN_06f9d550 does all RandomMissions table
// loads), the vignette node tree (VignetteParams.ini), the NpcRankToDiff / Diff2Money tables,
// the "all groups" enumerator, the voice-properties database, the solar formation pick, the
// offer walk (offer node, tree paths, path filters) and the building of the TU61 offer (the
// offer classes are in RandomMissionOffer.h).
//
// Retail: Content.dll, TU63.

#pragma once

#include "RandomMissions/RandomMissionDB.h"        // RmRef (FUN_06f9e770's by-value offer holder)
#include "RandomMissions/RandomMissionRuntime.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct FmtStr;
struct RmSolarFormation;
struct CSystemInfo;

// TU63 -- random pick among the solar formations (DAT_06fd0e34) whose mandatory slot types
// are all in SpawnTypes and whose mandatory + optional types cover SpawnTypes. Callers:
// FUN_06f9ac80, FUN_06f9bee0.
RmSolarFormation* __cdecl PickSolarFormation(std::vector<int> const* spawnTypes); // FUN_06f97d90

// TU63 FUN_06f98010 (cdecl): the zone shown as TARGET_ZONE for Position in System -- of the
// named zones within 1.0 of it (pub::System::InZones, at most 0x14) the one with the smallest
// radius; with none, the navmap grid cell (row + column * 8 + 1). Caller LAB_06f896f0.
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const* position);

// ---------------------------------------------------------------------------------------
// TU63 -- NPC rank -> difficulty per formation size (RandomMissions\NpcRankToDiff.ini).
// DAT_06fd3cd4: map<NPC rank, difficulties>, static init LAB_06f98420, atexit FUN_06f98450.
// ---------------------------------------------------------------------------------------
extern std::map<int, std::vector<float>> g_RmNpcRankToDifficulty;

void __cdecl LoadNpcRankToDifficulty(INIReader* reader);                        // FUN_06f98540

// ---------------------------------------------------------------------------------------
// TU63 -- difficulty -> money (RandomMissions\Diff2Money.ini, read inline by the
// generator ctor). DAT_06fd3cec: map<difficulty, money>, static init LAB_06f98270,
// atexit FUN_06f982a0; unique insert FUN_06fa0860.
// ---------------------------------------------------------------------------------------
extern std::map<float, int> g_RmDiff2Money;

unsigned int __cdecl RmDifficultyToMoney(float difficulty);                      // FUN_06f98380

// TU44 FUN_06f35b50: keep the two leading decimal digits of an amount above 100 and round
// the third to 0 or 5 in the second place's unit (called by FUN_06f98380).
unsigned int __cdecl RoundRmMoney(unsigned int amount);

// ---------------------------------------------------------------------------------------
// TU63 -- every reputation group, collected once for "offer_group = all" /
// "hostile_group = all" (FUN_06f998c0). Object DAT_06fd3cb8 (vtable 06fbcd4c, 0x18 bytes),
// ctor FUN_06f98bf0 (static init LAB_06f98bd0), dtor FUN_06f98c90 (atexit FUN_06f98c80);
// the ctor publishes its address in DAT_06fd3d8c, the dtor clears it.
// ---------------------------------------------------------------------------------------
struct CRmAllGroupsEnumerator : public pub::Reputation::CEnumerator
{
    bool m_Enumerated;                           // +0x04 set by the caller after EnumerateGroups
    std::vector<unsigned int> m_Groups;           // +0x08 (alloc byte) / +0x0c..+0x14

    CRmAllGroupsEnumerator();                   // FUN_06f98bf0
    ~CRmAllGroupsEnumerator();                  // FUN_06f98c90
    char Execute(unsigned int groupID) override; // LAB_06f98c20
};

extern CRmAllGroupsEnumerator* g_RmAllGroups;    // DAT_06fd3d8c

// ---------------------------------------------------------------------------------------
// TU63 -- difficulty window (retail 0xc bytes, vtable 06fbd3f0):
//   [0] scalar deleting dtor LAB_06f9cff0, [1] IsInRange LAB_06f9cfa0,
//   [2] Overlaps LAB_06f98cc0, [3] Parse LAB_06f98d10, [4] Set LAB_06f9cfd0.
// ctor(min, max) FUN_06f9d500, copy ctor FUN_06f9cf70.
// ---------------------------------------------------------------------------------------
struct CRmDifficultyWindow
{
    float m_Min;                                  // +0x04
    float m_Max;                                  // +0x08

    CRmDifficultyWindow();                      // inline at FUN_06f9efb0 (0, 0)
    CRmDifficultyWindow(float inMin, float inMax); // FUN_06f9d500
    virtual ~CRmDifficultyWindow();
    virtual bool IsInRange(float difficulty) const;                   // LAB_06f9cfa0
    virtual bool Overlaps(CRmDifficultyWindow const* other) const;     // LAB_06f98cc0
    virtual void Parse(INIReader* reader);                            // LAB_06f98d10
    virtual void Set(float inMin, float inMax);                        // LAB_06f9cfd0

    bool Equals(CRmDifficultyWindow const* other) const;              // FUN_06f98dc0
    void Add(CRmDifficultyWindow const* other);                        // FUN_06f9dcb0
};

// TU63 -- list of difficulty windows (retail 0x10 bytes, vtable 06fbd50c: [0] scalar
// deleting dtor FUN_06f9dd30 / dtor FUN_06f9dcd0; ctor FUN_06f9ef80). The list nodes hold
// CRmDifficultyWindow by value (0x14-byte nodes, element dtor through its vtable).
struct CRmDifficultyWindowList
{
    std::list<CRmDifficultyWindow> m_Windows;     // +0x04 (alloc byte) / +0x08 head, +0x0c size

    virtual ~CRmDifficultyWindowList();
    void AddUnique(CRmDifficultyWindow const* window);                 // FUN_06f98d40
    void PushBack(CRmDifficultyWindow const* window);                  // FUN_06f9f860
};

// RmOfferTextEntry::Form, the "singular" / "plural" keywords of an offer_text entry.
enum RmOfferTextForm
{
    RM_OFFER_TEXT_SINGULAR = 1,
    RM_OFFER_TEXT_PLURAL = 2,
    RM_OFFER_TEXT_DEFAULT = 3
};

// TU63 -- one "offer_text" line entry (retail 0x18 bytes).
struct RmOfferTextEntry
{
    int strID;                                  // +0x00
    int form;                                   // +0x04 singular 1, plural 2, default 3
    std::vector<int> params;                    // +0x08 (alloc byte) / +0x0c..+0x14
                                                //       g_RmTextParamNames values

    RmOfferTextEntry();
};

// TU63 -- "offer_text" value (retail 0x18 bytes, vtable 06fbcf08: [0] Parse FUN_06f99010,
// [1] IsEmpty LAB_06f99390, [2] Build FUN_06f993c0). No virtual dtor: the owning vector
// runs FUN_06fa55e0 -> FUN_06f99cd0.
class IRmTextParamSource;                       // RandomMissionOffer.h (the TU61 offers)
struct CRmOfferText
{
    bool m_Append;                               // +0x04 "append" 1, "replace" 0
    std::vector<RmOfferTextEntry> m_Entries;     // +0x08 (alloc byte) / +0x0c..+0x14

    CRmOfferText();
    virtual void Parse(INIReader* reader);     // FUN_06f99010
    virtual bool IsEmpty() const;               // LAB_06f99390
    // Slot 2, FUN_06f993c0: per entry whose Form passes (see the .cpp), a mad-lib FmtStr is
    // appended to *Out. The two flags are the offer group's and the hostile group's
    // CFactionProps::m_SingularNickname (the only caller is FUN_06f9e1f0).
    virtual void Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                       IRmTextParamSource* source);
};

// TU63 -- "objective_text" values (retail 0x18 bytes, vtable 06fbd510: [0] Parse
// FUN_06f99560). map<objective, text> at +0x04 (ctor FUN_06fa25f0, insert FUN_06fa0590,
// signed key compare).
struct CRmObjectiveText
{
    std::map<int, CRmParamText> m_Texts;          // +0x04

    virtual char Parse(INIReader* reader, unsigned int index);        // FUN_06f99560
};

// TU63 -- one line of a comm sequence (retail 0x48 bytes; vector insert FUN_06ed5080).
struct RmCommLine
{
    int speaker;                                // +0x00 g_RmCommTargetNames value, default 1
    unsigned int length;                        // +0x04
    char text[0x40];                            // +0x08 at most 0x3f characters

    RmCommLine();
};

// TU63 -- "comm_sequence" value (retail 0x24 bytes; element dtor FUN_06f971c0 ->
// FUN_06f956a0).
struct RmCommSequence
{
    int m_Trigger;                                // +0x00 g_RmCommTriggerNames value
    int m_Target;                                 // +0x04 g_RmCommTargetNames value, default 1
    // +0x08: value 2 as read (FUN_06f98df0). FUN_06f9e770, which builds the conversation from
    // the sequence, reads +0x00, +0x04, +0x0c, +0x10 and the lines, not +0x08.
    float Field_0x08; // +0x08: comm_sequence value 2 (1.0 on every VignetteParams.ini line); FUN_06f9e770 does not read
                      // it
    // +0x0c / +0x10 values 3 / 4: the conversation's delay is m_MinDelay + (m_MaxDelay - m_MinDelay)
    // * rand() / 32768 (FUN_06f9e770).
    float m_MinDelay;                             // +0x0c
    float m_MaxDelay;                             // +0x10
    std::vector<RmCommLine> m_Lines;             // +0x14 (alloc byte) / +0x18..+0x20

    RmCommSequence();
    void Parse(INIReader* reader);             // FUN_06f98df0
};

// TU63 -- per-node parameters (retail 0xd0 bytes, vtable 06fbd554: [0] scalar deleting
// dtor FUN_06f9f300 / dtor FUN_06f9f100, [1] ParseKey FUN_06f998c0). ctor FUN_06f9efb0,
// copy ctor FUN_06fa0050 (member-wise).
struct CRmVignetteParams
{
    float m_Weight;                               // +0x04 0 in the ctor; 0 -> 1.0 after a node
    std::vector<CRmOfferText> m_OfferTexts;       // +0x08 (alloc byte) / +0x0c..+0x14
    CRmObjectiveText m_ObjectiveText;             // +0x18
    CRmParamText m_FailureText;                   // +0x30
    CRmParamText m_RewardText;                    // +0x60
    CRmDifficultyWindow m_Difficulty;             // +0x90
    std::vector<unsigned int> m_OfferGroups;      // +0x9c (alloc byte) / +0xa0..+0xa8
    std::vector<unsigned int> m_HostileGroups;    // +0xac (alloc byte) / +0xb0..+0xb8
    std::vector<RmCommSequence> m_CommSequences; // +0xbc (alloc byte) / +0xc0..+0xc8
    unsigned int m_AllowableZoneTypes;            // +0xcc open 1, field 2, exclusion 4;
                                                //       default 7

    CRmVignetteParams();                        // FUN_06f9efb0
    virtual ~CRmVignetteParams();               // FUN_06f9f100
    virtual char ParseKey(INIReader* reader);  // FUN_06f998c0
};

// TU63 -- one [DecisionNode] / [DocumentationNode] / [DataNode] of VignetteParams.ini
// (retail 0x114 bytes, vtable 06fbd550: [0] Load LAB_06f99e40 -- no virtual dtor).
// Default ctor inline at FUN_06f9ecb0 / FUN_06f9fc20; copy ctor FUN_06f9fec0.
struct CRmVignetteNode
{
    IDString m_Nickname;                         // +0x04 CreateID("nickname"/"documentation")
    unsigned int m_NodeID;                        // +0x08 -1
    std::vector<unsigned int> m_Parents;          // +0x0c (alloc byte) / +0x10..+0x18
                                                //       filled by FUN_06f9dd50
    std::vector<unsigned int> m_Children;         // +0x1c (alloc byte) / +0x20..+0x28
    bool m_Implemented;                          // +0x2c 1
    CRmDifficultyWindowList m_Windows;            // +0x30 filled by FUN_06f9dad0
    CRmVignetteParams m_Params;                   // +0x40
    float m_FirstChildChance;                     // +0x110 -1.0: chance of the first child
                                                //       on a path (FUN_06f9d070); -1 means
                                                //       1 / child count. No loader writes it.

    CRmVignetteNode();
    virtual void Load(INIReader* reader);      // LAB_06f99e40
    bool ParseCommonKey(INIReader* reader);    // FUN_06f99d60
};

// ---------------------------------------------------------------------------------------
// TU63 -- offer request (retail 0x34 bytes, ctor FUN_06f9cac0). Filled by the random
// mission (FUN_06ef09c0) and checked by CRandomMissionGenerator::BuildOffer.
// ---------------------------------------------------------------------------------------
struct RmOfferQuery
{
    int offerGroup;                             // +0x00 -1
    unsigned int enemyGroup;                    // +0x04 -1
    int reward;                                 // +0x08 0 (compared signed by BuildOffer)
    float repReward;                            // +0x0c 0
    float repHit;                               // +0x10 0
    unsigned int offerBase;                     // +0x14 0
    float difficulty;                           // +0x18 DAT_06fbcbc0 (0.0)
    unsigned int objectiveZone;                 // +0x1c 0
    Vector objectivePos;                        // +0x20 0
    unsigned int playerID;                      // +0x2c 0
    unsigned int destSys;                       // +0x30 0

    RmOfferQuery();                            // FUN_06f9cac0
};

// ---------------------------------------------------------------------------------------
// TU63 -- one decision path from the root of the vignette tree (retail 0x14 bytes, vtable
// 06fb7750: [0] Save LAB_06f99ea0, [1] Load FUN_06f99f10; built inline at 06ef0658,
// 06f9cd95, 06fa4ff5). One byte per decision: 1 = first child, 0 = second child. The random
// mission keeps one at +0x68 and saves it as "tree_path = TFFT...".
// ---------------------------------------------------------------------------------------
struct CRmTreePath
{
    std::vector<char> m_Bits;                     // +0x04 (alloc byte) / +0x08..+0x10

    virtual void Save(FILE* file);              // LAB_06f99ea0
    virtual void Load(INIReader* reader);      // FUN_06f99f10
};

// TU61 random-mission offers (RandomMissionOffer.h): the base offer and the vignette offer
// the destroy-solars and assassinate filters create.
class CRmOffer;
class CRmVignetteOffer;
class CRmSolarComponent;
class CRmShipComponent;
class CRmTargetShipComponent;
struct RmKillableSolar;
struct RmSolarSpawn;

// TU63 -- the formation size a ship block gets (the three dwords FUN_06f98780 writes at the
// block's +0x08).
struct RmShipSize
{
    float difficulty;                           // +0x00 the NpcRankToDiff entry of Count
    int level;                                  // +0x04 the NPC level
    int count;                                  // +0x08 the number of ships; 0 when none
};

// TU63 -- a ship block (0x20-byte stack record of FUN_06f9a700 / FUN_06f9b790), read by
// FUN_06f979b0. Field meanings are open: the names say what writes and reads them.
struct RmShipBlock
{
    unsigned char required;                   // -> ship group +0x00 (pk flag)
    // FUN_06f979b0: non-zero -> the first ship's +0xd8 = 2, the others' 0, and the first
    // ship's +0xdc = 2 (its random name off, +0xd4 = the caller's last argument).
    unsigned char hasTargetShip;
    unsigned char killAllShips;                // FUN_06f979b0: +0xd8 = 2 for every ship; pk flag
    unsigned char clearPriorTargets;           // -> ship group +0x02
    // FUN_06f979b0: non-zero -> the first ship carries a critical loot (FUN_06f95cd0 of
    // Field_0x14); 0 -> a bonus loot when the drop chance roll succeeds.
    unsigned char dropsCriticalLoot;
    RmShipSize size;                           // +0x08 FUN_06f98780
    int criticalLootMode;                       // FUN_06f979b0 critical loot (FUN_06f95cd0)
    int spawnTriggerMode;                       // -> ship group +0x04
    int spawnTriggerParam;                      // -> ship group +0x08
};

// TU63 FUN_06f98780 (cdecl): the formation size for Difficulty among the class_fighter
// npc_ship archs of Faction -- per NPC level 1..25 the NpcRankToDiff count whose difficulty
// is closest to Difficulty, then a weighted pick by count (single-player weights
// DAT_06fbcc58, multiplayer DAT_06fbcc7c). Nothing picked: only Out->Count = 0.
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, unsigned int faction);

struct RmShipGroup;
struct RmLootSpawn;
struct NpcNameParams;

// TU63 FUN_06f97580 (cdecl): Size.Count ships of GroupId into Group->Ships, at most one per
// slot of the faction's "fighters" formation -- a class_fighter / "D<level>" npc_ship arch,
// named "Vignette_ship_%X". The first ship gets Loot (when given) and the First* values, the
// others the Other* values (CRmShipSpawn::m_TargetFlags +0xd8 / m_ShipKind +0xdc). bMatchLevel
// rejects a level 0 or an arch more than one level off.
bool __cdecl BuildRmShips(RmShipGroup* group, unsigned int groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, int firstShipKind,
                          int otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel);

// TU63 FUN_06f979b0 (cdecl): a new ship group of the block's size in Component (the offer
// group's when bFriendly, else the hostile group's) at *Position, with an optional loot for
// its first ship; the result of FUN_06f97580.
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const* position,
                              bool friendly, NpcNameParams* targetName);

// ---------------------------------------------------------------------------------------
// TU63 -- path filter. CRandomMissionGenerator::BuildOfferFromPath (FUN_06f9e9b0) starts
// with a base filter, feeds it every node of the chosen path and swaps it for the object
// Specialize returns once a mission type was recognised; the last filter creates the
// offer. Filters have no virtual destructor: retail frees them with plain operator delete
// (FUN_06fa8fe0), so every filter class stays trivially destructible.
// Slots: [0] Slot00, [1] HasMissionType, [2] ApplyNode, [3] Specialize, [4] CreateOffer,
// [5] SupportsTextParam.
// ---------------------------------------------------------------------------------------
struct CRmPathFilter                            // retail 0x0c, vtable 06fbcf6c
{
    bool m_RandomMission;                        // +0x04 node "random_mission"
    bool m_DestroySolars;                        // +0x05 node "destroy_solars_mission"
    bool m_Assassinate;                          // +0x06 node "assassinate_mission"
    bool m_DestroyShips;                         // +0x07 node "destroy_ships_mission"
    bool m_LootItem;                             // +0x08 node "loot_item_mission"

    CRmPathFilter();                            // inline at 06f9e9e0
    virtual int Slot00() const;                 // FUN_06ea1450: 0. TODO: name unknown
    virtual bool HasMissionType() const;        // FUN_06f9a170
    virtual bool ApplyNode(CRmVignetteNode const* node, char bit);    // FUN_06f9a1a0
    virtual CRmPathFilter* Specialize() const;  // FUN_06f9a270
    virtual bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer); // FUN_06f9a410
    virtual bool SupportsTextParam(int param) const;                  // LAB_06f9a430
};

// Destroy-solars filter (retail 0x1c, vtable 06fbd034; built by FUN_06f9a270 with the base
// flags copied and its own flags cleared). Each flag is set by the path node of that name.
struct CRmDestroySolarsFilter : CRmPathFilter
{
    bool m_BigSolar;                             // +0x0c "big_solar"
    bool m_PkBigSolar;                           // +0x0d "pk_big_solar"
    bool m_DefensiveSolars;                      // +0x0e "defensive_solars"
    bool m_PkDefensiveSolars;                    // +0x0f "pk_defensive_solars"
    bool m_Cavalry;                              // +0x10 "cavalry"
    bool m_HostileShips;                         // +0x11 "hostile_ships"
    bool m_PkHostileShips;                       // +0x12 "pk_hostile_ships"
    bool m_HostileShipsAtInstallation;           // +0x13 "hostile_ships_at_installation"
    bool m_HostileShipsAfter30S;                 // +0x14 "hostile_ships_after_30_s"
    bool m_HostileWaves;                         // +0x15 "hostile_waves"
    bool m_FriendlyShips;                        // +0x16 "friendly_ships"
    bool m_FriendlyShipsAtInstallation;          // +0x17 "friendly_ships_at_installation"
    bool m_FriendlyShipsAfter30S;                // +0x18 "friendly_ships_after_30_s"
    bool m_FriendlyWaves;                        // +0x19 "friendly_waves"

    CRmDestroySolarsFilter();                   // inline at 06f9a2aa / 06f9a6aa
    bool HasMissionType() const override;       // FUN_06f06190: m_Cavalry
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;   // LAB_06f9a470
    CRmPathFilter* Specialize() const override; // FUN_06f9a690
    bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer) override; // FUN_06f9a700
    bool SupportsTextParam(int param) const override;                 // FUN_06f9abe0
    // Slot 6 (+0x18), new in this class (vtables 06fbd034 and 06fbd164): LAB_06ee9e10,
    // returns 1. TODO: name -- no +0x18 call on a filter found in TU63.
    virtual int Slot06() const;

    // FUN_06f9ac80: the solars of the offer -- position, activation, the
    // solar formation and a KillableSolars entry per solar type; false when either is
    // missing.
    bool FillSolarSpawns(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    // FUN_06f9af40: one solar per matching formation slot and entry
    // until the entries' scaled difficulties reach Difficulty.
    void SpawnSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

// Destroy-solars filter after a "cavalry" node (retail 0x1c, vtable 06fbd164; built by
// FUN_06f9a690 with every flag cleared): slots 1/2 are FUN_06ea1480 / FUN_06f9a6f0 (always
// false), so no later node changes it; 3/4/5 are the destroy-solars ones.
struct CRmCavalryFilter : CRmDestroySolarsFilter
{
    bool HasMissionType() const override;       // FUN_06ea1480
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;   // FUN_06f9a6f0
};

// Indices of CRmAssassinateFilter::Flags, named after the path node that sets each one
// (g_RmAssassinateNodeNames, the same order).
enum RmAssassinateNode
{
    RM_ASN_ASSASSINATE_SHIP = 0,               // "assassinate_ship"
    RM_ASN_ASSASSINATE_SOLAR,                  // "assassinate_solar"
    RM_ASN_TARGET_DROPS_CRITICAL_LOOT,           // "target_drops_critical_loot"
    RM_ASN_BRING_BACK_LOOT,                     // "bring_back_loot"
    RM_ASN_TRACTOR_IN_LOOT,                     // "tractor_in_loot"
    RM_ASN_DESTROY_LOOT,                       // "destroy_loot"
    RM_ASN_TARGET_SPAWNS_WITH_WAVE,              // "target_spawns_with_wave"
    RM_ASN_PRE_BATTLE,                         // "pre_battle"
    RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE,           // "target_spawns_at_pre_battle"
    RM_ASN_PRE_BATTLE_NON_TARGET_WAVE,            // "pre_battle_non_target_wave"
    RM_ASN_PRE_BATTLE_WAVE_RUNS,                 // "pre_battle_wave_runs"
    RM_ASN_PK_PRE_BATTLE_WAVE,                   // "pk_pre_battle_wave"
    RM_ASN_TARGET_RUNS_TO_MAIN_BATTLE,            // "target_runs_to_main_battle"
    RM_ASN_MAIN_BATTLE,                        // "main_battle"
    RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE,       // "defensive_solars_at_main_battle"
    RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE,          // "target_spawns_at_main_battle"
    RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE,           // "main_battle_non_target_wave"
    RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS,     // "wave_just_after_main_battle_starts"
    RM_ASN_CONTINUOUS_REENFORCEMENTS,          // "continuous_reenforcements"
    RM_ASN_PK_ALL_SHIPS,                        // "pk_all_ships"
    RM_ASN_PRE_BATTLE_WAVE1,                    // "pre_battle_wave_1"
    RM_ASN_PRE_BATTLE_WAVE2,                    // "pre_battle_wave_2"
    RM_ASN_MAIN_BATTLE_WAVE1,                   // "main_battle_wave_1"
    RM_ASN_MAIN_BATTLE_WAVE2,                   // "main_battle_wave_2"
    RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE,         // "friendly_ships_at_main_battle"
    RM_ASN_FRIENDLY_SHIPS_AFTER30S,             // "friendly_ships_after_30_s"
    RM_ASN_FRIENDLY_SHIPS_COME_IN_TO_WHOOP_UP,      // "friendly_ships_come_in_to_whoop_up"
    RM_ASN_NODE_COUNT                          // 27
};

// Assassinate filter (retail 0x28, vtable 06fbd01c; built by FUN_06f9a270 with the base
// flags copied, ctor FUN_06f9b390 clears +0x0c..+0x26). Flags[i] is set by the path node
// named g_RmAssassinateNodeNames[i] (LAB_06f9b3f0); i is an RmAssassinateNode.
struct CRmAssassinateFilter : CRmPathFilter
{
    bool m_Flags[RM_ASN_NODE_COUNT];                 // +0x0c..+0x26

    CRmAssassinateFilter();                     // FUN_06f9b390
    int Slot00() const override;                // LAB_06f9a400: assassinate_ship ? 2 : 3
    bool HasMissionType() const override;       // FUN_06ea1480
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;   // FUN_06f9b3f0
    CRmPathFilter* Specialize() const override; // FUN_06ea1450: null
    bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer) override; // FUN_06f9b790
    bool SupportsTextParam(int param) const override;                 // FUN_06f9ba50

    // FUN_06f9c100: the target's ship groups at a random point of a ring
    // around the objective (pre-battle or main-battle wave, the target group itself carrying
    // TargetName); +0x50 / +0x54 of the component are set at the end.
    bool FillTargetShips(RmOfferQuery const* query, CRmTargetShipComponent* targetShips,
                         float share, NpcNameParams* targetName) const;
    // FUN_06f9c410: the defensive solars (FUN_06f9bee0) and the hostile /
    // friendly ship groups of the main battle at the objective.
    bool FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships, float share,
                        CRmSolarComponent* solars, NpcNameParams* targetName) const;
    // FUN_06f9bee0: 1..3 defensive solars (type 1) at the objective; false
    // without a formation or a KillableSolars entry.
    bool FillDefensiveSolars(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    // FUN_06f9bb00: CRmDestroySolarsFilter::SpawnSolars (FUN_06f9af40)
    // without the pk modes -- every solar's +0x4d8 is 0.
    void SpawnSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

extern char const* const g_RmAssassinateNodeNames[RM_ASN_NODE_COUNT];

// Destroy-ships filter (retail 0x0c, vtable 06fbd004) and loot-item filter (retail 0x0c,
// vtable 06fbcfec): both built by FUN_06f9a270 with every flag cleared. Slots 1 and 2 are
// FUN_06ea1480 / FUN_06f9a6f0 (always false); 0, 3, 4 and 5 are the base ones. Their
// offers are created by the base CreateOffer, i.e. never.
struct CRmDestroyShipsFilter : CRmPathFilter
{
    bool HasMissionType() const override;       // FUN_06ea1480
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;   // FUN_06f9a6f0
};

struct CRmLootItemFilter : CRmPathFilter
{
    bool HasMissionType() const override;       // FUN_06ea1480
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;   // FUN_06f9a6f0
};

// ---------------------------------------------------------------------------------------
// TU63 -- the random-mission generator root. One static instance DAT_06fd3c78 (static init
// LAB_06f9d520, atexit LAB_06f9d540); its address is published in DAT_06fcf25c.
// vtable 06fbd4fc: [0] scalar deleting dtor FUN_06f9d880, [1] Load FUN_06f9ecb0
// (VignetteParams.ini), [2] Unload LAB_06f9f600, [3] BuildOffer FUN_06f9f6d0 (caller
// FUN_06ef09c0).
// ---------------------------------------------------------------------------------------
struct CRandomMissionGenerator;

// TU63 -- the generator's publishing sub-object (no storage). FUN_06f9d550 sets
// DAT_06fcf25c = this before any member; the destructor FUN_06f9fc10 (DAT_06fcf25c = 0) runs
// after the members in FUN_06f9d970 and from the unwind funclets when the ctor or dtor throws.
// A base class gives the port that ordering.
struct CRmGeneratorRegistration
{
    explicit CRmGeneratorRegistration(CRandomMissionGenerator* generator);
    ~CRmGeneratorRegistration();                // FUN_06f9fc10
};

struct CRandomMissionGenerator : private CRmGeneratorRegistration
{
    bool m_Loaded;                               // +0x04 set at the end of Load
    bool m_Linked;                               // +0x05 set at the end of FUN_06f9dd50
    unsigned int m_RootNodeID;                    // +0x08 -1 in ctor/dtor; FUN_06f9dd50
    std::vector<unsigned int> m_LeafNodeIDs;      // +0x0c (alloc byte) / +0x10..+0x18
                                                //       implemented nodes without children
    std::map<unsigned int, CRmVignetteNode> m_Nodes; // +0x1c map<node id, node>
                                                //       (insert FUN_06fa0e70, unsigned keys)

    CRandomMissionGenerator();                  // FUN_06f9d550
    virtual ~CRandomMissionGenerator();         // FUN_06f9d970 / sdtor FUN_06f9d880
    virtual void Load(INIReader* reader);      // FUN_06f9ecb0
    // Slot 2, LAB_06f9f600 (node dtor FUN_06fa58a0).
    virtual void Unload();
    // Slot 3, FUN_06f9f6d0 (called through the vtable by FUN_06ef09c0).
    virtual bool BuildOffer(RmOfferQuery const* query, CRmOffer** outOffer,
                            CRmTreePath* outPath);

    void Link();                                                      // FUN_06f9dd50
    void DisableChildren(std::vector<unsigned int> const* childIDs);  // FUN_06f9da60
    void PropagateDifficultyWindows(unsigned int nodeID);             // FUN_06f9dad0

    // Offer construction helpers of BuildOffer (slot 3 above).
    unsigned int PickOfferNode(RmOfferQuery const* query);           // FUN_06f9cb00
    bool ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID, float difficulty,
                        int offerGroup);                              // FUN_06f9d2b0
    void CollectTreePaths(std::vector<CRmTreePath>* outPaths, unsigned int nodeID,
                          CRmDifficultyWindow window, int offerGroup); // FUN_06f9cd00
    CRmTreePath* PickTreePath(std::vector<CRmTreePath>* paths);       // FUN_06f9d070
    bool BuildOfferFromPath(CRmTreePath const* path, RmOfferQuery const* query,
                            CRmOffer** outOffer);                     // FUN_06f9e9b0
    // FUN_06f9e770: the comm sequences of every node on Path go into the vignette offer's
    // General component; the holder argument is released on return.
    void BuildCommSequences(CRmTreePath const* path, RmRef<CRmOffer> offer);
    // FUN_06f9e1f0 (caller FUN_06f9e9b0): the offer text, the reward and failure texts and the
    // objective texts of every node on Path, then the objectives (FUN_06f9dee0). Source is
    // the caller's *OutOffer read before the call.
    void BuildOfferTexts(RmOfferQuery const* query, CRmTreePath const* path,
                         CRmPathFilter* filter, CRmOffer* source, CRmOffer** outOffer);
    // FUN_06f9dee0 (caller FUN_06f9e1f0): one TU61 objective per objective
    // text into the vignette offer's component maps. this and Filter are not read.
    void BuildObjectives(RmOfferQuery const* query, CRmOffer** outOffer,
                         CRmObjectiveText const* texts, CRmPathFilter* filter);
};

extern CRandomMissionGenerator* g_RandomMissionGenerator;  // DAT_06fcf25c

// ---------------------------------------------------------------------------------------
// TU63 -- voice properties (missions\voice_properties.ini and the audio\voices_*.ini files).
// DAT_06fd3d90: vector of 0x1c-byte records, static init LAB_06fa66e0, atexit FUN_06fa6710
// (record dtor FUN_06fa6d20).
// ---------------------------------------------------------------------------------------
// The gender bits of VoiceProperties::Flags ("gender = male / female" of voice_properties.ini).
enum VoiceGender : unsigned int
{
    VOICE_GENDER_MALE = 0x1,
    VOICE_GENDER_FEMALE = 0x2
};

struct VoiceProperties                             // retail 0x1c bytes
{
    unsigned int m_VoiceID;                           // +0x00 pub::GetVoiceID("voice")
    unsigned int m_Flags;                             // +0x04 gender: male 1, female 2;
                                                    //       supports_roles: combat_lev_1 0x4000,
                                                    //       combat_lev_2 0x4, combat_lev_3 0xc004,
                                                    //       scan 0x8, hail_hailee 0x10,
                                                    //       hail_dock 0x20, dockrequest_dock 0x40,
                                                    //       dockrequest_docker 0x80, behavior 0x100,
                                                    //       misc_chatter 0x200, fidget 0x400,
                                                    //       combat_dock 0x800,
                                                    //       random_mission_ship 0x1000,
                                                    //       mission_commission 0x2000
    std::map<unsigned int, int> m_PermutationCounts;  // +0x08 nickname id -> permutation count

    int GetPermutationCount(unsigned int const* nicknameID) const;              // FUN_06fa6de0
    bool SupportsRoles(unsigned int mask) const;                                // FUN_06fa6e30
};

extern std::vector<VoiceProperties> g_VoiceProperties;

void __cdecl LoadVoiceProperties(INIReader* reader);                            // FUN_06fa6760
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID);      // FUN_06fa6e50
