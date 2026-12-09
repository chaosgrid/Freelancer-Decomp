// The client market's fill from the base data, its price and trade-rule lookups and the buy and
// sell requests to the server. Declared in BaseMarket.h.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "BaseMarket.h"

#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Common/GoodList.h"
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::GFGoodBuy / GFGoodSell, SGFGoodBuyInfo / SGFGoodSellInfo

#include <stdlib.h>

// Retail: 0x00437de0
void ClientMarketFill(ClientMarket* market, float priceVariance, BaseData const* base)
{
    GoodInfoList const* const goods = GoodListGet();
    std::list<CGoodInfo*> const* const list = goods->GetList();
    if (list->empty())
        return;

    // Both bounds of the scale are rounded to float.
    float const low = (float)(1.0 - (double)priceVariance);
    float const range = (float)(
        ((double)priceVariance + 1.0) - (double)low);

    for (std::list<CGoodInfo*>::const_iterator it = list->begin(); it != list->end(); ++it)
    {
        CGoodInfo const* const good = *it; // node +0x08

        ClientMarketGood entry;
        entry.Stock = 0;
        entry.PriceScale = 0.0f;
        entry.CanBuyFlags = 0;
        unsigned const key = good->ID; // +0x48

        std::map<unsigned, MarketGoodInfo> const* const source =
            base != nullptr ? &base->Market : &GetClientCurrentLocationBaseData()->Market;

        std::map<unsigned, MarketGoodInfo>::const_iterator found = source->find(key);
        if (found != source->end())
        {
            entry.Info = found->second;
        }
        else
        {
            entry.Info.GoodID = good->ID;   // +0x48
            entry.Info.Price = good->Price; // +0x58
            entry.Info.MinInventory = 0;
            entry.Info.MaxInventory = 0;
            entry.Info.Type = TRANSACTION_BUY_AND_SELL;
        }

        if (entry.Info.MinInventory != 0 && entry.Info.MaxInventory > 0)
            entry.Stock = 0x7f000000;

        // 2^-15 is DAT_005caeec; the sum is kept in double until the final store.
        int const roll = rand();
        entry.PriceScale = (float)((double)roll * (1.0 / 32768.0) *
                                                  (double)range +
                                              (double)low);

        (*market)[key] = entry;
    }
}

int ClientMarketCollectCategory(ClientMarket const* market,
                                std::list<ClientMarketGood const*>* out, unsigned category)
{
    // FUN_00437f70 (thiscall, RET 8): the map in key order.
    int count = 0;
    for (ClientMarket::const_iterator it = market->begin(); it != market->end(); ++it)
    {
        ClientMarketGood const& entry = it->second; // node +0x10
        if (entry.Stock <= 0)                        // signed
            continue;
        CGoodInfo const* const good = GoodList::FindByID(entry.Info.GoodID);
        if (good == nullptr)
            continue;
        if (good->Category != category)
            continue;
        out->push_back(&entry);
        ++count;
    }
    return count;
}

// Retail: 0x00438060
float ClientMarketGetPrice(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID); // FUN_0052c7a0 + key test
    if (it == market->end())
        return 0.0f;

    // The product is truncated (ftol) before the clamps.
    ClientMarketGood const& entry = it->second;
    int const truncated =
        (int)((double)entry.Info.Price * (double)entry.PriceScale);
    float price = (float)truncated;

    if ((double)truncated > 9999999.0)
        price = 9999999.0f;
    // Below 0 becomes 1.0 (DAT_005c75dc).
    if (price < 0.0f)
        price = 1.0f;
    return price;
}

// Retail: 0x00438100
int ClientMarketGetTransactionType(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1;
    return (int)it->second.Info.Type;
}

// Retail: 0x00438160
float ClientMarketGetMinLevel(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return 0.0f;
    return it->second.Info.MinLevel;
}

// Retail: 0x004381c0
float ClientMarketGetMinRep(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1.0f;
    return it->second.Info.MinRep;
}

// Retail: 0x00437d90
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID)
{
    ClientMarket::iterator it = market->find(goodID);
    if (it == market->end())
        return nullptr;
    return &it->second;
}

void ClientMarketRequestBuy(ClientMarket const* market, unsigned baseID, unsigned goodID, int count)
{
    // FUN_00438220 (thiscall, RET 0xc). Retail does not test g_Server for null.
    (void)market;
    GFGoodBuyInfo info;
    info.BaseID = baseID;
    info.Null04 = 0;
    info.GoodID = goodID;
    info.Count = (unsigned)count;
    g_Server->GFGoodBuy(info, GetPlayerConnectionID());
}

// Retail: 0x00438270
void ClientMarketRequestSell(ClientMarket const* market, unsigned baseID, unsigned goodID, int count)
{
    (void)market;
    GFGoodSellInfo info;
    info.BaseID = baseID;
    info.GoodID = goodID;
    info.Count = (unsigned)count;
    g_Server->GFGoodSell(info, GetPlayerConnectionID());
}
