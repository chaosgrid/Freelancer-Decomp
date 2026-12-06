// The mbases.ini database: one record per base with its factions, bar characters, rooms,
// fixtures and vendor offer counts, plus the bar offers and GF_NPC records those hold.
//
// Each base (CContentBase, in a map keyed by base id) has its [BaseFaction] list, [GF_NPC] bar
// characters, [mRoom] rooms and fixtures, and [MVendor] offer counts. The parsers of the
// GF_NPC "bribe" / "know" / "rumor" records that the characters keep are in
// BaseNpcRecords.cpp; the loader is in BaseDB.cpp; the bar characters, offers and scenes are in
// BarCharacters.h / BarCharacters.cpp.
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670) and TU22 (06ed3d90-06ed4220) for GF_NPC.

#pragma once

#include "Common/INIReader.h"      // Vector
#include "Common/Watchable.h"
#include "Common/FixedString.h"  // TString
#include "Core/ContentRef.h" // CContentRefObject (vtable 06fb43f8)
#include "NPCs/NpcArchetypes.h"        // NpcCharacterDesc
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
struct CharacterEncounter;         // RTCScripts.h (TU23)
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// TU22 -- GF_NPC records.
// ---------------------------------------------------------------------------------------

// "bribe = group, cost, value2" (0xc bytes; vector at GF_NPC +0x54, inserted by
// FUN_06f6f3e0).
struct BaseNpcBribe
{
    int m_Cost;                   // +0x00 value 1; written before the zero test
    unsigned int m_Group;         // +0x04 value 0, pub::Reputation::GetReputationGroup
    int m_TextIDs;                // +0x08 value 2: copied into CBarBribeOffer::m_TextIDs
                                // (FUN_06ea8370), the mad-lib of the offer text.

    // FUN_06ed41c0 (thiscall, RET 4): false when the group is unknown or the cost is 0.
    bool Parse(INIReader* reader);
    // FUN_06ed4160 (thiscall, RET 4): the player's feeling towards Group (0 when the
    // query fails) is below 0.6 (DAT_06fb60ac).
    bool IsOffered(CContentPlayerStateBase const* player) const;
};

// "know = v0, v1, v2, level" (0x10 bytes; vector at GF_NPC +0x64, FUN_06f69d50).
struct BaseNpcKnow
{
    int m_Price;                  // +0x00 value 2: compared with the player's cash and
                                // appended as an int (TU34 FUN_06f01600, FUN_06f01a30)
    int m_InfoIDs;             // +0x04 value 1 (an ids number): the rumor record key, and
                                // the string of mad-lib 0x3efe (FUN_06f01a30)
    int m_OfferIDs;             // +0x08 value 0 (an ids number): the string of mad-lib
                                // 0x3efd (FUN_06f01a30)
    unsigned int m_RepLevel;      // +0x0c value 3, index into g_BaseNpcRepThresholds; picks
                                // the generic script 0x26/0x26/0x27/0x28 (FUN_06f01600)

    // FUN_06ed3fd0 (thiscall, RET 4): true when m_RepLevel < 4 (unsigned).
    bool Parse(INIReader* reader);
    // FUN_06ed3f90 (thiscall, RET 8): Feeling reaches the level's threshold and the
    // player has no rumor record for InfoIds.
    bool IsOffered(CContentPlayerState const* player, float feeling) const;
};

// "rumor" / "rumor_type2 = from stage, to stage, level, ids..." (0x2c bytes; vector at
// GF_NPC +0x74, FUN_06eae970). The caller zeroes the whole record before Parse.
struct BaseNpcRumor
{
    int m_FromStage;              // +0x00 value 0, g_ContentStageNames lookup
    int m_ToStage;                // +0x04 value 1, g_ContentStageNames lookup
    int m_RepLevel;               // +0x08 value 2, index into g_BaseNpcRepThresholds
    int m_IDs[8];                 // +0x0c values 3.. until the first empty value

    // FUN_06ed4010 (thiscall, RET 4): always true.
    bool Parse(INIReader* reader);
    // FUN_06ed4100 (thiscall, RET 8): 0 unless the player's mission number lies in
    // [FromStage, ToStage], Feeling reaches the level's threshold and the player has no
    // rumor record for Ids[0]; then 0x40 for a rumor bounded on both ends
    // (FromStage > 0 and ToStage < 0x2a), else (m_RepLevel + 1) * 5.
    int GetWeight(CContentPlayerState const* player, float feeling) const;
};

