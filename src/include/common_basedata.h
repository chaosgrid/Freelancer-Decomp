// BaseData and BaseDataList, the bases of the universe with their markets, and MarketGoodInfo
// and TransactionType.
//
// Implemented in Bases/common_basedata.cpp. See docs/re/common.md (bases).
//
// Retail: Common.dll, Common\BaseData.cpp.

#pragma once

#include "common_exports.h"
#include "common_roomdata.h"

#include <list>
#include <map>

class INIReader;

// ---------------------------------------------------------------------------
// Market / bases
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// TransactionType -- retail's own `enum TransactionType`, proved real by the
// mangling of BaseData::set_market_good,
//   ?set_market_good@BaseData@@QAEXIHHW4TransactionType@@MMM@Z
// where `W4TransactionType@@` is a global-scope enum passed by value as the
// fourth parameter.
//
// The VALUES come from Server.dll's two filters over the market map, not from
// any header. Both read the same dword, map-node+0x20, which is mapped
// value +0x10:
//   for sale  : .text:06d12ec4 MOV EAX,[ESI+0x20] / TEST EAX,EAX / JZ accept /
//               .text:06d12ecb CMP EAX,0x2 / JNZ reject        -> 0 or 2
//               (also .text:06d12f84/.text:06d12f8b, and .text:06d12dc9 with
//                `CMP ESI,0x2` in GetNumCommoditiesForSale's helper)
//   in demand : .text:06d12e24 MOV EAX,[ESI+0x20] / TEST EAX,EAX / JZ accept /
//               .text:06d12e2b CMP EAX,0x1 / JNZ reject        -> 0 or 1
//               (also .text:06d12d70/.text:06d12d77 behind pub::Market::
//                IsGoodInDemand)
// So 0 means both directions, 1 demand-only, 2 sale-only, anything else neither.
// The enumerator names are the port's; the values are retail's.
// ---------------------------------------------------------------------------
enum TransactionType
{
    TRANSACTION_BUY_AND_SELL = 0,      // base both sells it and buys it
    TRANSACTION_DEMAND_ONLY = 1,      // base buys it only
    TRANSACTION_SALE_ONLY = 2,        // base sells it only
};

// ---------------------------------------------------------------------------
// MarketGoodInfo -- the mapped value of BaseData::Market. 0x1C bytes.
//
// BaseDataList::load_market_data (0x06265900) builds the record on
// the stack at [ESP+0x30] and copies it with `MOV ECX,0x7` + `MOVSD.REP`
// (.text:06265c95 and again at .text:06265cbf), 7 dwords = 0x1C:
//
//   +0x00  .text:06265c2b  MOV [ESP+0x30],ESI   ESI = GoodInfo+0x48, the good id
//   +0x04  .text:06265c21  FLD  [EAX+0x58]      GoodList::find_by_id(id)->Price
//          .text:06265c24  FMUL [ESP+0x20]      INI index 6, the price multiplier
//          .text:06265c2f  CALL MSVCRT ftol     <-- TRUNCATED to an integer
//          .text:06265c40  FILD / .text:06265c50 FSTP [ESP+0x34]
//   +0x08  .text:06265c58  MOV [ESP+0x38],EAX   INI index 3 (int)
//   +0x0c  .text:06265ca8  MOV [ESP+0x44],EBP   INI index 4 (int); ESP is 8 lower
//                                               there after two pushes, so the
//                                               displacement 0x44 is record+0x0c
//   +0x10  .text:06265c54  MOV [ESP+0x40],EDI   INI index 5 (TransactionType)
//   +0x14  .text:06265c48  MOV [ESP+0x44],ECX   INI index 1 (float)
//   +0x18  .text:06265c97  MOV [ESP+0x48],EDX   INI index 2 (float)
//
// INI index 7 is read and thrown away (.text:06265bbb get_value_float,
// .text:06265bc0 `ddd8 FSTP ST0`). Index 6 is never stored; it only produces
// the price at +0x04.
//
// The 0x1C size is also fixed by ?get_market@BaseData@@'s mangled map type, by
// Server.dll's direct tree walks (`_Isnil` at node+0x2d, key at node+0x0c, mapped value
// at node+0x10: .text:06d12ee4 / 06d12d50 / 06d12cfb) and by BaseData::set_market_good
// (0x06264b60), which copies the same 7 dwords into node+0x10 (.text:06264d60).
//
// Names: MinInventory from pub::Market::GetMinInventory (returns [mapped+0x8],
// .text:06d12cbe); Type from the set_market_good mangling. MinLevel / MinRep (INI 1 and
// 2) have no reader in common.dll or server.dll's traced market code; the names rest on the
// INI order and the ctor defaults (0.0 / -1.0).
// ---------------------------------------------------------------------------
struct COMMON_API MarketGoodInfo
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    MarketGoodInfo& operator=(MarketGoodInfo const&) = default;

    MarketGoodInfo();

    unsigned goodID;                // +0x00
    float price;                    // +0x04  nominal * INI index 6, ftol'd
    int minInventory;               // +0x08  INI index 3, default 0
    // +0x0c: the MarketGood value after the minimum
    // stock (index 3 -> +0x08), and freelancer.exe stocks a market entry only when the
    // minimum is nonzero and this is positive (0x00437ebd..0x00437ecb).
    int maxInventory;               // +0x0c  INI index 4, default 0
    TransactionType type;           // +0x10  INI index 5, default 0
    float minLevel;                 // +0x14  INI index 1, default 0.0
    float minRep;                   // +0x18  INI index 2, default -1.0
};

