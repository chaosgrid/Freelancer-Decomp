// Bases and their markets: MarketGoodInfo, BaseData, BaseDataList and the BaseDataList_* entry
// points.
//
// BaseData reads a base's INI (the Base and Room blocks) and owns its room data list; the list
// finds bases by id and nickname.
//
// Retail: Common.dll, Common\BaseData.cpp.

#include "Common/BaseData.h"
#include "Common/GoodList.h"
#include "Archetypes/GoodsInternal.h" // PATH_CHARS
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <list>
#include <map>
#include <new>
#include <string>

using CmnGoods::PATH_CHARS;

// Constants local to this file.
namespace
{
    const char g_BaseDataSource[] = "E:\\FL\\Scratch\\Source\\Common\\BaseData.cpp";
} // namespace

// ---------------------------------------------------------------------------
// Bases / markets
// ---------------------------------------------------------------------------

// Inlined into both callers (load_market_data, set_market_good). The 1.0f Price is the price
// multiplier's default leaking into the field it feeds; not a plausible price, but what retail
// stores.
MarketGoodInfo::MarketGoodInfo()
    : goodID(0)
    , price(1.0f)
    , minInventory(0)
    , maxInventory(0)
    , type(TRANSACTION_BUY_AND_SELL)
    , minLevel(0.0f)
    , minRep(-1.0f)
{
}

// 06264980. The copy ctor (06261de0) and operator= (06261f20) are defaulted in the header.
BaseData::BaseData()
    : m_BaseID(0)
    , m_StartRoomID(0)
    , m_PriceVariance(0.0f)
    , m_ShipRepairCost(0.33f)
{
}

// 06264a40
BaseData::~BaseData()
{
    for (std::list<RoomData*>::iterator it = m_Rooms.begin(); it != m_Rooms.end(); ++it)
        delete *it;
    m_Rooms.clear();
}

unsigned BaseData::GetBaseID() const
{
    return m_BaseID;
}

float BaseData::GetPriceVariance() const
{
    return m_PriceVariance;
}

float BaseData::GetShipRepairCost() const
{
    return m_ShipRepairCost;
}

unsigned BaseData::GetStartLocation() const
{
    return m_StartRoomID;
}

std::map<unsigned, MarketGoodInfo> const* BaseData::GetMarket() const
{
    // .text:06261dc0 (+0x10)
    return &m_Market;
}

std::list<RoomData*>* BaseData::GetRoomDataList()
{
    // .text:06261dd0 (+0x24)
    return &m_Rooms;
}

std::list<RoomData*> const* BaseData::GetConstRoomDataList() const
{
    // .text:06261dd0 (the same body as get_room_data_list).
    return &m_Rooms;
}

// 0x06264b60 (ordinal 3623). An all-default line (constants .rdata:06399410 / 06399408 /
// 06399404) is a no-op: it does NOT erase an existing entry. Otherwise the entry is
// overwritten whether or not the key was already there.
void BaseData::SetMarketGood(unsigned goodID, int minInventory, int maxInventory,
                               TransactionType type, float priceMult, float minLevel,
                               float minRep)
{
    if (minInventory == 0 && maxInventory == 0 && type == TRANSACTION_BUY_AND_SELL &&
        priceMult == 1.0f && minLevel == 0.0f && minRep == -1.0f)
    {
        return;
    }

    MarketGoodInfo entry;
    entry.goodID = goodID;
    // No null test of the good. The product is exact in a double, so it truncates as the x87
    // one does.
    entry.price = (float)(int)((double)GoodList::FindByID(goodID)->m_Price * priceMult);
    entry.minInventory = minInventory;
    entry.maxInventory = maxInventory;
    entry.type = type;
    entry.minLevel = minLevel;
    entry.minRep = minRep;

    m_Market[goodID] = entry;
}

// 0x06264d80 -- [Base]/[BaseInfo] block.
void BaseData::ReadBaseBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            continue;
        if (reader->IsValue("start_room"))
        {
            char combined[0x100];
            sprintf(combined, "%X_%s", m_BaseID, reader->GetValueString());
            m_StartRoomID = CreateID(combined);
        }
        else if (reader->IsValue("price_variance"))
        {
            m_PriceVariance = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("ship_repair_cost"))
        {
            m_ShipRepairCost = reader->GetValueFloat(0);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini data in file %s\n",
                  g_BaseDataSource, 0x89, reader->GetFileName());
        }
    }
    if (m_StartRoomID == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base ini file %s\n",
              g_BaseDataSource, 0x90, reader->GetFileName());
    }
}

