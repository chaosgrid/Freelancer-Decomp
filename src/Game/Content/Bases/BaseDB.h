// The mbases.ini database: one record per base with its factions, bar characters, rooms,
// fixtures and vendor offer counts, plus the bar offers and GF_NPC records those hold.
//
// Each base (CContentBase, in a map keyed by base id) has its [BaseFaction] list, [GF_NPC] bar
// characters, [mRoom] rooms and fixtures, and [MVendor] offer counts. The parsers of the
// GF_NPC "bribe" / "know" / "rumor" records that the characters keep are in
// BaseNpcRecords.cpp; the loader is in BaseDB.cpp; the bar characters, offers and scenes are in
// BarCharacters.h / BarCharacters.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/Watchable.h"
#include "Common/FixedString.h"
#include "Core/ContentRef.h"
#include "NPCs/NpcArchetypes.h"
#include "BarCharacters.h"     // BaseRoomState, BarScene, BarCharacterDesc (CContentBase members)

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct CContentBase;
struct IDString;
struct CContentPlayerStateBase;
struct CContentPlayerState;
struct BarOffer;
struct CharacterEncounter;         // RTCScripts.h
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// GF_NPC records.
// ---------------------------------------------------------------------------------------

// "bribe = group, cost, value2" of a [GF_NPC].
struct BaseNpcBribe
{
    int Cost;                   // value 1; written before the zero test
    unsigned int Group;         // value 0, pub::Reputation::GetReputationGroup
    // Value 2: copied into CBarBribeOffer::TextIDs, the mad-lib of the offer text.
    int TextIDs;

    // False when the group is unknown or the cost is 0.
    bool Parse(INIReader* reader);
    // The player's feeling towards Group (0 when the query fails) is below 0.6.
    bool IsOffered(CContentPlayerStateBase const* player) const;
};

// "know = v0, v1, v2, level" of a [GF_NPC].
struct BaseNpcKnow
{
    // Value 2: compared with the player's cash and appended to the offer text as an int.
    int Price;
    // Value 1 (an ids number): the rumor record key, and the string of mad-lib 0x3efe.
    int InfoIDs;
    // Value 0 (an ids number): the string of mad-lib 0x3efd.
    int OfferIDs;
    // Value 3, index into g_BaseNpcRepThresholds; picks the generic script
    // GSEG_F03AR/GSEG_F03AR/GSEG_F03BR/GSEG_F03CR.
    unsigned int RepLevel;

    // True when RepLevel < 4 (unsigned).
    bool Parse(INIReader* reader);
    // feeling reaches the level's threshold and the player has no rumor record for InfoIDs.
    bool IsOffered(CContentPlayerState const* player, float feeling) const;
};

// "rumor" / "rumor_type2 = from stage, to stage, level, ids..." of a [GF_NPC]. The caller
// zeroes the whole record before Parse.
struct BaseNpcRumor
{
    int FromStage;              // value 0, g_ContentStageNames lookup
    int ToStage;                // value 1, g_ContentStageNames lookup
    int RepLevel;               // value 2, index into g_BaseNpcRepThresholds
    int IDs[8];                 // values 3.. until the first empty value

    // Always true.
    bool Parse(INIReader* reader);
    // 0 unless the player's mission number lies in [FromStage, ToStage], feeling reaches
    // the level's threshold and the player has no rumor record for IDs[0]; then 0x40 for a
    // rumor bounded on both ends (FromStage > 0 and ToStage < 0x2a), else
    // (RepLevel + 1) * 5.
    int GetWeight(CContentPlayerState const* player, float feeling) const;
};

// The feeling thresholds indexed by the know / rumor level.
extern float const g_BaseNpcRepThresholds[4];

// "misn = type, min, max" of a [GF_NPC].
struct BaseNpcMission
{
    float MinDifficulty;        // value 1, clamped to [0, 100]
    float MaxDifficulty;        // value 2, clamped to [0, 100]
    FixedString<24> Type;           // value 0
};

