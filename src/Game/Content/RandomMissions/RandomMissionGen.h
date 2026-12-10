// The random-mission generator: the generator root object, the vignette node tree, the
// difficulty and money tables, the offer walk and the building of the offer.
//
// The generator root (its ctor does all RandomMissions table loads), the vignette node tree
// (VignetteParams.ini), the NpcRankToDiff / Diff2Money tables, the "all groups" enumerator,
// the solar formation pick, the offer walk (offer node, tree paths, path filters) and the
// building of the offer (the offer classes are in RandomMissionOffer.h; the voice properties
// are in Comms/Voices.h).
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionDB.h"
#include "RandomMissionRuntime.h"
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

// Random pick among the solar formations whose mandatory slot types are all in spawnTypes
// and whose mandatory + optional types cover spawnTypes. Callers:
// CRmDestroySolarsFilter::FillSolarSpawns, CRmAssassinateFilter::FillDefensiveSolars.
RmSolarFormation* __cdecl PickSolarFormation(std::vector<int> const* spawnTypes);

// The zone shown as TARGET_ZONE for position in system -- of the named zones within 1.0 of it
// (pub::System::InZones, at most 0x14) the one with the smallest radius; with none, the
// navmap grid cell (row + column * 8 + 1).
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const* position);

// ---------------------------------------------------------------------------------------
// NPC rank -> difficulty per formation size (RandomMissions\NpcRankToDiff.ini).
// ---------------------------------------------------------------------------------------
extern std::map<int, std::vector<float>> g_RmNpcRankToDifficulty;

void __cdecl LoadNpcRankToDifficulty(INIReader* reader);

// ---------------------------------------------------------------------------------------
// Difficulty -> money (RandomMissions\Diff2Money.ini, read inline by the generator ctor;
// unique insert).
// ---------------------------------------------------------------------------------------
extern std::map<float, int> g_RmDiff2Money;

unsigned int __cdecl RmDifficultyToMoney(float difficulty);

// Keep the two leading decimal digits of an amount above 100 and round the third to 0 or 5
// in the second place's unit (called by RmDifficultyToMoney).
unsigned int __cdecl RoundRmMoney(unsigned int amount);

// ---------------------------------------------------------------------------------------
// Every reputation group, collected once for "offer_group = all" / "hostile_group = all"
// (CRmVignetteParams::ParseKey). One static instance; the ctor publishes its address in
// g_RmAllGroups, the dtor clears it.
// ---------------------------------------------------------------------------------------
struct CRmAllGroupsEnumerator : public pub::Reputation::CEnumerator
{
    bool Enumerated;                           // set by the caller after EnumerateGroups
private:
    std::vector<unsigned int> m_Groups;

public:
    CRmAllGroupsEnumerator();
    ~CRmAllGroupsEnumerator();
    char Execute(unsigned int groupID) override;

    std::vector<unsigned int> const& GetGroups() const { return m_Groups; }
};

extern CRmAllGroupsEnumerator* g_RmAllGroups;

// ---------------------------------------------------------------------------------------
// Difficulty window [min, max] of a vignette node and of the tree walk.
// ---------------------------------------------------------------------------------------
struct CRmDifficultyWindow
{
private:
    float m_Min;
    float m_Max;

public:
    CRmDifficultyWindow();                      // (0, 0)
    CRmDifficultyWindow(float inMin, float inMax);
    virtual ~CRmDifficultyWindow();
    virtual bool IsInRange(float difficulty) const;
    virtual bool Overlaps(CRmDifficultyWindow const* other) const;
    virtual void Parse(INIReader* reader);
    virtual void Set(float inMin, float inMax);

    float GetMin() const { return m_Min; }
    float GetMax() const { return m_Max; }

    bool Equals(CRmDifficultyWindow const* other) const;
    void Add(CRmDifficultyWindow const* other);
};

// List of difficulty windows, held by value.
struct CRmDifficultyWindowList
{
    std::list<CRmDifficultyWindow> Windows;

    virtual ~CRmDifficultyWindowList();
    void AddUnique(CRmDifficultyWindow const* window);
    void PushBack(CRmDifficultyWindow const* window);

};