// 0x06264ea0 -- [Room] block. The RoomData is new-ed and appended BEFORE the keys are read; when
// the block lacks a nickname or a file the never-initialised RoomData stays in the list, its
// BaseId / RoomId / m_Loaded whatever the heap held (RoomData's ctor does not write them), as in
// retail.
void BaseData::ReadRoomBlock(INIReader* reader)
{
    // VC6 new: a (possibly null) pointer is appended either way.
    RoomData* room = new (std::nothrow) RoomData();
    m_Rooms.push_back(room);

    std::string nickname;
    std::string file;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            nickname = reader->GetValueString();
        else if (reader->IsValue("file"))
            file = reader->GetValueString();
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini data in file %s\n",
                  g_BaseDataSource, 0xb5, reader->GetFileName());
        }
    }
    if (nickname.length() != 0 && file.length() != 0)
    {
        // init malloc_strcpy's both strings; RoomData::destroy frees them.
        char combined[0x100];
        sprintf(combined, "%X_%s", m_BaseID, nickname.c_str());
        room->Init(m_BaseID, CreateID(combined), nickname.c_str(), file.c_str());
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid [Room] entry in ini file %s, nickname or file is missing\n",
              g_BaseDataSource, 0xc1, reader->GetFileName());
    }
}

// 0x06265100. BaseId is stored before the open.
void BaseData::ReadFromINI(char const* relPath, unsigned newBaseID)
{
    m_BaseID = newBaseID;

    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_Data);

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Base") || reader.IsHeader("BaseInfo"))
            {
                ReadBaseBlock(&reader);
            }
            else if (reader.IsHeader("Room"))
            {
                ReadRoomBlock(&reader);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini block in file %s\n",
                      g_BaseDataSource, 0xe2, reader.GetFileName());
            }
        }
        reader.Close();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open base .ini file %s\n",
              g_BaseDataSource, 0xea, fullPath);
    }
}

// Variables local to this file.
namespace
{
    BaseDataList* g_BaseDataList = nullptr;
} // namespace

// 06265450. Copy ctor / operator= are defaulted.
BaseDataList::BaseDataList()
{
}

// 06265560
BaseDataList::~BaseDataList()
{
    for (std::list<BaseData*>::iterator it = m_Bases.begin(); it != m_Bases.end(); ++it)
        delete *it;
}

// 06265f80 (map at +0x0c)
BaseData* BaseDataList::GetBaseData(unsigned baseID) const
{
    std::map<unsigned, BaseData*>::const_iterator found = m_ByID.find(baseID);
    if (found != m_ByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base %u\n", g_BaseDataSource, 0x1e8,
          baseID);
    return nullptr;
}

std::list<BaseData*>* BaseDataList::GetBaseDataList()
{
    // .text:06261260 (the list is the first member)
    return &m_Bases;
}

std::list<BaseData*> const* BaseDataList::GetConstBaseDataList() const
{
    // .text:06261260 (the same body as get_base_data_list).
    return &m_Bases;
}

// 06266080: the same body as get_unloaded_room_data (map at +0x20). It does not load the room.
RoomData* BaseDataList::GetRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %u\n", g_BaseDataSource, 0x1fc,
          roomID);
    return nullptr;
}

// 06266000
RoomData* BaseDataList::GetUnloadedRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %u\n", g_BaseDataSource, 0x1fc,
          roomID);
    return nullptr;
}

// 06265780. A base without an ini keeps BaseId 0 (read_from_ini is what stores it). The two
// maps are filled only after the whole walk, by insert, so the first of two equal keys wins
// (FUN_063222f0).
void BaseDataList::Load()
{
    Universe::IBase* base = Universe::GetFirstBase();
    while (base != nullptr)
    {
        BaseData* data = new BaseData();
        m_Bases.push_back(data);

        char const* file = base->GetFile();
        if (file != nullptr && file[0] != '\0')
        {
            data->ReadFromINI(file, base->GetID());
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No ini file for base %u\n", g_BaseDataSource,
                  0x11b, base->GetID());
        }

        base = Universe::GetNextBase();
    }

    for (std::list<BaseData*>::iterator baseIt = m_Bases.begin(); baseIt != m_Bases.end(); ++baseIt)
    {
        BaseData* data = *baseIt;
        m_ByID.insert(std::pair<unsigned const, BaseData*>(data->m_BaseID, data));
        for (std::list<RoomData*>::iterator roomIt = data->m_Rooms.begin();
             roomIt != data->m_Rooms.end(); ++roomIt)
        {
            m_RoomByID.insert(std::pair<unsigned const, RoomData*>((*roomIt)->GetRoomID(), *roomIt));
        }
    }
}

