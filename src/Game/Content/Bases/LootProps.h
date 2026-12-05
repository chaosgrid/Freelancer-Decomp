// Loot properties (missions\lootprops.ini, [mLootProps] and [PhantomLoot]).
//
// Both loot loaders are called from the game-table loader (LoadContentGameTables,
// GameTables.cpp) with an open INI_Reader.
//
// Retail: Content.dll, TU35 (06f03fa0-06f056d0).

#pragma once

// Both loaders are called from the TU32 game-table loader FUN_06efe300 (GameTables.cpp).

#include "Common/FLIDMaker.h"

#include <vector>

class INIReader;

// [mLootProps] record, 0x1c bytes (vector DAT_06fd05ec..DAT_06fd05f8).
struct FLootProps
{
    IDString nickname;                                       // +0x00 CreateID(nickname)
    float dropChance;                                        // +0x04 drop_properties[0] * 0.01
    // +0x08..+0x18: drop_properties values 1..5, named after SpaceSupport::PrepareLoot
    // (FUN_06f5cfa0): the item count that may drop is (worth - minWorth) / worthPerUnit
    // (capped at the count; the count itself for a 0 divisor) + bonusCount, at most
    // maxCandidates and the count; each candidate drops with dropChance, at most maxDrops.
    int minWorth;                                             // +0x08 below it nothing drops
    int worthPerUnit;                                         // +0x0c
    int bonusCount;                                           // +0x10
    int maxCandidates;                                        // +0x14
    int maxDrops;                                             // +0x18
};
static_assert(sizeof(FLootProps) == 0x1c, "retail mLootProps record is 0x1c bytes");

// [PhantomLoot] record, 0x18 bytes (vector DAT_06fd05d4..DAT_06fd05e0).
struct PhantomLoot
{
    IDString nickname;                                       // +0x00 CreateID(nickname)
    int toughnessMin;                                        // +0x04 toughness_range[0]
    int toughnessMax;                                         // +0x08 toughness_range[1], -1 -> 0x7fffffff
    float percentChance;                                      // +0x0c percent_chance * 0.01
    int numToDropMin;                                         // +0x10 num_to_drop[0]
    int numToDropMax;                                         // +0x14 num_to_drop[1]
};
static_assert(sizeof(PhantomLoot) == 0x18, "retail PhantomLoot record is 0x18 bytes");

// FUN_06f04cb0: append one record per [mLootProps] section.
void __cdecl LoadLootProps(INIReader* reader);
// FUN_06f050e0: append one record per [PhantomLoot] section.
void __cdecl LoadPhantomLoot(INIReader* reader);

// FUN_06f05000: first record whose nickname is "default_commodity", or null.
FLootProps* __cdecl FindDefaultCommodityLootProps();
// FUN_06f05030: first record whose nickname is "default_equipment", or null.
FLootProps* __cdecl FindDefaultEquipmentLootProps();
// FUN_06f05060: first record whose nickname is *Nickname, or null.
FLootProps* __cdecl FindLootProps(unsigned int const* nickname);

// FUN_06f05440 (cdecl; caller SpaceSupport loot FUN_06f5cfa0 06f5d30f): every [PhantomLoot]
// record whose toughness_range holds *Toughness (signed, both ends inclusive), appended to
// Out in file order.
void __cdecl CollectPhantomLoot(int const* toughness, std::vector<PhantomLoot const*>* out);