// One [GF_NPC] block of a base: the character description and its mission, bribe, know
// and rumor offers.
struct BaseNpc
{
    NpcCharacterDesc Desc;                     // body/head/voice/affiliation...
    std::vector<BaseNpcMission> Missions;      // "misn"
    std::vector<BaseNpcBribe> Bribes;          // "bribe"
    std::vector<BaseNpcKnow> Knows;            // "know"
    std::vector<BaseNpcRumor> Rumors;          // "rumor", "rumor_type2"
    std::vector<unsigned int> Rooms;            // "room", location ids

    // Pick what this character offers player -- a mission, a bribe, a rumor or a piece of
    // knowledge, weighted 30 / 20 / max rumor weight / 15. out->Kind stays BAR_OFFER_NONE
    // when nothing applies.
    void ChooseOffer(BarOffer* out, CContentPlayerState* player) const;
};

// Every remaining value of the current [GF_NPC] section into npc. True when a nickname was
// read and npc->Desc.IsComplete(); CContentBase::Load leaves the npc out otherwise.
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         unsigned int baseID);

// ---------------------------------------------------------------------------------------
// Rooms and fixtures.
// ---------------------------------------------------------------------------------------

// "fixture = npc, placement, fidget, role" of an [mRoom]. Uses the CContentRefObject
// reference count; no destructor of its own.
struct CBaseFixture : public CContentRefObject
{
    CBaseFixture();

    BaseNpc* Npc;                  // value 0, the owning base's GF_NPC
    int Placement;                  // value 1, pub::GF::GetCharacterPlacementByName
    FixedString<64> Fidget;             // value 2 (a .thn script in the data)
    FixedString<32> Role;               // value 3 ("bartender", "trader"...)
};

// The fixture list of a room: list<CBaseFixture*> holding one reference per element.
// Clear releases every element, then erases them; the copy AddRefs the copied elements.
class BaseFixtureList
{
public:
    BaseFixtureList() = default;
    BaseFixtureList(BaseFixtureList const& other);
    BaseFixtureList& operator=(BaseFixtureList const& other);
    ~BaseFixtureList();

    // Insert at end() plus an AddRef.
    void Add(CBaseFixture* fixture);
    void Clear();

    std::list<CBaseFixture*> Fixtures;
};

// One [mRoom].
struct BaseRoom
{
    unsigned int RoomID = 0;            // "nickname", pub::GF::FindLocation
    int CharacterDensity = 0;           // "character_density"
    BaseFixtureList Fixtures;          // "fixture"
};

// ---------------------------------------------------------------------------------------
// Factions.
// ---------------------------------------------------------------------------------------

// "mission_type = type, min, max[, weight]" of a [BaseFaction]. The type is always
// "DestroyMission": value 0 is not read.
struct BaseMissionType
{
    float MinDifficulty;        // value 1
    float MaxDifficulty;        // value 2
    FixedString<24> Type;           // "DestroyMission"
    float Weight;               // value 3, 1.0 when empty
};

// One [BaseFaction].
struct BaseFaction
{
    unsigned int Group = 0xffffffff;                // "faction"
    std::vector<unsigned int> Npcs;                 // "npc", unique CreateID ids
    std::vector<BaseMissionType> MissionTypes;     // "mission_type"
    float Weight = 0.0f;                            // "weight", -1.0 when absent
};

// Initialised to true and never written; a [BaseFaction] mission_type is kept only when the
// flag of the current game mode is set (CContentBase::LoadFactions, BaseNpc::ChooseOffer).
extern bool g_BaseMissionTypesInSinglePlayer;
extern bool g_BaseMissionTypesInMultiplayer;

// Element of the market lists CContentBase::GetCommoditiesForSale / GetCommoditiesInDemand
// build. Consumer: the cargo generator (Cargo.cpp).
struct BaseCommodity
{
    unsigned int GoodID;
    // 1 for a good for sale; pub::Market::GetMinInventory for a good in demand.
    unsigned int Count;
};

// The content record of one base, in the base table keyed by base id: its mbases.ini data,
// its bar room states and its bar scenes. Derives from CCommReferrable without virtual
// functions of its own.
struct CContentBase : public CCommReferrable
{
    explicit CContentBase(unsigned int const* inBaseID);


