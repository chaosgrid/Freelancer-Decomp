// NPC ship archetypes (missions\npcships.ini, missions\npcships_test.ini, mission-ini
// [NPCShipArch]), NPC character descriptions (missions\specific_npc.ini [NPC], mbases.ini
// [GF_NPC]), mission [NPC] blocks and the space_costume value.
//
// The name part of the same translation unit is NpcNames.h.
//
// Retail: Content.dll, TU42.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

#include <map>
#include <vector>

class INIReader;

// Value of an npcships map node (node+0x10, 0x28 bytes), filled by FUN_06f32510.
struct NpcShipArch
{
    IDString Nickname;                   // +0x00 nickname (also the map key)
    unsigned int ShipArchetype;           // +0x04 shipArchetype, pub::GetShipID
    unsigned int Loadout;                 // +0x08 loadout, pub::GetLoadoutID
    IDString Pilot;                      // +0x0C pilot
    int StateGraph;                       // +0x10 state_graph, pub::StateGraph::GetStateGraph
    std::vector<unsigned int> NpcClasses; // +0x14 npc_class ids, unique, file order
    int Level;                            // +0x24 level

    // The per-section defaults (inlined in FUN_06f32510).
    NpcShipArch();

    // FUN_06f32910.
    int GetLevel() const;
};

typedef std::map<unsigned int, NpcShipArch> NpcShipArchMap;

// DAT_06fd0830: the npcships table. Constructed by the _initterm thunk
// LAB_06f32440 (FUN_06f1d4f0), destroyed by the atexit thunk FUN_06f32470.
extern NpcShipArchMap g_NpcShipArchs;

// FUN_06f32510 (cdecl): walk every header of an opened ini; each [NPCShipArch]
// section is read into one NpcShipArch and inserted under its nickname id
// (unique insert: a duplicate nickname keeps the first entry). Called with
// &g_NpcShipArchs by LoadContentGameTables and with a mission's own map by
// 06f18910.
void __cdecl LoadNpcShipArchs(INIReader* reader, NpcShipArchMap* map);

// FUN_06f32850 (cdecl); called by UnloadContentGameTables.
void __cdecl ClearNpcShipArchs();

// FUN_06f32480 (cdecl): null when absent.
NpcShipArch* __cdecl FindNpcShipArch(unsigned int const* id, NpcShipArchMap* map);

// FUN_06f324d0 (cdecl): the first entry, in key order, whose ShipArchetype is
// ShipArchetype; &value, or null.
NpcShipArch* __cdecl FindNpcShipArchByShip(unsigned int shipArchetype, NpcShipArchMap* map);

// FUN_06f31390 (cdecl): the space_costume value "head, body, accessory..." of the
// current INI_Reader line. Accessories are appended (the count is not reset). true
// when both head and body resolved.
bool __cdecl ParseSpaceCostume(Costume* outCostume, INIReader* reader);

// 0x44-byte NPC character description: a [NPC] block of missions\specific_npc.ini
// (StoryLauncher FUN_06ea6ff0) or a [GF_NPC] block of a base's mbases.ini
// (FUN_06eaa9f0 area).
struct NpcCharacterDesc
{
    Costume Appearance;        // +0x00 head/body/lefthand/righthand, accessories
    unsigned int Voice;        // +0x34 voice, pub::GetVoiceID
    int IndividualName;        // +0x38 individual_name
    unsigned int Affiliation;  // +0x3C affiliation, pub::Reputation::GetReputationGroup
    IDString Nickname;        // +0x40 nickname

    // FUN_06f32920.
    NpcCharacterDesc();

    // FUN_06f32950: one key of the current line; false for an unknown key.
    // nickname also writes OutNickname->Id.
    bool ParseValue(INIReader* reader, IDString* outNickname);

    // FUN_06f32b50.
    bool IsComplete() const;
};

typedef std::map<unsigned int, NpcCharacterDesc> NpcCharacterDescMap;

// DAT_06fd081c: the specific NPC table filled by StoryLauncher (FUN_06ea6ff0,
// missions\specific_npc.ini) and read by TU23. Constructed by the _initterm thunk
// LAB_06f32be0 (FUN_06f32ce0), destroyed by the atexit thunk FUN_06f32c10.
extern NpcCharacterDescMap g_SpecificNpcs;

// FUN_06f32b70 (cdecl): parse the rest of the current section.
bool __cdecl LoadNpcCharacterDesc(IDString* outNickname, NpcCharacterDesc* desc, INIReader* reader);

// 0x4c-byte mission [NPC] block (mission ini FUN_06eb84c0; random mission runtime).
struct MsnNpc
{
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned int Affiliation;  // +0x00 affiliation, pub::Reputation::GetReputationGroup
    int IndividualName;        // +0x04 individual_name
    IDString NpcShipArch;     // +0x08 npc_ship_arch
    // The original has an ID_String here (+0x0C) that the constructor clears; nothing reads it.
    Costume Appearance;        // +0x10 space_costume
    unsigned int Voice;        // +0x44 voice, pub::GetVoiceID
    IDString Nickname;        // +0x48 nickname

    // FUN_06f31430.
    MsnNpc();
};

// NPC name helpers. pub::Reputation::GetName fills two FmtStr (First, Second)
// whose mad-lib ids 0x3f17..0x3f24 select the name pattern; these pick the
// appended values (FmtStr::Val::Data of the Nth node) out of them. All cdecl.
struct FmtStr;

// FUN_06f322a0: true for the Second mad-lib ids that carry these values.
bool __cdecl GetSecondNameValues(FmtStr const* first, FmtStr const* second, int* outA, int* outB);

// FUN_06f32320.
bool __cdecl GetSecondNameThirdValue(FmtStr const* first, FmtStr const* second, int* out);

// FUN_06f32350.
bool __cdecl GetFirstNameValue(FmtStr const* first, FmtStr const* second, int* out);

// FUN_06f323c0.
bool __cdecl GetFirstNameLastValue(FmtStr const* first, FmtStr const* second, int* out);

// FUN_06f32420: *Out in 1..5; returns false.
bool __cdecl RollNpcNameValue(FmtStr const* first, FmtStr const* second, int* out);

// FUN_06f31470 (cdecl): read the rest of the current [NPC] section into Npc. true
// when a nickname was read.
bool __cdecl LoadMsnNpc(IDString* outNickname, MsnNpc* npc, INIReader* reader);