// RmOfferTextEntry::Form, the "singular" / "plural" keywords of an offer_text entry.
enum RmOfferTextForm
{
    RM_OFFER_TEXT_SINGULAR = 1,
    RM_OFFER_TEXT_PLURAL = 2,
    RM_OFFER_TEXT_DEFAULT = 3
};

// One "offer_text" line entry.
struct RmOfferTextEntry
{
    int StrID;
    int Form;                                   // RmOfferTextForm
    std::vector<int> Params;                    // g_RmTextParamNames values

    RmOfferTextEntry();
};

// "offer_text" value. No virtual dtor: the owning vector destroys the elements directly.
class IRmTextParamSource;                       // RandomMissionOffer.h (the offers)
struct CRmOfferText
{
private:
    bool m_Append;                               // "append" 1, "replace" 0
    std::vector<RmOfferTextEntry> m_Entries;

public:
    CRmOfferText();
    virtual void Parse(INIReader* reader);
    virtual bool IsEmpty() const;
    // Per entry whose Form passes (see the .cpp), a mad-lib FmtStr is appended to *out. The
    // two flags are the offer group's and the hostile group's
    // CFactionProps::SingularNickname (the only caller is
    // CRandomMissionGenerator::BuildOfferTexts).
    virtual void Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                       IRmTextParamSource* source);

    bool IsAppend() const { return m_Append; }
};

// "objective_text" values: objective -> text (signed key compare).
struct CRmObjectiveText
{
    std::map<int, CRmParamText> Texts;

    virtual char Parse(INIReader* reader, unsigned int index);
};

// One line of a comm sequence.
struct RmCommLine
{
    int Speaker;                                // g_RmCommTargetNames value, default 1
    unsigned int Length;
    char Text[0x40];                            // at most 0x3f characters

    RmCommLine();
};

// "comm_sequence" value.
struct RmCommSequence
{
    int Trigger;                                // g_RmCommTriggerNames value
    int Target;                                 // g_RmCommTargetNames value, default 1
    // The original has a float here that Parse sets to comm_sequence value 2 (1.0 on every
    // VignetteParams.ini line); nothing reads it.
    // Values 3 / 4: the conversation's delay is minDelay + (maxDelay - minDelay)
    // * rand() / 32768 (CRandomMissionGenerator::BuildCommSequences).
    float MinDelay;
    float MaxDelay;
    std::vector<RmCommLine> Lines;

    RmCommSequence();
    void Parse(INIReader* reader);
};

// Per-node parameters (copied member-wise).
struct CRmVignetteParams
{
    float Weight;                               // 0 in the ctor; 0 -> 1.0 after a node
    std::vector<CRmOfferText> OfferTexts;
    CRmObjectiveText ObjectiveText;
    CRmParamText FailureText;
    CRmParamText RewardText;
    CRmDifficultyWindow Difficulty;
    std::vector<unsigned int> OfferGroups;
    std::vector<unsigned int> HostileGroups;
    std::vector<RmCommSequence> CommSequences;
    // VIGNETTE_ZONE_* bits; default all three.
    unsigned int AllowableZoneTypes;
private:

public:
    CRmVignetteParams();
    virtual ~CRmVignetteParams();
    virtual char ParseKey(INIReader* reader);

};

// One [DecisionNode] / [DocumentationNode] / [DataNode] of VignetteParams.ini (no virtual
// dtor).
struct CRmVignetteNode
{
    IDString Nickname;                         // CreateID("nickname"/"documentation")
    unsigned int NodeID;
    std::vector<unsigned int> Parents;          // filled by CRandomMissionGenerator::Link
    std::vector<unsigned int> Children;
    bool Implemented;
    // Filled by CRandomMissionGenerator::PropagateDifficultyWindows.
    CRmDifficultyWindowList Windows;
    CRmVignetteParams Params;
    // Chance of the first child on a path (CRandomMissionGenerator::PickTreePath); -1 means
    // 1 / child count. No loader writes it.
    float FirstChildChance;