// DAT_06fce350: the feeling thresholds indexed by the know / rumor level
// (read by FUN_06ed3f90 and FUN_06ed4100).
extern float const g_BaseNpcRepThresholds[4];

// "misn = type, min, max" (0x24 bytes; vector at GF_NPC +0x44, FUN_06eae680).
struct BaseNpcMission
{
    float minDifficulty;        // +0x00 value 1, clamped to [0, 100]
    float maxDifficulty;        // +0x04 value 2, clamped to [0, 100]
    FixedString<24> type;           // +0x08 value 0
};

// One [GF_NPC] block of a base (0x94 bytes, the value of MBase +0x84). Built on the stack
// by FUN_06eaa820 (FUN_06f32920 + five vector ctors), copied by FUN_06ead190, destroyed by
// FUN_06eab000 (member-wise).
struct BaseNpc
{
    NpcCharacterDesc m_Desc;                     // +0x00 body/head/voice/affiliation...
    std::vector<BaseNpcMission> m_Missions;      // +0x44 "misn"
    std::vector<BaseNpcBribe> m_Bribes;          // +0x54 "bribe"
    std::vector<BaseNpcKnow> m_Knows;            // +0x64 "know"
    std::vector<BaseNpcRumor> m_Rumors;          // +0x74 "rumor", "rumor_type2"
    std::vector<unsigned int> m_Rooms;            // +0x84 "room", location ids

    // FUN_06ea8370 (thiscall, RET 8): pick what this character offers Player -- a
    // mission, a bribe, a rumor or a piece of knowledge, weighted 30 / 20 / max rumor
    // weight / 15. Out->Kind stays 0 when nothing applies.
    void ChooseOffer(BarOffer* out, CContentPlayerState* player) const;
};

// FUN_06ea7f60 (cdecl): every remaining value of the current [GF_NPC] section into Npc.
// true when a nickname was read and Npc->Desc.IsComplete(); FUN_06eaa820 ignores it.
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         unsigned int baseID);

// ---------------------------------------------------------------------------------------
// TU17 -- rooms and fixtures.
// ---------------------------------------------------------------------------------------

// "fixture = npc, placement, fidget, role" of an [mRoom] (new 0x78 in FUN_06eaa820,
// vtable 06fb4498 {FUN_06eacd40 AddRef, FUN_06eacd50 Release, FUN_06f06eb0 deleting dtor}:
// the CContentRefObject slots, no dtor of its own).
struct CBaseFixture : public CContentRefObject
{
    CBaseFixture();

    BaseNpc* m_Npc;                  // +0x08 value 0, the owning base's GF_NPC
    int m_Placement;                  // +0x0c value 1, pub::GF::GetCharacterPlacementByName
    FixedString<64> m_Fidget;             // +0x10 value 2 (a .thn script in the data)
    FixedString<32> m_Role;               // +0x54 value 3 ("bartender", "trader"...)
};

// The fixture list of a room: list<CBaseFixture*> holding one reference per element.
// Clear = FUN_06ed2a00 (Release every element, then erase), dtor = FUN_06eacbf0, the
// copy inside the room copy FUN_06eb1ba0 AddRefs the copied elements.
class BaseFixtureList
{
public:
    BaseFixtureList() = default;
    BaseFixtureList(BaseFixtureList const& other);
    BaseFixtureList& operator=(BaseFixtureList const& other);
    ~BaseFixtureList();

    // FUN_06f1e390 insert at end() plus the caller's AddRef (FUN_06eaa820 06eaad47).
    void Add(CBaseFixture* fixture);
    void Clear();

    std::list<CBaseFixture*> m_Fixtures;
};

// One [mRoom] (0x14 bytes; vector at MBase +0xa4, inserted by FUN_06eb04d0).
struct BaseRoom
{
    unsigned int roomID = 0;            // +0x00 "nickname", pub::GF::FindLocation
    int characterDensity = 0;           // +0x04 "character_density"
    BaseFixtureList fixtures;          // +0x08 "fixture"
};

// ---------------------------------------------------------------------------------------
// TU17 -- factions.
// ---------------------------------------------------------------------------------------

