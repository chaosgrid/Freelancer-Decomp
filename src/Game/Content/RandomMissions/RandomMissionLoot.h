// The random-mission loot tables: the bonus loot of a mission, the killable solars and the
// vignette critical loot, with their loaders and pickers.
//
// Every loader takes an already opened INI_Reader. Implemented in RandomMissionLoot.cpp;
// RandomMissionDB.h and RandomEncounters.h include this header.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

#include <map>
#include <utility>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// Random-mission bonus loot (RandomMissions\RMLootInfo.ini): g_RmBonusLoot maps a reputation
// group id (0xffffffff = "all") to its records; g_RmBonusLootDropChance is
// [Global] BonusLootDropChance.
// ---------------------------------------------------------------------------------------
struct RmBonusLootEntry
{
    unsigned int Archetype;     // pub::GetEquipmentID
    int NumToDropMin;
    int NumToDropMax;           // = min when the second value is empty
    float DifficultyMin;
    float DifficultyMax;
    float Weight;               // GetValueInt converted to float
};

extern std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;
extern float g_RmBonusLootDropChance;

void __cdecl LoadRmLootInfo(INIReader* reader);
void __cdecl LoadRmBonusLootSection(INIReader* reader);
float __cdecl GetRmBonusLootDropChance();
RmBonusLootEntry const* __cdecl PickRmBonusLoot(unsigned int faction, float difficulty);

// Random-mission encounters: killable solars (RandomMissions\KillableSolars.ini) and vignette
// critical loot (RandomMissions\VignetteCriticalLoot.ini). Both loaders take an already opened
// INIReader; the generator ctor opens and closes it.

// ---------------------------------------------------------------------------------------
// Killable solars: g_RmKillableSolars maps a nickname id to its entry.
// ---------------------------------------------------------------------------------------
// RmKillableSolar::ZoneTypeMask bits, one per "only_allowed_in_zone_type" keyword; the
// generator's pickers pass pub::System::GetNestedProperties' flags as the mask they must fit
// in.
enum RmZoneTypeBits : unsigned int
{
    RM_ZONE_ROCK = 0x40,
    RM_ZONE_DEBRIS = 0x80,
    RM_ZONE_ICE = 0x100,
    RM_ZONE_LAVA = 0x200,
    RM_ZONE_CRYSTAL = 0x800,
};

struct RmKillableSolar
{
    IDString Nickname;             // CreateID("nickname")
    int SolarType;                  // g_RmSolarTypes value, -1 when absent/unknown
    int StringID;                   // "string_id"
    unsigned char AnyFaction;      // "faction = all"
    std::vector<unsigned int> Factions; // reputation groups
    unsigned int ArchetypeID;       // pub::GetNicknameID("archetype")
    unsigned int LoadoutID;         // pub::GetLoadoutID("loadout")
    float HitpointsMin;
    float HitpointsMax;
    float DifficultyMin;
    float DifficultyMax;
    unsigned int ZoneTypeMask;      // RmZoneTypeBits
    int PilotChoices;               // default 1
};

extern std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;

void __cdecl LoadKillableSolars(INIReader* reader);
RmKillableSolar* __cdecl PickKillableSolar(unsigned int faction, int solarType,
                                            unsigned int zoneTypeMask, float difficulty);

// ---------------------------------------------------------------------------------------
// Vignette critical loot: g_RmCriticalLoot holds the records.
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

struct RmCriticalLoot
{
    int WhyDesired[2];              // "why_desired" (two ints)
    int Name;                       // "name" (int)
    unsigned int ArchetypeID;       // pub::GetEquipmentID("archetype")
    std::vector<unsigned int> Types; // "type" (RmCriticalLootMode)
    unsigned char AnyFaction;      // "faction = all"
    std::vector<unsigned int> Factions;
};

extern std::vector<RmCriticalLoot> g_RmCriticalLoot;

void __cdecl LoadVignetteCriticalLoot(INIReader* reader);
RmCriticalLoot* __cdecl PickCriticalLoot(unsigned int faction, unsigned int type);
