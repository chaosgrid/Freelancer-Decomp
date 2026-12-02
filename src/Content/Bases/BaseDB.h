// The mbases.ini database: one record per base with its factions, bar characters, rooms,
// fixtures and vendor offer counts, plus the bar offers and GF_NPC records those hold.
//
// Each base (CContentBase, in a map keyed by base id) has its [BaseFaction] list, [GF_NPC] bar
// characters, [mRoom] rooms and fixtures, and [MVendor] offer counts. The parsers of the
// GF_NPC "bribe" / "know" / "rumor" records that the characters keep are in
// BaseNpcRecords.cpp; the loader and the bar-scene code are in BaseDB.cpp.
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670) and TU22 (06ed3d90-06ed4220) for GF_NPC.

#pragma once

#include "Common/INIReader.h"      // Vector
#include "Common/Net.h"      // CommReferrable
#include "Common/FixedString.h"  // TString
#include "Core/ContentRef.h" // CContentRefObject (vtable 06fb43f8)
#include "NPCs/NpcArchetypes.h"        // NpcCharacterDesc

#include <cstdio>
#include <list>
#include <map>
#include <string>
#include <vector>

class INIReader;
struct CContentBase;
struct IDString;
struct CContentPlayerStateBase;
struct CContentPlayerState;
struct BarOffer;
struct BarCharacter;
struct CharacterEncounter;         // RtcScripts.h (TU23)
struct CSystemInfo;
class CRandomMissionLoader;         // RandomMission.h (TU47)
struct CRandomMissionData;          // RandomMission.h (TU27)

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

// ---------------------------------------------------------------------------------------
// TU17 -- bar characters (the people standing in a room while players are in it).
// ---------------------------------------------------------------------------------------

// The ref-counted offer objects a bar character carries derive from CContentRefObject
// (ContentRef.h, vtable 06fb43f8); the derived dtors reset the vptr to it
// (FUN_06ea7b90 06ea7bde).

// Bribe offer (new 0x24 in FUN_06ea8370 06ea893f, vtable 06fb443c: AddRef, Release,
// FUN_06f06eb0 empty deleting dtor).
class CBarBribeOffer : public CContentRefObject
{
public:
    int m_Price = 0;                  // +0x08 FUN_06f35b50(ftol(cost * Discount * 10))
    unsigned int m_Group = 0;         // +0x0c the bribe's reputation group
    unsigned int m_IDs[3] = {};       // +0x10 GetFactionHostileGroups (TU48 FUN_06f50e10)
    float m_Discount = 0.0f;          // +0x1c FUN_06f50ea0(rep, group, 0.6) = 0.6 - feeling
    int m_TextIDs = 0;                // +0x20 BaseNpcBribe::m_TextIDs: the mad-lib id of the
                                    // offer text (TU34 FUN_06f019c0 begin_mad_lib)
};

// A generated random mission and the loader that made it (0x20 bytes): a local of
// FUN_06ea8370, filled by TU35 FUN_06f041c0, then the body of CBarMissionOffer.
struct BarMissionOfferData
{
    CRandomMissionLoader* loader = nullptr;     // +0x00 FUN_06f4d220
    CRandomMissionData* mission = nullptr;      // +0x04 CRandomMissionLoader::CreateMission
    FixedString<24> type;                           // +0x08 the GF_NPC "misn" type

    BarMissionOfferData()
    {
        type.length = 0;
        type.data[0] = '\0';
    }
};

// Mission offer (new 0x2c in FUN_06ea8370 06ea8727, vtable 06fb43ec: AddRef, Release,
// deleting dtor over FUN_06ea7b90).
class CBarMissionOffer : public CContentRefObject
{
public:
    // Inlined in FUN_06ea8370; the copy is FUN_06eb2060. The loader's reference moves in;
    // nothing is AddRef'd.
    explicit CBarMissionOffer(BarMissionOfferData const* inData);
    // FUN_06ea7b90: a held loader gets slot 5 (the mission), Release, and is cleared.
    ~CBarMissionOffer() override;

    BarMissionOfferData m_Data;                  // +0x08
};

// {kind, object} held by a bar character (8 bytes). Kind 1 = CBarBribeOffer, 2 =
// CBarMissionOffer, 3 = BaseNpcRumor const*, 4 = BaseNpcKnow const*; only kinds 1 and 2
// are ref-counted.
enum BarOfferKind
{
    BAR_OFFER_NONE = 0,
    BAR_OFFER_BRIBE = 1,
    BAR_OFFER_MISSION = 2,
    BAR_OFFER_RUMOR = 3,
    BAR_OFFER_KNOW = 4,
};

