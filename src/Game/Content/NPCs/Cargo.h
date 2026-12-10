// Faction, NPC ship arch and cargo helpers: which factions own a ship line, feeling masks, and
// the cargo generator that fills an NPC ship's hold from a base market.
//
// Used by the encounter spawn path, the random missions and the system info.
//
// Retail: Content.dll.

#pragma once

#include "Common/WeightedVector.h"

#include <list>
#include <vector>

struct BaseCommodity;          // BaseDB.h
struct CContentNpcShipParams;   // ContentNpcShip.h
struct EncounterShip;          // EncounterParameters.h
struct NpcShipArch;            // NpcArchetypes.h
struct CSystemInfo;             // SystemInfo.h

// A cargo candidate of the cargo generator.
struct CargoPick
{
    unsigned int GoodID;
    unsigned int Count;     // FitCargoToHold rewrites it
    float Weight;           // the market count (1 when 0) as a float; 1.0f for the pick

    CargoPick() = default;
    // The good and count of a market entry, then the weight.
    CargoPick(BaseCommodity const* entry, float const* inWeight);
    CargoPick(unsigned int inGoodID, unsigned int inCount, float inWeight)
        : GoodID(inGoodID)
        , Count(inCount)
        , Weight(inWeight)
    {
    }
};

// Shares 80% of the cargo hold of shipArchID (pub::GetCargoHoldSize) minus the volume already
// listed among the picks by weight, turns each share into a count (share / good volume), and
// drops the picks left with none.
void __cdecl FitCargoToHold(unsigned int shipArchID, std::vector<CargoPick>* cargo);

// For every good of goods (outer) and every market entry of market with that good (inner),
// out gets {good, count, count or 1 as the weight}. out is appended to.
void __cdecl FilterCargoPicks(std::vector<unsigned int> const* goods,
                              std::vector<BaseCommodity> const* market,
                              std::vector<CargoPick>* out);

// A pick chosen by weight (rand() / 32768 of the total).
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const* picks);

// For trade-guided ships: picks the good an NPC ship carries from the markets of its guide's
// two bases and the MarketGoods of its faction, stores the pick in the guide description
// (TradeGood, ReturnGood), and fills out and params->Cargo with it fitted to the hold. The
// system argument is not read.
void __cdecl GenerateCargo(CSystemInfo* unused, CContentNpcShipParams* params,
                           std::vector<CargoPick>* out);

// The feeling masks GetFactionFeelingMask / GetVibeFeelingMask return.
enum FeelingMask
{
    FEELING_FRIENDLY = 1,   // reputation >= 0.2
    FEELING_NEUTRAL = 2,    // above -0.2
    FEELING_HOSTILE = 4     // below that (and NaN)
};

// pub::Reputation::GetReputation(fromGroup, toGroup) (group / group) >= 0.2 ->
// FEELING_FRIENDLY, > -0.2 -> FEELING_NEUTRAL, else FEELING_HOSTILE.
unsigned int __cdecl GetFactionFeelingMask(unsigned int fromGroup, unsigned int toGroup);

// The same thresholds over pub::Reputation::GetReputation(vibeHandle, group) (vibe / group).
unsigned int __cdecl GetVibeFeelingMask(unsigned int group, int vibeHandle);

// Of the total weight of factions, *outHostileFrom = the share of the factions *group is
// hostile to, *outHostileTo = the share of the factions hostile to *group; both 0 for an
// empty list.
void __cdecl GetHostileFactionShares(WeightedVector<unsigned int> const* factions,
                                     unsigned int const* group, float* outHostileFrom,
                                     float* outHostileTo);

// out = every faction group (GetFactionGroups order) whose CFactionProps npc_ship list holds
// every id of npcArchs, each once.
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const* npcArchs,
                                std::vector<unsigned int>* out);

// out = every faction group (GetFactionGroups order) with an npc_ship arch whose npc classes
// share an id with classIDs, each once.
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const* classIDs,
                                 std::vector<unsigned int>* out);

// out = every faction group with an npc_ship arch that fits ship (NpcArchFitsShipLine), each
// once.
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<unsigned int>* out);

// Every class of ship->ShipClasses is matched by arch: a ship class (FindShipClass) through
// one of its members in arch->NpcClasses; any other id through arch->NpcClasses or the arch
// ship's mission properties (g_RmShipMissionProperties).
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch);

// One of group's npc_ship archs has one of classIDs among its npc classes.
bool __cdecl FactionHasNpcClass(unsigned int group, std::vector<unsigned int> const* classIDs);

// out = group's npc_ship archs that fit ship, in npc_ship order.
void __cdecl GetFactionShipLineArchs(unsigned int group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out);

// A random npc_ship arch of group fitting ship; with level > 0 only archs within one level of
// it, or else the closest one. Null when group has no CFactionProps or nothing fits.
NpcShipArch* __cdecl PickFactionShipLineArch(unsigned int group, EncounterShip const* ship,
                                              int level);
