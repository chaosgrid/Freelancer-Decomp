// BaseData and BaseDataList, the bases of the universe with their markets, and MarketGoodInfo
// and TransactionType.
//
// Implemented in Bases/BaseData.cpp. See docs/re/common.md (bases).
//
// Retail: Common.dll, Common\BaseData.cpp.

#pragma once

#include "Exports.h"
#include "RoomData.h"

#include <list>
#include <map>

class INIReader;

// ---------------------------------------------------------------------------
// Market / bases
// ---------------------------------------------------------------------------

// How a base trades a good. The type name and values are the original's; the enumerator
// names are the port's. Server.dll's market filters take 0 for both directions, 1 for demand
// only and 2 for sale only; any other value matches neither.
enum TransactionType
{
    TRANSACTION_BUY_AND_SELL = 0,      // base both sells it and buys it
    TRANSACTION_DEMAND_ONLY = 1,      // base buys it only
    TRANSACTION_SALE_ONLY = 2,        // base sells it only
};

// One market entry of a base, the mapped value of BaseData::Market. Filled from a MarketGood
// line by BaseDataList::LoadMarketData and by BaseData::SetMarketGood. INI index 6, the price
// multiplier, only produces Price; index 7 is read and thrown away. MinLevel and MinRep (INI
// indexes 1 and 2) have no known reader; their names rest on the INI order and the defaults.
struct COMMON_API MarketGoodInfo
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    MarketGoodInfo& operator=(MarketGoodInfo const&) = default;

    MarketGoodInfo();

    unsigned GoodID;
    float Price;                    // nominal price * INI index 6, truncated to an integer
    int MinInventory;               // INI index 3, default 0
    // freelancer.exe stocks a market entry only when MinInventory is nonzero and this is
    // positive.
    int MaxInventory;               // INI index 4, default 0
    TransactionType Type;           // INI index 5, default TRANSACTION_BUY_AND_SELL
    float MinLevel;                 // INI index 1, default 0.0
    float MinRep;                   // INI index 2, default -1.0
};

// One base: its id, start room, prices, market and the rooms read from its INI. The copy
// constructor and operator= are memberwise: a copy shares the RoomData objects and assigning
// deletes none of the old ones.
class COMMON_API BaseData
{
public:
    BaseData();
    BaseData(BaseData const& other) = default;
    ~BaseData();
    BaseData& operator=(BaseData const& other) = default;

    unsigned GetBaseID() const;  // retail: get_base_id
    float GetPriceVariance() const;  // retail: get_price_variance
    float GetShipRepairCost() const;  // retail: get_ship_repair_cost
    unsigned GetStartLocation() const;  // retail: get_start_location
    std::map<unsigned, MarketGoodInfo> const* GetMarket() const;  // retail: get_market
    std::list<RoomData*>* GetRoomDataList();  // retail: get_room_data_list
    std::list<RoomData*> const* GetConstRoomDataList() const;  // retail: get_const_room_data_list
    void ReadFromINI(char const* relPath, unsigned baseID);  // retail: read_from_ini
    // Sets one market entry; priceMult scales the good's nominal price.
    // retail: set_market_good
    void SetMarketGood(unsigned goodID, int minInventory, int maxInventory,
                         TransactionType type, float priceMult, float minLevel,
                         float minRep);

private:
    // [Base]/[BaseInfo] block: start_room, price_variance, ship_repair_cost.
    void ReadBaseBlock(INIReader* reader);  // retail: read_Base_block
    // [Room] block: allocates and appends one RoomData from nickname/file.
    void ReadRoomBlock(INIReader* reader);  // retail: read_Room_block

public:

    unsigned BaseID;
    unsigned StartRoomID;
    float PriceVariance;
    float ShipRepairCost;           // default 0.33
    std::map<unsigned, MarketGoodInfo> Market;
    // The rooms of the [Room] blocks; the destructor deletes them.
    std::list<RoomData*> Rooms;
};

// All bases, with lookups by base id and by room id. Both maps are filled by Load() after
// every base has been read. The copy constructor and operator= are memberwise: the BaseData
// pointers are shared.
class COMMON_API BaseDataList
{
public:
    BaseDataList();
    BaseDataList(BaseDataList const& other) = default;
    ~BaseDataList();
    BaseDataList& operator=(BaseDataList const& other) = default;

    void Load();  // retail: load
    void LoadMarketData(char const* relPath);  // retail: load_market_data
    BaseData* GetBaseData(unsigned baseID) const;  // retail: get_base_data
    RoomData* GetRoomData(unsigned roomID) const;  // retail: get_room_data
    RoomData* GetUnloadedRoomData(unsigned roomID) const;  // retail: get_unloaded_room_data
    std::list<BaseData*>* GetBaseDataList();  // retail: get_base_data_list
    std::list<BaseData*> const* GetConstBaseDataList() const;  // retail: get_const_base_data_list

private:
    std::list<BaseData*> m_Bases;
    std::map<unsigned, BaseData*> m_ByID;
    std::map<unsigned, RoomData*> m_RoomByID;
};

COMMON_API void __cdecl BaseDataListLoad();  // retail: BaseDataList_load
// retail: BaseDataList_load_market_data
COMMON_API void __cdecl BaseDataListLoadMarketData(char const* relPath);
COMMON_API void __cdecl BaseDataListDestroy();  // retail: BaseDataList_destroy
COMMON_API BaseDataList* __cdecl BaseDataListGet();  // retail: BaseDataList_get