struct BarOffer
{
    int m_Kind = BAR_OFFER_NONE;                  // +0x00
    union
    {
        CContentRefObject* object;              // kinds 1, 2
        BaseNpcRumor const* rumor;             // kind 3
        BaseNpcKnow const* know;               // kind 4
    };                                          // +0x04

    BarOffer() : object(nullptr) {}
    // FUN_06eb15b0 06eb16b7-06eb16e2 (the copy inside the character copy).
    BarOffer(BarOffer const& other);
    // FUN_06ea8cd0 (thiscall, RET 4): release the old object, copy, AddRef the new one.
    BarOffer& operator=(BarOffer const& other);
    // FUN_06ea7c30: release, then Kind = 0, Object = 0.
    ~BarOffer();

    // The shared "release kinds 1 and 2" step of FUN_06ea7c30 / FUN_06ea8cd0.
    void ReleaseObject();

    // FUN_06ea8d50 (thiscall, RET 8; caller BaseSupport msg 0x2c 06eb52c2): the player
    // accepts the offer of Character. Knowledge / bribe: false when the cash is short, else
    // pay (knowledge adds the rumor, a bribe moves the reputation and rebuilds the vendor
    // offers); mission: start it unless the group already runs one; true otherwise.
    bool Accept(CContentPlayerState* state, BarCharacter* character);
};

// Input of CContentBase::AddBarCharacter (0xb8 bytes). Ctor FUN_06ea7bf0; FUN_06eaa3e0 and
// the BasePop builder fill it from a GF_NPC.
struct BarCharacterDesc
{
    BarCharacterDesc();                // FUN_06ea7bf0

    unsigned int playerID;              // +0x00 0, session filter of the character
    unsigned int affiliation;           // +0x04 not initialised by the ctor
    int individualName;                 // +0x08 not initialised by the ctor
    Costume appearance;                 // +0x0c parts and count zeroed by the ctor
    unsigned int voice;                 // +0x40 not initialised by the ctor
    unsigned int roomID;                // +0x44 not initialised by the ctor
    int placement;                      // +0x48 -1
    FixedString<32> role;                   // +0x4c empty
    FixedString<64> fidget;                 // +0x70 empty
    IDString nickname;                 // +0xb4 cleared
};

// A bar character (0x5c bytes; value of BaseRoomState::Characters, node 0x64). Built on
// the stack by FUN_06ea9340, copied into the list by FUN_06eb15b0, destroyed by
// FUN_06ea7c80.
struct BarCharacter
{
    // FUN_06ea9340 06ea9361-06ea93af (inlined ctor, ++g_BarCharacterCount).
    BarCharacter();
    // FUN_06eb15b0: member-wise, then ++g_BarCharacterCount (06eb16e4).
    BarCharacter(BarCharacter const& other);
    BarCharacter& operator=(BarCharacter const& other) = delete;
    // FUN_06ea7c80: --g_BarCharacterCount, then the offer.
    ~BarCharacter();

    // FUN_06ea7d20 (thiscall, RET 4): pub::GF::CharacterCreate from Desc.
    void Create(BarCharacterDesc const* desc);
    // FUN_06ea7ce0 (thiscall, RET 4): destroy the old behavior, attach the new one.
    void SetBehavior(unsigned long newBehavior);
    // FUN_06ea7ef0 (thiscall, RET 4): Offer = NewOffer.
    void SetOffer(BarOffer const* newOffer);
    // FUN_06ea7ee0 (caller BaseSupport msg 0x1b 06eb4c4d).
    void CountTalk() { ++m_TalkCount; }

    int m_UseCount;                  // +0x00 1; one per player visit holding it
    unsigned long m_Behavior;         // +0x04 -1, pub::GF::CharacterBehaviorCreate handle
    int Field_0x08;                 // +0x08 left unset by the ctor (FUN_06ea9340) and Create;
                                    // only copied (FUN_06eb15b0); no reader in the port
    unsigned int m_CharacterID;       // +0x0c 0, pub::GF::CharacterCreate
    unsigned int m_RoomID;            // +0x10 0
    unsigned int m_Affiliation;       // +0x14 -1
    int m_Placement;                  // +0x18 -1
    FixedString<32> m_Role;               // +0x1c empty
    unsigned int m_PlayerID;          // +0x40 0
    int m_Gender;                     // +0x44 -1, pub::GF::GetCostumeSkeletonGender
    unsigned int m_Voice;             // +0x48 0
    IDString m_Nickname;             // +0x4c cleared
    int m_TalkCount;                  // +0x50 0; ++ by CountTalk (BaseSupport msg 0x1b);
                                    // non-zero picks the bartender scripts 0xd/0xe + 0x15
                                    // (TU34 FUN_06f01420)
    BarOffer m_Offer;                // +0x54
};

