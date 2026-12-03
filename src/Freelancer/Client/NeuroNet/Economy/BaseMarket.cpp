// The client market's fill from the base data, its price and trade-rule lookups and the buy and
// sell requests to the server. Declared in BaseMarket.h.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "BaseMarket.h"

#include "Network/LoginMgr.h"    // g_Server (DAT_0067ecd0)
#include "Space/PlayerSpawn.h" // GetPlayerConnectionID (DAT_00673344)

#include "Common/GoodList.h"
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::GFGoodBuy / GFGoodSell, SGFGoodBuyInfo / SGFGoodSellInfo

#include <stdlib.h>

void ClientMarketFill(ClientMarket* market, float priceVariance, BaseData const* base)
{
    // FUN_00437de0 (thiscall, RET 8).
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
        entry.stock = 0;
        entry.priceScale = 0.0f;
        entry.canBuyFlags = 0;
        unsigned const key = good->m_ID; // +0x48

        std::map<unsigned, MarketGoodInfo> const* const source =
            base != nullptr ? &base->m_Market : &GetClientCurrentLocationBaseData()->m_Market;

        std::map<unsigned, MarketGoodInfo>::const_iterator found = source->find(key);
        if (found != source->end())
        {
            entry.info = found->second;
        }
        else
        {
            entry.info.goodID = good->m_ID;   // +0x48
            entry.info.price = good->m_Price; // +0x58
            entry.info.minInventory = 0;
            entry.info.maxInventory = 0;
            entry.info.type = TRANSACTION_BUY_AND_SELL;
        }

        if (entry.info.minInventory != 0 && entry.info.maxInventory > 0)
            entry.stock = 0x7f000000;

        // 2^-15 is DAT_005caeec; the sum is kept in double until the final store.
        int const roll = rand();
        entry.priceScale = (float)((double)roll * (1.0 / 32768.0) *
                                                  (double)range +
                                              (double)low);

        (*market)[key] = entry; // FUN_00438310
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
        if (entry.stock <= 0)                        // signed
            continue;
        CGoodInfo const* const good = GoodList::FindByID(entry.info.goodID);
        if (good == nullptr)
            continue;
        if (good->m_Category != category) // +0x4c
            continue;
        out->push_back(&entry);
        ++count;
    }
    return count;
}

float ClientMarketGetPrice(ClientMarket const* market, unsigned goodID)
{
    // FUN_00438060 (thiscall, RET 4).
    ClientMarket::const_iterator it = market->find(goodID); // FUN_0052c7a0 + key test
    if (it == market->end())
        return 0.0f; // DAT_005c7474

    // The product is truncated (ftol) before the clamps.
    ClientMarketGood const& entry = it->second;
    int const truncated =
        (int)((double)entry.info.price * (double)entry.priceScale);
    float price = (float)truncated;

    if ((double)truncated > 9999999.0) // DAT_005caee8
        price = 9999999.0f;
    // Below 0 becomes 1.0 (DAT_005c75dc).
    if (price < 0.0f)
        price = 1.0f;
    return price;
}

int ClientMarketGetTransactionType(ClientMarket const* market, unsigned goodID)
{
    // FUN_00438100 (thiscall, RET 4).
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1;
    return (int)it->second.info.type; // +0x10
}

float ClientMarketGetMinLevel(ClientMarket const* market, unsigned goodID)
{
    // FUN_00438160 (thiscall, RET 4).
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return 0.0f; // DAT_005c7474
    return it->second.info.minLevel; // +0x14
}

float ClientMarketGetMinRep(ClientMarket const* market, unsigned goodID)
{
    // FUN_004381c0 (thiscall, RET 4).
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1.0f; // DAT_005c7500
    return it->second.info.minRep; // +0x18
}

ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID)
{
    // FUN_00437d90 (thiscall, RET 4).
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
    info.baseID = baseID;
    info.null04 = 0;
    info.goodID = goodID;
    info.count = (unsigned)count;
    g_Server->GFGoodBuy(info, GetPlayerConnectionID());
}

void ClientMarketRequestSell(ClientMarket const* market, unsigned baseID, unsigned goodID, int count)
{
    // FUN_00438270 (thiscall, RET 0xc).
    (void)market;
    GFGoodSellInfo info;
    info.baseID = baseID;
    info.goodID = goodID;
    info.count = (unsigned)count;
    g_Server->GFGoodSell(info, GetPlayerConnectionID());
}
