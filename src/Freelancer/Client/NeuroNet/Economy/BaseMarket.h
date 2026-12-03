// The market of the base the player is at, as the client keeps it: a map from good id to
// ClientMarketGood (the base's stock entry and a random price scale), with the price, category
// and buy / sell queries the NeuroNet dealers use.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#pragma once

// Every loaded base's runtime (the 0x4c-byte object FUN_004397a0 allocates, see
// LocationController.cpp) carries at +0x30 a std::map from good id to ClientMarketGood,
// constructed by FUN_0042abc0 and filled by FUN_00437de0 from the base's BaseData market with a
// random price scale. FUN_0043a510 (GetClientLocationBaseMarket) hands out its address; the
// methods below are thiscall on it.
//
// Map node: left +0x0, parent +0x4, right +0x8, key +0xc, value +0x10 (0x28 bytes), colour +0x38,
// _Isnil +0x39.

#include "Common/BaseData.h"

#include <list>
#include <map>

class BaseData;

// The mapped value (0x28 bytes, copied as ten dwords).
struct ClientMarketGood
{
    MarketGoodInfo info; // +0x00 BaseData's entry, or {Id, GoodInfo price} when the base has none
    int stock;           // +0x1c 0x7f000000 when Info.minInventory != 0 and Info.maxInventory > 0
    float priceScale;    // +0x20 1 - variance + rand() / 32768 * 2 * variance
    // +0x24 -- never written by FUN_00437de0 (the ten-dword copies take it from an unset stack
    // slot) and never read by the market methods. Its low byte is NN_Dealer::CanBuyGood's result,
    // stored by the dealer's list sorts (FUN_00482f10, FUN_00483230) and read by their
    // comparisons; the list refresh FUN_00482a90 passes it on to the row.
    unsigned canBuyFlags;
};

static_assert(sizeof(ClientMarketGood) == 0x28, "the client market value is 0x28 bytes");

typedef std::map<unsigned, ClientMarketGood> ClientMarket;

// FUN_00437de0 (thiscall, RET 8) -- one entry per good of GoodList_get(), in list order: Base's
// market entry (Base == null: the current base's BaseData, FUN_0043b630) or a default one, its
// stock, and a price scale drawn with rand(). Existing entries are overwritten.
void ClientMarketFill(ClientMarket* market, float priceVariance, BaseData const* base);

// FUN_00437f70 (thiscall, RET 8) -- append to Out every entry with Stock > 0 whose good's
// Category (GoodInfo +0x4c) is Category, in key order; the count appended.
int ClientMarketCollectCategory(ClientMarket const* market,
                                std::list<ClientMarketGood const*>* out, unsigned category);

// FUN_00438060 (thiscall, RET 4) -- ftol(Price * priceScale) clamped to 9999999, a negative
// result 1.0; 0.0 for a good the market does not hold.
float ClientMarketGetPrice(ClientMarket const* market, unsigned goodID);

// FUN_00438100 (thiscall, RET 4) -- the entry's TransactionType (+0x10), -1 without an entry.
int ClientMarketGetTransactionType(ClientMarket const* market, unsigned goodID);

// FUN_00438160 (thiscall, RET 4) -- the entry's minLevel (+0x14), 0.0 without an entry.
float ClientMarketGetMinLevel(ClientMarket const* market, unsigned goodID);

// FUN_004381c0 (thiscall, RET 4) -- the entry's minRep (+0x18), -1.0 without an entry.
float ClientMarketGetMinRep(ClientMarket const* market, unsigned goodID);

// FUN_00437d90 (thiscall, RET 4) -- the entry of GoodId (map node +0x10), null without one.
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID);

// FUN_00438220 (thiscall, RET 0xc; the market itself is not read) -- ask the server to sell the
// player Count of GoodId at BaseId: IServer slot 45 GFGoodBuy({BaseId, 0, GoodId, Count}) with
// the player's connection id.
void ClientMarketRequestBuy(ClientMarket const* market, unsigned baseID, unsigned goodID, int count);

// FUN_00438270 (thiscall, RET 0xc; the market itself is not read) -- the reverse: IServer slot 46
// GFGoodSell({BaseId, GoodId, Count}) with the player's connection id.
void ClientMarketRequestSell(ClientMarket const* market, unsigned baseID, unsigned goodID, int count);

// FUN_0043a510 (thiscall on DAT_00668708, RET 4) -- the market of BaseId's runtime (+0x30). On a
// miss retail FDUMPs (LocationController.cpp:0x100) and reads through the null entry.
ClientMarket* GetClientLocationBaseMarket(unsigned baseID);

// FUN_0043b630 (thiscall on DAT_00668708) -- the BaseData of the base the player is at
// (controller +0x34). Same miss behaviour.
BaseData* GetClientCurrentLocationBaseData();