// Retail sizeof 0x30: +0x00 BaseId, +0x04 start room, +0x08 price_variance, +0x0c
// ship_repair_cost, +0x10 market map, +0x24 list<RoomData*>. The copy ctor (06261de0) and
// operator= (06261f20) are the compiler-generated memberwise ones: the room list is copied
// pointer by pointer (FUN_0630cd00 is `*dst = *src`), so a copy SHARES the RoomData objects
// and assigning deletes none of the old ones.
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
    // .text:06261dc0: LEA EAX,[this+0x10] -- the market map.
    std::map<unsigned, MarketGoodInfo> const* GetMarket() const;  // retail: get_market
    // .text:06261dd0 (both names, ICF): LEA EAX,[this+0x24] -- the room list.
    std::list<RoomData*>* GetRoomDataList();  // retail: get_room_data_list
    std::list<RoomData*> const* GetConstRoomDataList() const;  // retail: get_const_room_data_list
    void ReadFromINI(char const* relPath, unsigned baseID);  // retail: read_from_ini
    // 0x06264b60 ?set_market_good@BaseData@@QAEXIHHW4TransactionType@@MMM@Z.
    // Parameter order read off the record writes: param 5 is the price multiplier
    // (.text:06264bdb FMUL [ESP+param_5]), param 6 lands at record+0x14 (.text:06264c71)
    // and param 7 at record+0x18 (.text:06264c35).
    // retail: set_market_good
    void SetMarketGood(unsigned goodID, int minInventory, int maxInventory,
                         TransactionType type, float priceMult, float minLevel,
                         float minRep);

private:
    // 0x06264d80 -- [Base]/[BaseInfo] block: start_room, price_variance, ship_repair_cost.
    void ReadBaseBlock(INIReader* reader);  // retail: read_Base_block
    // 0x06264ea0 -- [Room] block: allocates and appends one RoomData from nickname/file.
    void ReadRoomBlock(INIReader* reader);  // retail: read_Room_block

public:

    unsigned m_BaseID;                // +0x00
    unsigned m_StartRoomID;           // +0x04
    float m_PriceVariance;            // +0x08
    float m_ShipRepairCost;           // +0x0c default 0.33
    std::map<unsigned, MarketGoodInfo> m_Market; // +0x10
    // Retail +0x24: std::list<RoomData*> (the mangled return type of get_room_data_list).
    std::list<RoomData*> m_Rooms;
};

// Retail sizeof 0x34: +0x00 list<BaseData*>, +0x0c map base id -> BaseData*, +0x20 map room
// id -> RoomData*. Both maps are filled by load() after every base has been read. Copy ctor
// (06262150) and operator= (062622a0) are memberwise: the BaseData pointers are shared.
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
    // .text:06261260 (both names, ICF): MOV EAX,this -- the base list sits at +0x00.
    std::list<BaseData*>* GetBaseDataList();  // retail: get_base_data_list
    std::list<BaseData*> const* GetConstBaseDataList() const;  // retail: get_const_base_data_list

private:
    // Retail +0x00: std::list<BaseData*> (the mangled return type of get_base_data_list).
    std::list<BaseData*> m_Bases;
    std::map<unsigned, BaseData*> m_ByID;      // +0x0c
    std::map<unsigned, RoomData*> m_RoomByID;  // +0x20
};

COMMON_API void __cdecl BaseDataListLoad();  // retail: BaseDataList_load
// retail: BaseDataList_load_market_data
COMMON_API void __cdecl BaseDataListLoadMarketData(char const* relPath);
COMMON_API void __cdecl BaseDataListDestroy();  // retail: BaseDataList_destroy
COMMON_API BaseDataList* __cdecl BaseDataListGet();  // retail: BaseDataList_get
