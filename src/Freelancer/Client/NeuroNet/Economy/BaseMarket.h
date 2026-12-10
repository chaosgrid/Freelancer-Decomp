// The market of the base the player is at, as the client keeps it: a map from good id to
// ClientMarketGood (the base's stock entry and a random price scale), with the price, category
// and buy / sell queries the NeuroNet dealers use.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#pragma once

// Every loaded base's runtime (see LocationController.cpp) carries a std::map from good id to
// ClientMarketGood, filled by ClientMarketFill from the base's BaseData market with a random
// price scale. GetClientLocationBaseMarket hands out its address; the functions below work on it.

#include "Common/BaseData.h"

#include <list>
#include <map>

class BaseData;

// The mapped value: one good of a base's market as the client keeps it.
struct ClientMarketGood
{
    MarketGoodInfo Info; // BaseData's entry, or {good id, CGoodInfo price} when the base has none
    int Stock;           // 0x7f000000 when Info.MinInventory != 0 and Info.MaxInventory > 0
    float PriceScale;    // 1 - variance + rand() / 32768 * 2 * variance
    // Not read by the market functions. Its low byte is CNNDealer::CanBuyGood's result, stored by
    // the dealer's list sorts (SortMarketGoodsByName, SortEquipmentMarketGoods) and read by their
    // comparisons; RefreshMarketList passes it on to the row. The original leaves it unset in
    // ClientMarketFill; here it starts at zero.
    unsigned CanBuyFlags;
};

typedef std::map<unsigned, ClientMarketGood> ClientMarket;

// One entry per good of GoodListGet(), in list order: base's market entry (base == null: the
// current base's BaseData, GetClientCurrentLocationBaseData) or a default one, its stock, and a
// price scale drawn with rand(). Existing entries are overwritten.
void ClientMarketFill(ClientMarket* market, float priceVariance, BaseData const* base);

// Append to out every entry with Stock > 0 whose good's Category is category, in key order;
// the count appended.
int ClientMarketCollectCategory(ClientMarket const* market,
                                std::list<ClientMarketGood const*>* out, unsigned category);

// ftol(Info.Price * PriceScale) clamped to 9999999, a negative
// result 1.0; 0.0 for a good the market does not hold.
float ClientMarketGetPrice(ClientMarket const* market, unsigned goodID);

// The entry's Info.Type, -1 without an entry.
int ClientMarketGetTransactionType(ClientMarket const* market, unsigned goodID);

// The entry's Info.MinLevel, 0.0 without an entry.
float ClientMarketGetMinLevel(ClientMarket const* market, unsigned goodID);

// The entry's Info.MinRep, -1.0 without an entry.
float ClientMarketGetMinRep(ClientMarket const* market, unsigned goodID);

// The entry of goodID, null without one.
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID);

// Ask the server to sell the player count of goodID at baseID: IServer::GFGoodBuy({baseID, 0,
// goodID, count}) with the player's connection id. The market itself is not read.
void ClientMarketRequestBuy(ClientMarket const* market, unsigned baseID, unsigned goodID, int count);

// The reverse: IServer::GFGoodSell({baseID, goodID, count}) with the player's connection id. The
// market itself is not read.
void ClientMarketRequestSell(ClientMarket const* market, unsigned baseID, unsigned goodID, int count);

// The market of baseID's runtime. On a miss the lookup reads through the null entry, as in the
// original.
ClientMarket* GetClientLocationBaseMarket(unsigned baseID);

// The BaseData of the base the player is at. Same miss behaviour.
BaseData* GetClientCurrentLocationBaseData();