// 06265900. An unknown "base" name only warns and leaves the current base as it was.
void BaseDataList::LoadMarketData(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_Data);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open market .ini file %s\n",
              g_BaseDataSource, 0x1d2, fullPath);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("BaseGood"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Unknown ini block [%s] in market .ini file %s - ignoring\n",
                  g_BaseDataSource, 0x1ca, reader.GetHeaderPtr(), fullPath);
            continue;
        }

        BaseData* current = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                char const* nickname = reader.GetValueString();
                unsigned baseID = Universe::GetBaseID(nickname);
                if (baseID == 0)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: base name %s is unknown in market data file %s",
                          g_BaseDataSource, 0x153, nickname, fullPath);
                }
                else
                {
                    current = GetBaseData(baseID);
                }
            }
            else if (reader.IsValue("MarketGood"))
            {
                unsigned goodID = 0;
                CGoodInfo const* info = GoodList::FindByNickname(reader.GetValueString(0));
                if (info != nullptr)
                    goodID = info->m_ID;

                // Retail assembles the record only once it has decided to keep the line.
                float valueLevel = 0.0f;        // index 1  -> record+0x14
                float valueRep = -1.0f;         // index 2  -> record+0x18
                int valueMinInventory = 0;      // index 3  -> record+0x08
                int valueMaxInventory = 0;         // index 4  -> record+0x0c
                int valueType = 0;              // index 5  -> record+0x10
                float valuePriceMult = 1.0f;    // index 6  -> feeds record+0x04

                if (!reader.IsValueEmpty(1))
                    valueLevel = reader.GetValueFloat(1);
                if (!reader.IsValueEmpty(2))
                    valueRep = reader.GetValueFloat(2);
                if (!reader.IsValueEmpty(3))
                    valueMinInventory = reader.GetValueInt(3);
                if (!reader.IsValueEmpty(4))
                    valueMaxInventory = reader.GetValueInt(4);
                if (!reader.IsValueEmpty(5))
                    valueType = reader.GetValueInt(5);
                if (!reader.IsValueEmpty(6))
                    valuePriceMult = reader.GetValueFloat(6);
                // Index 7 is read and discarded.
                if (!reader.IsValueEmpty(7))
                    reader.GetValueFloat(7);

                bool keep = false;
                if (goodID != 0 && current != nullptr)
                {
                    if (valueMinInventory != 0 || valueMaxInventory != 0 || valueType != 0 ||
                        valuePriceMult != 1.0f || valueLevel != 0.0f || valueRep != -1.0f)
                    {
                        keep = true;
                    }
                }

                if (keep)
                {
                    MarketGoodInfo market;
                    market.goodID = goodID;
                    // No null test of the good; the product of two floats is exact in a
                    // double, so it truncates as the x87 one does.
                    double const product =
                        (double)GoodList::FindByID(goodID)->m_Price * valuePriceMult;
                    market.price = (float)(int)product;
                    market.minInventory = valueMinInventory;
                    market.maxInventory = valueMaxInventory;
                    market.type = (TransactionType)valueType;
                    market.minLevel = valueLevel;
                    market.minRep = valueRep;

                    // Assign-over-existing, not insert-if-absent.
                    current->m_Market[goodID] = market;
                }
            }
            else
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Unknown ini data: [%s]  %s = %s in market .ini file - ignoring\n",
                      g_BaseDataSource, 0x1c2, reader.GetHeaderPtr(), reader.GetNamePtr(),
                      reader.GetValueString());
            }
        }
    }
    reader.Close();
}

// 06266110. The previous list is not destroyed -- it is simply overwritten, as in retail.
void __cdecl BaseDataListLoad()
{
    g_BaseDataList = new BaseDataList();
    g_BaseDataList->Load();
}

// 06266270: no null test of the global.
void __cdecl BaseDataListLoadMarketData(char const* relPath)
{
    g_BaseDataList->LoadMarketData(relPath);
}

void __cdecl BaseDataListDestroy()
{
    delete g_BaseDataList;
    g_BaseDataList = nullptr;
}

BaseDataList* __cdecl BaseDataListGet()
{
    return g_BaseDataList;
}