    unsigned int BaseID;
    int Diff = 10;                                      // [mBase] "diff"
    int LoadCount = 0;                                  // Load reads the section once
    unsigned int LocalFaction = 0xffffffff;             // [mBase] "local_faction"
    std::vector<BaseFaction> Factions;
    int VendorOffersMin = 0;                            // [MVendor] num_offers[0]
    int VendorOffersMax = 0;                            // [MVendor] num_offers[1]
    std::map<unsigned int, BaseRoomState> RoomStates;  // key = room id
    std::map<unsigned int, BaseNpc> Npcs;              // [GF_NPC], key = nickname id
    std::list<BarScene> BarScenes;                     // CreateBarScene appends
    std::vector<BaseRoom> Rooms;

    // The rest of this base's mbases.ini section ([MVendor], [GF_NPC], [mRoom] up to the
    // next [mBase]), once per base.
    void Load(INIReader* reader);
    // The last of the Load references drops the room states, the rooms and the GF_NPC
    // records.
    void Unload();
    // The [mBase] values and the [BaseFaction] sections that follow it.
    void LoadFactions(INIReader* reader);
    // RoomStates.find(*roomID) -> &value, or null.
    BaseRoomState* FindRoomState(unsigned int const* roomID);

    // Create the character, put it at the front of its room's list (the room state is
    // created on demand) and return it.
    BarCharacterList::iterator AddBarCharacter(BarCharacterDesc const* desc);
    // Drop one use of character; at zero -- unless its Role equals the Data of one of
    // keepRoles -- destroy it and erase it from its room. unused is never read.
    void RemoveBarCharacter(int unused, BarCharacterList::iterator character,
                            std::vector<RTCScriptRole> const* keepRoles);
    // Called by CMissionScript::StartRTCScript: a new scene id registered in
    // g_BarSceneBases; the script's room gets a lock per reserved spot and one character per
    // role (an existing one of the same Role and PlayerID is reused), the first of which
    // gets a behavior built from the script (pub::GF::CharacterBehaviorCreate) while the
    // others without an offer lose theirs; the scene is appended to BarScenes. Returns the
    // scene id.
    int CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                       unsigned int controllerID);
    // Release and erase the first scene sceneID, then erase sceneID from g_BarSceneBases
    // whether or not a scene was found.
    void RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles);
    // The character with this pub::GF id, and its room.
    bool FindBarCharacter(BarCharacterList::iterator* outCharacter,
                          BaseRoomState** outRoomState, unsigned int characterID);
    // The CSystemInfo of the base's system (pub::GetSystem), null on failure.
    CSystemInfo* GetSystemInfo() const;
    // GameSupport BASE_ENTER -- one character per room fixture for this player, each with an
    // offer and a script.
    void OnPlayerEnter(unsigned int playerID);
    // GameSupport BASE_EXIT -- drop the player's visits.
    void OnPlayerExit(unsigned int playerID);
    // Nickname id and position of the first object of the base's system whose dock_with is
    // this base (0 when none).
    unsigned int FindDockObject(Vector* outPosition) const;
    // character_density of a room, 0 when not listed.
    int GetRoomDensity(unsigned int roomID) const;
    // out gets {good, 1} for every commodity pub::Market sells at BaseID; with none, out is
    // emptied (otherwise appended to).
    void GetCommoditiesForSale(std::vector<BaseCommodity>* out) const;
    // out gets {good, pub::Market::GetMinInventory} for every commodity in demand at
    // BaseID; with none, out is emptied (otherwise appended to).
    void GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const;
    // The first [BaseFaction] of group, or null.
    BaseFaction* FindFaction(unsigned int group);
};

// The base table's record of *baseID, or null.
CContentBase* FindContentBaseInfo(unsigned int const* baseID);
// One record per pub::NextBaseID base, then missions\mBases.ini.
void __cdecl BuildContentBases();
// GameSupport LOAD_GAME -- rebuild the table, then the [DynBaseInfo] sections of the save.
void __cdecl LoadDynBaseInfo(INIReader* reader);
// Empty the table (UnloadContentGameTables).
void __cdecl UnloadContentBases();
// GameSupport SAVE_GAME -- walks the table and writes nothing.
void __cdecl SaveContentBases(FILE* file);
