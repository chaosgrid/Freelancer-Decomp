// NPC ship archetypes (missions\npcships.ini, missions\npcships_test.ini, mission-ini
// [NPCShipArch]), NPC character descriptions (missions\specific_npc.ini [NPC], mbases.ini
// [GF_NPC]), mission [NPC] blocks and the space_costume value.
//
// The NPC name builder is in NpcNames.h.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

#include <map>
#include <vector>

class INIReader;

// Value of an npcships map node, filled by LoadNpcShipArchs.
struct NpcShipArch
{
    IDString Nickname;                   // nickname (also the map key)
    unsigned int ShipArchetype;           // ship_archetype, pub::GetShipID
    unsigned int Loadout;                 // loadout, pub::GetLoadoutID
    IDString Pilot;                      // pilot
    int StateGraph;                       // state_graph, pub::StateGraph::GetStateGraph
    std::vector<unsigned int> NpcClasses; // npc_class ids, unique, file order
    int Level;                            // level

    // The per-section defaults.
    NpcShipArch();

    int GetLevel() const;
};

typedef std::map<unsigned int, NpcShipArch> NpcShipArchMap;

// The npcships table.
extern NpcShipArchMap g_NpcShipArchs;

// Walk every header of an opened ini; each [NPCShipArch] section is read into one
// NpcShipArch and inserted under its nickname id (unique insert: a duplicate nickname keeps
// the first entry). Called with &g_NpcShipArchs by LoadContentGameTables and with a
// mission's own map by the mission loader.
void __cdecl LoadNpcShipArchs(INIReader* reader, NpcShipArchMap* map);

// Called by UnloadContentGameTables.
void __cdecl ClearNpcShipArchs();

// Null when absent.
NpcShipArch* __cdecl FindNpcShipArch(unsigned int const* id, NpcShipArchMap* map);

// The first entry, in key order, whose ShipArchetype is
// shipArchetype; &value, or null.
NpcShipArch* __cdecl FindNpcShipArchByShip(unsigned int shipArchetype, NpcShipArchMap* map);

// The space_costume value "head, body, accessory..." of the
// current INIReader line. Accessories are appended (the count is not reset). true
// when both head and body resolved.
bool __cdecl ParseSpaceCostume(Costume* outCostume, INIReader* reader);

// NPC character description: a [NPC] block of missions\specific_npc.ini (StoryLauncher) or a
// [GF_NPC] block of a base's mbases.ini.
struct NpcCharacterDesc
{
    Costume Appearance;        // head/body/lefthand/righthand, accessories
    unsigned int Voice;        // voice, pub::GetVoiceID
    int IndividualName;        // individual_name
    unsigned int Affiliation;  // affiliation, pub::Reputation::GetReputationGroup
    IDString Nickname;        // nickname

    NpcCharacterDesc();

    // One key of the current line; false for an unknown key.
    // nickname also writes outNickname->ID.
    bool ParseValue(INIReader* reader, IDString* outNickname);

    bool IsComplete() const;
};

typedef std::map<unsigned int, NpcCharacterDesc> NpcCharacterDescMap;

// The specific NPC table filled by StoryLauncher (missions\specific_npc.ini).
extern NpcCharacterDescMap g_SpecificNpcs;

// Parse the rest of the current section.
bool __cdecl LoadNpcCharacterDesc(IDString* outNickname, NpcCharacterDesc* desc, INIReader* reader);

// Mission [NPC] block (mission ini; random mission runtime).
struct MsnNpc
{
    // Unused members of the original are left out; the note below marks them.
    unsigned int Affiliation;  // affiliation, pub::Reputation::GetReputationGroup
    int IndividualName;        // individual_name
    IDString NpcShipArch;     // npc_ship_arch
    // The original has an IDString here that the constructor clears; nothing reads it.
    Costume Appearance;        // space_costume
    unsigned int Voice;        // voice, pub::GetVoiceID
    IDString Nickname;        // nickname

    MsnNpc();
};

// The NPC name patterns (resources.dll mad libs) BuildNpcName writes into a name's two FmtStr.
// "Lone" is a formation of one ship, "fighter" a fighter or freighter, a "large ship" any other
// type; FIRST patterns hold the formation name, the others the pilot or hull name.
enum NpcNamePattern
{
    NPC_NAME_LONE_FIGHTER_FIRST = 0x3f17,      // group, name word, designation, number
    NPC_NAME_LONE_FIGHTER = 0x3f18,            // rank, first name, last name
    NPC_NAME_LONE_LARGE_SHIP_FIRST = 0x3f19,   // group, name word, designation, number
    NPC_NAME_LONE_LARGE_SHIP = 0x3f1a,         // ship name, large ship designation, name
    NPC_NAME_LARGE_SHIP_FIRST = 0x3f1b,        // group, name word, designation, number
    NPC_NAME_LARGE_SHIP = 0x3f1c,              // ship name, large ship designation, name
    NPC_NAME_ESCORT_FIRST = 0x3f1d,            // group, name word, designation, number
    NPC_NAME_ESCORT = 0x3f1e,                  // NPC_NAME_ESCORT_WORD, escort number, rank, last name
    NPC_NAME_ESCORT_WORD = 0x3f1f,             // "Escort"
    NPC_NAME_LEADER_FIRST = 0x3f20,            // group, name word, designation, number
    NPC_NAME_LEADER = 0x3f21,                  // rank, first name, last name
    NPC_NAME_RANKED_PILOT = 0x3f22,            // rank, first name, last name
    NPC_NAME_PILOT = 0x3f23,                   // first name, last name
    NPC_NAME_NAMED_LEADER_FIRST = 0x3f24,      // group, designation, number
};

// NPC name helpers. pub::Reputation::GetName fills two FmtStr (first, second)
// whose mad-lib ids (NpcNamePattern) select the name pattern; these pick the
// appended values (FmtStr::Val::Value of the Nth node) out of them.
struct FmtStr;

// True for the second mad-lib ids that carry these values.
bool __cdecl GetSecondNameValues(FmtStr const* first, FmtStr const* second, int* outA, int* outB);

bool __cdecl GetSecondNameThirdValue(FmtStr const* first, FmtStr const* second, int* out);

bool __cdecl GetFirstNameValue(FmtStr const* first, FmtStr const* second, int* out);

bool __cdecl GetFirstNameLastValue(FmtStr const* first, FmtStr const* second, int* out);

// *out in 1..5; returns false.
bool __cdecl RollNpcNameValue(FmtStr const* first, FmtStr const* second, int* out);

// Read the rest of the current [NPC] section into npc. true
// when a nickname was read.
bool __cdecl LoadMsnNpc(IDString* outNickname, MsnNpc* npc, INIReader* reader);