    CRmVignetteNode();
    virtual void Load(INIReader* reader);
    bool ParseCommonKey(INIReader* reader);
};

// ---------------------------------------------------------------------------------------
// Offer request. Filled by CRandomMissionLoader::FinalizeMission and checked by
// CRandomMissionGenerator::BuildOffer.
// ---------------------------------------------------------------------------------------
struct RmOfferQuery
{
    int OfferGroup;
    unsigned int EnemyGroup;
    int Reward;                                 // 0 (compared signed by BuildOffer)
    float RepReward;
    float RepHit;
    unsigned int OfferBase;
    float Difficulty;
    unsigned int ObjectiveZone;
    Vector ObjectivePos;
    unsigned int PlayerID;
    unsigned int DestSys;

    RmOfferQuery();
};

// Decision path of the vignette tree (RandomMission.h).
struct CRmTreePath;

// Random-mission offers (RandomMissionOffer.h): the base offer and the vignette offer the
// destroy-solars and assassinate filters create.
class CRmOffer;
class CRmVignetteOffer;
class CRmSolarComponent;
class CRmShipComponent;
class CRmTargetShipComponent;
struct RmKillableSolar;
struct RmSolarSpawn;

// The formation size a ship block gets (written by PickRmShipFormationSize).
struct RmShipSize
{
    float Difficulty;                           // the NpcRankToDiff entry of Count
    int Level;                                  // the NPC level
    int Count;                                  // the number of ships; 0 when none
};

// A ship block of the filters' CreateOffer and Fill functions, read by BuildRmShipGroup. The
// names say what writes and reads each field.
struct RmShipBlock
{
    unsigned char Required;                   // -> RmShipGroup::Required (pk flag)
    // BuildRmShipGroup: non-zero -> the first ship's TargetFlags = RM_RECORD_FLAG_TARGET, the
    // others' 0, and the first ship's ShipKind = RM_SHIP_KIND_BIG (its random name off,
    // TargetName = the caller's last argument).
    unsigned char HasTargetShip;
    // BuildRmShipGroup: TargetFlags = RM_RECORD_FLAG_TARGET for every ship; pk flag.
    unsigned char KillAllShips;
    unsigned char ClearPriorTargets;           // -> RmShipGroup::ClearPriorTargets
    // BuildRmShipGroup: non-zero -> the first ship carries a critical loot (PickCriticalLoot
    // of CriticalLootMode); 0 -> a bonus loot when the drop chance roll succeeds.
    unsigned char DropsCriticalLoot;
    RmShipSize Size;
    int CriticalLootMode;                       // BuildRmShipGroup critical loot (PickCriticalLoot)
    int SpawnTriggerMode;                       // -> RmShipGroup::SpawnTriggerMode
    int SpawnTriggerParam;                      // -> RmShipGroup::SpawnTriggerParam
};

// The formation size for difficulty among the class_fighter npc_ship archs of faction -- per
// NPC level 1..25 the NpcRankToDiff count whose difficulty is closest to difficulty, then a
// weighted pick by count (single-player and multiplayer weights). Nothing picked: only
// out->Count = 0.
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, unsigned int faction);

struct RmShipGroup;
struct RmLootSpawn;
struct NpcNameParams;

// size.Count ships of groupID into group->Ships, at most one per slot of the faction's
// "fighters" formation -- a class_fighter / "D<level>" npc_ship arch, named
// "Vignette_ship_%X". The first ship gets loot (when given) and the first* values, the others
// the other* values (CRmShipSpawn::TargetFlags / ShipKind). matchLevel rejects a level 0 or an
// arch more than one level off.
bool __cdecl BuildRmShips(RmShipGroup* group, unsigned int groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, int firstShipKind,
                          int otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel);

// A new ship group of the block's size in component (the offer group's when friendly, else
// the hostile group's) at *position, with an optional loot for its first ship; the result of
// BuildRmShips.
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const* position,
                              bool friendly, NpcNameParams* targetName);

