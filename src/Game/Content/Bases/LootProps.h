// Loot properties (missions\lootprops.ini, [mLootProps] and [PhantomLoot]).
//
// Both loot loaders are called from the game-table loader (LoadContentGameTables,
// GameTables.cpp) with an open INI_Reader.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

#include <vector>

class INIReader;

// [mLootProps] record.
struct FLootProps
{
    IDString Nickname;                                       // CreateID(nickname)
    float DropChance;                                        // drop_properties[0] * 0.01
    // drop_properties values 1..5, named after the SpaceSupport loot code: the item count
    // that may drop is (worth - MinWorth) / WorthPerUnit (capped at the count; the count
    // itself for a 0 divisor) + BonusCount, at most MaxCandidates and the count; each
    // candidate drops with DropChance, at most MaxDrops.
    int MinWorth;                                             // below it nothing drops
    int WorthPerUnit;
    int BonusCount;
    int MaxCandidates;
    int MaxDrops;
};

// [PhantomLoot] record.
struct PhantomLoot
{
    IDString Nickname;                                       // CreateID(nickname)
    int ToughnessMin;                                        // toughness_range[0]
    int ToughnessMax;                                         // toughness_range[1], -1 -> 0x7fffffff
    float PercentChance;                                      // percent_chance * 0.01
    int NumToDropMin;                                         // num_to_drop[0]
    int NumToDropMax;                                         // num_to_drop[1]
};

// Append one record per [mLootProps] section.
void __cdecl LoadLootProps(INIReader* reader);
// Append one record per [PhantomLoot] section.
void __cdecl LoadPhantomLoot(INIReader* reader);

// First record whose nickname is "default_commodity", or null.
FLootProps* __cdecl FindDefaultCommodityLootProps();
// First record whose nickname is "default_equipment", or null.
FLootProps* __cdecl FindDefaultEquipmentLootProps();
// First record whose nickname is *nickname, or null.
FLootProps* __cdecl FindLootProps(unsigned int const* nickname);

// Caller: the SpaceSupport loot code. Every [PhantomLoot] record whose toughness_range
// holds *toughness (signed, both ends inclusive), appended to out in file order.
void __cdecl CollectPhantomLoot(int const* toughness, std::vector<PhantomLoot const*>* out);