// "mission_type = type, min, max[, weight]" of a [BaseFaction] (0x28 bytes, vector at
// faction +0x14, FUN_06eaed70). The type is always "DestroyMission": value 0 is not read.
struct BaseMissionType
{
    float minDifficulty;        // +0x00 value 1
    float maxDifficulty;        // +0x04 value 2
    FixedString<24> type;           // +0x08 "DestroyMission"
    float weight;               // +0x24 value 3, 1.0 when empty
};

// One [BaseFaction] (0x28 bytes; vector at MBase +0x58, FUN_06eaf080; element dtor
// FUN_06eb2150).
struct BaseFaction
{
    unsigned int group = 0xffffffff;                // +0x00 "faction"
    std::vector<unsigned int> npcs;                 // +0x04 "npc", unique CreateID ids
    std::vector<BaseMissionType> missionTypes;     // +0x14 "mission_type"
    float weight = 0.0f;                            // +0x24 "weight", -1.0 when absent
};

// DAT_06fce379 / DAT_06fce378: .data bytes initialised to 1 and never written; a
// [BaseFaction] mission_type is kept only when the flag of the current game mode is set
// (FUN_06eab350, FUN_06ea8370).
extern bool g_BaseMissionTypesInSinglePlayer;
extern bool g_BaseMissionTypesInMultiplayer;

// Element of the market lists CContentBase::GetCommoditiesForSale / GetCommoditiesInDemand
// build (8 bytes; the VC6 insert FUN_06f96770 copies both dwords). Consumer: the TU44
// cargo generator FUN_06f36050 (Cargo.cpp).
struct BaseCommodity
{
    unsigned int goodID;        // +0x00
    // +0x04: 1 for a good for sale; pub::Market::GetMinInventory for a good in demand.
    unsigned int count;
};

// MBase, the value of DAT_06fcee70 (0xb4 bytes). Derives from CommReferrable without
// slots of its own (vtable 06fb4484 = the three CommReferrable import thunks). Ctor
// FUN_06ea8f80, copy FUN_06ead3e0, destruction FUN_06eabcf0 (pair dtor), all member-wise.
struct CContentBase : public CCommReferrable
{
    // FUN_06ea8f80 (thiscall, RET 4).
    explicit CContentBase(unsigned int const* inBaseID);

    unsigned int GetBaseID() const { return m_BaseID; }
    unsigned int GetLocalFaction() const { return m_LocalFaction; }
    std::vector<BaseFaction> const& GetFactions() const { return m_Factions; }
    int GetVendorOffersMin() const { return m_VendorOffersMin; }
    int GetVendorOffersMax() const { return m_VendorOffersMax; }
    std::map<unsigned int, BaseNpc> const& GetNpcs() const { return m_Npcs; }

private:
    unsigned int m_BaseID;                                // +0x48
    int m_Diff = 10;                                      // +0x4c [mBase] "diff"
    int m_LoadCount = 0;                                  // +0x50 FUN_06eaa820 runs once
    unsigned int m_LocalFaction = 0xffffffff;             // +0x54 [mBase] "local_faction"
    std::vector<BaseFaction> m_Factions;                 // +0x58 [BaseFaction]
    int m_VendorOffersMin = 0;                            // +0x68 [MVendor] num_offers[0]
    int m_VendorOffersMax = 0;                            // +0x6c [MVendor] num_offers[1]
    std::map<unsigned int, BaseRoomState> m_RoomStates;  // +0x70 key = room id
    std::map<unsigned int, BaseNpc> m_Npcs;              // +0x84 [GF_NPC], key = nickname id
    std::list<BarScene> m_BarScenes;                     // +0x98 CreateBarScene appends
    std::vector<BaseRoom> m_Rooms;                       // +0xa4 [mRoom]

public:
    // FUN_06eaa820 (thiscall, RET 4): the rest of this base's mbases.ini section
    // ([MVendor], [GF_NPC], [mRoom] up to the next [mBase]), once per base.
    void Load(INIReader* reader);
    // FUN_06eab1c0: the last of the Load references drops the room states, the rooms and
    // the GF_NPC records (BaseSupport 06eb4dd8).
    void Unload();
    // FUN_06eab350 (thiscall, RET 4): the [mBase] values and the [BaseFaction] sections
    // that follow it.
    void LoadFactions(INIReader* reader);
    // FUN_06eac110 (thiscall, RET 4): m_RoomStates.find(*RoomId) -> &value, or null.
    BaseRoomState* FindRoomState(unsigned int const* roomID);