// ---------------------------------------------------------------------------------------
// Path filter. CRandomMissionGenerator::BuildOfferFromPath starts with a base filter, feeds
// it every node of the chosen path and swaps it for the object Specialize returns once a
// mission type was recognised; the last filter creates the offer. Filters have no virtual
// destructor: they are freed with plain operator delete, so every filter class stays
// trivially destructible.
// ---------------------------------------------------------------------------------------
struct CRmPathFilter
{
private:
    bool m_RandomMission;                        // node "random_mission"
    bool m_DestroySolars;                        // node "destroy_solars_mission"
    bool m_Assassinate;                          // node "assassinate_mission"
    bool m_DestroyShips;                         // node "destroy_ships_mission"
    bool m_LootItem;                             // node "loot_item_mission"

public:
    CRmPathFilter();
    // Returns 0. Nothing calls it; its purpose is not known.
    virtual int Slot00() const;
    virtual bool HasMissionType() const;
    virtual bool ApplyNode(CRmVignetteNode const* node, char bit);
    virtual CRmPathFilter* Specialize() const;
    virtual bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer);
    virtual bool SupportsTextParam(int param) const;
};

// Destroy-solars filter (built by CRmPathFilter::Specialize with the base flags copied and
// its own flags cleared). Each flag is set by the path node of that name.
struct CRmDestroySolarsFilter : CRmPathFilter
{
private:
    bool m_BigSolar;                             // "big_solar"
    bool m_PkBigSolar;                           // "pk_big_solar"
    bool m_DefensiveSolars;                      // "defensive_solars"
    bool m_PkDefensiveSolars;                    // "pk_defensive_solars"
    bool m_Cavalry;                              // "cavalry"
    bool m_HostileShips;                         // "hostile_ships"
    bool m_PkHostileShips;                       // "pk_hostile_ships"
    bool m_HostileShipsAtInstallation;           // "hostile_ships_at_installation"
    bool m_HostileShipsAfter30S;                 // "hostile_ships_after_30_s"
    bool m_HostileWaves;                         // "hostile_waves"
    bool m_FriendlyShips;                        // "friendly_ships"
    bool m_FriendlyShipsAtInstallation;          // "friendly_ships_at_installation"
    bool m_FriendlyShipsAfter30S;                // "friendly_ships_after_30_s"
    bool m_FriendlyWaves;                        // "friendly_waves"

public:
    CRmDestroySolarsFilter();
    bool HasMissionType() const override;       // m_Cavalry
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;
    CRmPathFilter* Specialize() const override;
    bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer) override;
    bool SupportsTextParam(int param) const override;
    // Returns 1. Nothing calls it on a filter; its purpose is not known.
    virtual int Slot06() const;

    // The solars of the offer -- position, activation, the solar formation and a
    // KillableSolars entry per solar type; false when either is missing.
    bool FillSolarSpawns(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    // One solar per matching formation slot and entry until the entries' scaled difficulties
    // reach difficulty.
    void SpawnSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

// Destroy-solars filter after a "cavalry" node (built by
// CRmDestroySolarsFilter::Specialize with every flag cleared): HasMissionType and ApplyNode
// are always false, so no later node changes it; Specialize, CreateOffer and
// SupportsTextParam are the destroy-solars ones.
struct CRmCavalryFilter : CRmDestroySolarsFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;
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

// Assassinate filter (built by CRmPathFilter::Specialize with the base flags copied and its
// own flags cleared). m_Flags[i] is set by the path node named g_RmAssassinateNodeNames[i];
// i is an RmAssassinateNode.
struct CRmAssassinateFilter : CRmPathFilter
{
private:
    bool m_Flags[RM_ASN_NODE_COUNT];

public:
    CRmAssassinateFilter();
    int Slot00() const override;                // assassinate_ship ? 2 : 3
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;
    CRmPathFilter* Specialize() const override; // Null
    bool CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer) override;
    bool SupportsTextParam(int param) const override;

    // The target's ship groups at a random point of a ring around the objective (pre-battle
    // or main-battle wave, the target group itself carrying targetName); the component's end
    // trigger is set at the end.
    bool FillTargetShips(RmOfferQuery const* query, CRmTargetShipComponent* targetShips,
                         float share, NpcNameParams* targetName) const;
    // The defensive solars (FillDefensiveSolars) and the hostile / friendly ship groups of
    // the main battle at the objective.
    bool FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships, float share,
                        CRmSolarComponent* solars, NpcNameParams* targetName) const;
    // 1..3 defensive solars (RM_SOLAR_DEFENSIVE) at the objective; false without a formation
    // or a KillableSolars entry.
    bool FillDefensiveSolars(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    // CRmDestroySolarsFilter::SpawnSolars without the pk modes -- every solar's ModeFlag is
    // 0.
    void SpawnSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

extern char const* const g_RmAssassinateNodeNames[RM_ASN_NODE_COUNT];

// Destroy-ships filter and loot-item filter: both built by CRmPathFilter::Specialize with
// every flag cleared. HasMissionType and ApplyNode are always false; the rest are the base
// ones. Their offers are created by the base CreateOffer, i.e. never.
struct CRmDestroyShipsFilter : CRmPathFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;
};