typedef std::list<BarCharacter> BarCharacterList;

// DAT_06fceec4: incremented by the inlined ctor (FUN_06ea9340, FUN_06ea9640) and by the list
// copy FUN_06eb15b0 (06eb16e4), decremented by FUN_06ea7c80. Never read.
extern int g_BarCharacterCount;

// DAT_06fcee5c (static init LAB_06ea7a60, _Multi = 0, atexit FUN_06ea7a90): scene id -> the
// base holding the scene. FUN_06ea9640 inserts (06ea96dd), FUN_06ea9fc0 erases; no reader
// in the retail listing (XREF[10]: init/atexit, 06ea96b9, 06eaa025-06eaa0cf).
extern std::map<int, CContentBase*> g_BarSceneBases;

// BaseRoomState::Locks element (0xc, node 0x14): FUN_06eac1c0 adds / counts.
struct BarPlacementLock
{
    unsigned int playerID;          // +0x00
    int placement;                  // +0x04
    int count;                      // +0x08 1 on insert, ++ on a repeat
};

// MBase +0x70 value (0x24 bytes): per-room bar state. Ctor FUN_06eacef0, copy
// FUN_06eae320, dtor FUN_06eacf80.
struct BaseRoomState
{
    std::list<BarPlacementLock> m_Locks;                     // +0x00
    BarCharacterList m_Characters;                           // +0x0c
    std::list<BarCharacterList::iterator> m_CharacterRefs;   // +0x18 one per visit

    // FUN_06eac160 (thiscall, RET 8): a Locks entry for (PlayerId, Placement).
    bool HasLock(unsigned int playerID, int placement) const;
    // FUN_06eac190 (thiscall, RET 8): a character of PlayerId on Placement.
    bool HasCharacter(unsigned int playerID, int placement) const;
    // FUN_06eac1c0 (thiscall, RET 8): ++Count of the entry, or push_back {.., .., 1}.
    void AddLock(unsigned int playerID, int placement);
    // FUN_06eac240 (thiscall, RET 0xc): the character of PlayerId whose Role matches
    // Role->Data (stricmp).
    bool FindCharacter(FixedString<32> const* role, unsigned int playerID,
                       BarCharacterList::iterator* outCharacter);
    // FUN_06eac2a0 (thiscall, RET 4): characters of PlayerId.
    int CountCharacters(unsigned int playerID) const;
};

// Element of the character encounter's +0x10 vector (0x3c bytes; CharacterEncounter,
// RtcScripts.h, TU23 loader FUN_06ed44a0 06ed4a51-06ed4ca7). The bar scene creator
// FUN_06ea9640 reads every field below; FUN_06ea94c0 / FUN_06eac2f0 compare only Role.Data
// (+4) of their KeepRoles vectors of it.
struct RTCScriptRole
{
    FixedString<32> role;               // +0x00 empty (Length 0) = no fixed character
    // +0x24: the g_SpecificNpcs value of the "actor" / "npc" nickname (CreateID); the scene
    // creator copies its costume into the character description (06ea9b6e-06ea9cb4).
    NpcCharacterDesc const* character;
    int spot;                       // +0x28 GetCharacterPlacementByName, -1 initially
    std::string fidget;             // +0x2c VC6 string, c_str() at 06ea9ce1
};

// MBase +0x98 list element (0x30 bytes, node alloc 0x38): one bar scene -- the characters an
// RTC script put into a room for one player, and the placements it locked there. Created by
// CContentBase::CreateBarScene (FUN_06ea9640), released by FUN_06eac2f0 and destroyed by
// FUN_06ea9f90 (the two vector destructors, member-wise here).
struct BarScene
{
    CContentBase* m_Base;                                 // +0x00
    int m_SceneID;                                        // +0x04 DAT_06fce2f8++
    unsigned int m_PlayerID;                              // +0x08
    unsigned int m_RoomID;                                // +0x0c
    std::vector<int> m_Placements;                        // +0x10 one AddLock each
    std::vector<BarCharacterList::iterator> m_Characters; // +0x20 one use each

    // FUN_06eac2f0 (thiscall, RET 4): unless the first character plays one of KeepRoles,
    // detach its behavior; drop one use of every character (FUN_06ea94c0) and one count of
    // every placement lock.
    void Release(std::vector<RTCScriptRole> const* keepRoles);
};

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