    // FUN_06ea9340 (thiscall, RET 8): create the character, put it at the front of its
    // room's list (the room state is created on demand) and return it.
    BarCharacterList::iterator AddBarCharacter(BarCharacterDesc const* desc);
    // FUN_06ea94c0 (thiscall, RET 0xc): drop one use of Character; at zero -- unless its
    // Role equals the Data of one of KeepRoles -- destroy it and erase it from its room.
    // Unused is never read.
    void RemoveBarCharacter(int unused, BarCharacterList::iterator character,
                            std::vector<RTCScriptRole> const* keepRoles);
    // FUN_06ea9640 (thiscall, RET 0xc; caller TU21 FMissionScript::StartRtcScript
    // FUN_06eb8a20): a new scene id (DAT_06fce2f8++) registered in g_BarSceneBases; the
    // script's room gets a lock per reserved spot and one character per role (an existing
    // one of the same Role and PlayerId is reused), the first of which gets a behavior built
    // from the script (pub::GF::CharacterBehaviorCreate, the third argument its +0x220) while
    // the others without an offer lose theirs; the scene is appended to m_BarScenes. Returns
    // the scene id.
    int CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                       unsigned int controllerID);
    // FUN_06ea9fc0 (thiscall, RET 8): release and erase the first scene SceneId (callers
    // TU21 06eb8bbe, 06eb9f35, 06eba62b, 06eba9db), then erase SceneId from
    // g_BarSceneBases whether or not a scene was found.
    void RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles);
    // FUN_06ea95e0 (thiscall, RET 0xc): the character with this pub::GF id, and its room.
    bool FindBarCharacter(BarCharacterList::iterator* outCharacter,
                          BaseRoomState** outRoomState, unsigned int characterID);
    // FUN_06ea9310: m_SystemInfo of the base's system (pub::GetSystem), null on failure.
    CSystemInfo* GetSystemInfo() const;
    // FUN_06eaa3e0 (thiscall, RET 4): GameSupport msg 1 -- one character per room fixture
    // for this player, each with an offer and a script.
    void OnPlayerEnter(unsigned int playerID);
    // FUN_06eaa790 (thiscall, RET 4): GameSupport msg 2 -- drop the player's visits.
    void OnPlayerExit(unsigned int playerID);
    // FUN_06eac4d0 (thiscall, RET 4): nickname id and position of the first object of the
    // base's system whose dock_with is this base (0 when none). Callers TU27 06ef1cff,
    // TU61 06f8fbb4.
    unsigned int FindDockObject(Vector* outPosition) const;
    // FUN_06eac2c0 (thiscall, RET 4): character_density of a room, 0 when not listed.
    int GetRoomDensity(unsigned int roomID) const;
    // FUN_06eaa0f0 (thiscall, RET 4; callers TU44 06f3612e / 06f365fc / 06f369f8): Out gets {good, 1} for every commodity pub::Market sells at BaseId; with none,
    // Out is emptied (otherwise appended to).
    void GetCommoditiesForSale(std::vector<BaseCommodity>* out) const;
    // FUN_06eaa250 (thiscall, RET 4; callers TU44 06f361f0 / 06f3639b / 06f36a92): Out gets {good, pub::Market::GetMinInventory} for every commodity in demand
    // at BaseId; with none, Out is emptied (otherwise appended to).
    void GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const;
    // FUN_06eab770 (thiscall, RET 4; callers TU53 06f6cb51, TU37 06f06260 / 06f06300): the
    // first [BaseFaction] of Group, or null.
    BaseFaction* FindFaction(unsigned int group);
};

// FUN_06eac0c0 (cdecl): DAT_06fcee70.find(*BaseId) -> &value, or null.
CContentBase* FindContentBaseInfo(unsigned int const* baseID);
// FUN_06eab790 (cdecl): one record per pub::NextBaseID base, then missions\mBases.ini.
void __cdecl BuildContentBases();
// FUN_06eabf40 (cdecl): GameSupport message 0x40 -- rebuild the table, then the
// [DynBaseInfo] sections of the save.
void __cdecl LoadDynBaseInfo(INIReader* reader);
// FUN_06eabe80 (cdecl): empty the table (UnloadContentGameTables).
void __cdecl UnloadContentBases();
// FUN_06eac090 (cdecl): GameSupport message 0x41 -- walks the table and writes nothing.
void __cdecl SaveContentBases(FILE* file);
