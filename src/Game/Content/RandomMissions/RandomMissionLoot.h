// The random-mission loot tables: the bonus loot of a mission, the killable solars and the
// vignette critical loot, with their loaders and pickers.
//
// Every loader takes an already opened INI_Reader. Implemented in RandomMissionLoot.cpp;
// RandomMissionDB.h and RandomEncounters.h include this header.
//
// Retail: Content.dll, TU49 (06f55e20-06f56f50) and TU62 (06f94d10-06f97360).

#pragma once

#include "Common/FLIDMaker.h"

#include <map>
#include <utility>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// TU49 -- random-mission bonus loot (RandomMissions\RMLootInfo.ini).
// DAT_06fd0d2c: map<reputation group id (0xffffffff = "all"), records>, static init
// LAB_06f56040, atexit FUN_06f56070. DAT_06fd0d84: [Global] BonusLootDropChance.
// ---------------------------------------------------------------------------------------
struct RmBonusLootEntry            // retail 0x18 bytes
{
    unsigned int Archetype;     // +0x00 pub::GetEquipmentID
    int NumToDropMin;           // +0x04
    int NumToDropMax;           // +0x08 = min when the second value is empty
    float DifficultyMin;        // +0x0c
    float DifficultyMax;        // +0x10
    float Weight;               // +0x14 get_value_int converted to float
};

extern std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;
extern float g_RmBonusLootDropChance;

void __cdecl LoadRmLootInfo(INIReader* reader);                                   // FUN_06f566a0
void __cdecl LoadRmBonusLootSection(INIReader* reader);                           // FUN_06f56160
float __cdecl GetRmBonusLootDropChance();                                          // FUN_06f56150
RmBonusLootEntry const* __cdecl PickRmBonusLoot(unsigned int faction, float difficulty); // FUN_06f564d0

// Random-mission encounters, TU62 (06f94d10-06f97360): killable solars
// (RandomMissions\KillableSolars.ini) and vignette critical loot
// (RandomMissions\VignetteCriticalLoot.ini). Both loaders take an already opened INI_Reader;
// the generator ctor FUN_06f9d550 opens and closes it.

// ---------------------------------------------------------------------------------------
// TU62 -- killable solars. DAT_06fd3c20: map<nickname id, entry>, static init LAB_06f94f30
// (map ctor FUN_06f95e80), atexit FUN_06f94f60.
// ---------------------------------------------------------------------------------------
// RmKillableSolar::ZoneTypeMask bits, one per "only_allowed_in_zone_type" keyword; the
// TU63 pickers pass pub::System::GetNestedProperties' flags as the mask they must fit in.
enum RmZoneTypeBits : unsigned int
{
    RM_ZONE_ROCK = 0x40,
    RM_ZONE_DEBRIS = 0x80,
    RM_ZONE_ICE = 0x100,
    RM_ZONE_LAVA = 0x200,
    RM_ZONE_CRYSTAL = 0x800,
};

struct RmKillableSolar             // map value, retail 0x40 bytes
{
    IDString Nickname;             // +0x00 CreateID("nickname")
    int SolarType;                  // +0x04 g_RmSolarTypes value, -1 when absent/unknown
    int StringID;                   // +0x08 "string_id"
    unsigned char AnyFaction;      // +0x0c "faction = all"
    std::vector<unsigned int> Factions; // +0x10 (alloc byte) / +0x14..+0x1c reputation groups
    unsigned int ArchetypeID;       // +0x20 pub::GetNicknameId("archetype")
    unsigned int LoadoutID;         // +0x24 pub::GetLoadoutID("loadout")
    float HitpointsMin;             // +0x28
    float HitpointsMax;             // +0x2c
    float DifficultyMin;            // +0x30
    float DifficultyMax;            // +0x34
    unsigned int ZoneTypeMask;      // +0x38 RmZoneTypeBits
    int PilotChoices;               // +0x3c default 1
};

extern std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;

void __cdecl LoadKillableSolars(INIReader* reader);                                 // FUN_06f95040
RmKillableSolar* __cdecl PickKillableSolar(unsigned int faction, int solarType,
                                            unsigned int zoneTypeMask, float difficulty); // FUN_06f956c0

// ---------------------------------------------------------------------------------------
// TU62 -- vignette critical loot. DAT_06fd3c10: vector of 0x34-byte records, static init
// LAB_06f95810, atexit FUN_06f95840 (record dtor FUN_06f95ca0).
// ---------------------------------------------------------------------------------------
// The critical loot "type" words (RmCriticalLoot::Types) and the mission's CriticalLootMode
// (RmLootSpawn / CRmLootRecord, 0 = none) PickCriticalLoot matches them against.
enum RmCriticalLootMode
{
    RM_CRITICAL_LOOT_NONE = 0,
    RM_CRITICAL_LOOT_DESTROY = 1,      // "destroy"
    RM_CRITICAL_LOOT_TRACTOR = 2,      // "tractor"
    RM_CRITICAL_LOOT_RETURN = 3,       // "return"
};

struct RmCriticalLoot              // retail 0x34 bytes
{
    int WhyDesired[2];              // +0x00 / +0x04 "why_desired" (two ints)
    int Name;                       // +0x08 "name" (int)
    unsigned int ArchetypeID;       // +0x0c pub::GetEquipmentID("archetype")
    std::vector<unsigned int> Types; // +0x10 (alloc byte) / +0x14..+0x1c "type" (RmCriticalLootMode)
    unsigned char AnyFaction;      // +0x20 "faction = all"
    std::vector<unsigned int> Factions; // +0x24 (alloc byte) / +0x28..+0x30
};

extern std::vector<RmCriticalLoot> g_RmCriticalLoot;

void __cdecl LoadVignetteCriticalLoot(INIReader* reader);                           // FUN_06f95890
RmCriticalLoot* __cdecl PickCriticalLoot(unsigned int faction, unsigned int type);           // FUN_06f95cd0