struct CRmLootItemFilter : CRmPathFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, char bit) override;
};

// ---------------------------------------------------------------------------------------
// The random-mission generator root. One static instance; its address is published in
// g_RandomMissionGenerator.
// ---------------------------------------------------------------------------------------
struct CRandomMissionGenerator;

// The generator's publishing sub-object (no storage). The generator ctor sets
// g_RandomMissionGenerator = this before any member; the destructor (which clears it) runs
// after the members, also when the ctor or dtor throws. A base class gives that ordering.
struct CRmGeneratorRegistration
{
    explicit CRmGeneratorRegistration(CRandomMissionGenerator* generator);
    ~CRmGeneratorRegistration();
};

struct CRandomMissionGenerator : private CRmGeneratorRegistration
{
private:
    bool m_Loaded;                               // set at the end of Load
    bool m_Linked;                               // set at the end of Link
    unsigned int m_RootNodeID;                    // -1 in ctor/dtor; set by Link
    std::vector<unsigned int> m_LeafNodeIDs;      // implemented nodes without children
    std::map<unsigned int, CRmVignetteNode> m_Nodes; // node id -> node (unique insert)

public:
    CRandomMissionGenerator();
    virtual ~CRandomMissionGenerator();
    virtual void Load(INIReader* reader);
    virtual void Unload();
    // Called by CRandomMissionLoader::FinalizeMission.
    virtual bool BuildOffer(RmOfferQuery const* query, CRmOffer** outOffer,
                            CRmTreePath* outPath);

    void Link();
    void DisableChildren(std::vector<unsigned int> const* childIDs);
    void PropagateDifficultyWindows(unsigned int nodeID);

    // Offer construction helpers of BuildOffer.
    unsigned int PickOfferNode(RmOfferQuery const* query);
    bool ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID, float difficulty,
                        int offerGroup);
    void CollectTreePaths(std::vector<CRmTreePath>* outPaths, unsigned int nodeID,
                          CRmDifficultyWindow window, int offerGroup);
    CRmTreePath* PickTreePath(std::vector<CRmTreePath>* paths);
    bool BuildOfferFromPath(CRmTreePath const* path, RmOfferQuery const* query,
                            CRmOffer** outOffer);
    // The comm sequences of every node on path go into the vignette offer's General
    // component; the holder argument is released on return.
    void BuildCommSequences(CRmTreePath const* path, RmRef<CRmOffer> offer);
    // The offer text, the reward and failure texts and the objective texts of every node on
    // path, then the objectives (BuildObjectives). source is the caller's *outOffer read
    // before the call.
    void BuildOfferTexts(RmOfferQuery const* query, CRmTreePath const* path,
                         CRmPathFilter* filter, CRmOffer* source, CRmOffer** outOffer);
    // One objective per objective text into the vignette offer's component maps. this and
    // filter are not read.
    void BuildObjectives(RmOfferQuery const* query, CRmOffer** outOffer,
                         CRmObjectiveText const* texts, CRmPathFilter* filter);
};

extern CRandomMissionGenerator* g_RandomMissionGenerator;
