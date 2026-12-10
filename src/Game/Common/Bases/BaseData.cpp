// Bases and their markets: MarketGoodInfo, BaseData, BaseDataList and the BaseDataList_* entry
// points.
//
// BaseData reads a base's INI (the Base and Room blocks) and owns its room data list; the list
// finds bases by id and nickname.
//
// Retail: Common.dll, Common\BaseData.cpp.

#include "Common/BaseData.h"
#include "Common/GoodList.h"
#include "Archetypes/GoodsInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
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

// Inlined into both callers (LoadMarketData, SetMarketGood). The 1.0f Price is the price
// multiplier's default leaking into the field it feeds; not a plausible price, but what the
// original stores.
// Retail: 0x06264950
MarketGoodInfo::MarketGoodInfo()
    : GoodID(0)
    , Price(1.0f)
    , MinInventory(0)
    , MaxInventory(0)
    , Type(TRANSACTION_BUY_AND_SELL)
    , MinLevel(0.0f)
    , MinRep(-1.0f)
{
}

// The copy constructor and operator= are defaulted in the header.
// Retail: 0x06264980
BaseData::BaseData()
    : BaseID(0)
    , StartRoomID(0)
    , PriceVariance(0.0f)
    , ShipRepairCost(0.33f)
{
}

// Retail: 0x06264a40
BaseData::~BaseData()
{
    for (std::list<RoomData*>::iterator it = Rooms.begin(); it != Rooms.end(); ++it)
        delete *it;
    Rooms.clear();
}

// Retail: 0x06261d90
unsigned BaseData::GetBaseID() const
{
    return BaseID;
}

float BaseData::GetPriceVariance() const
{
    return PriceVariance;
}

float BaseData::GetShipRepairCost() const
{
    return ShipRepairCost;
}

unsigned BaseData::GetStartLocation() const
{
    return StartRoomID;
}

// Retail: 0x06261dc0
std::map<unsigned, MarketGoodInfo> const* BaseData::GetMarket() const
{
    return &Market;
}

// Retail: 0x06261dd0
std::list<RoomData*>* BaseData::GetRoomDataList()
{
    return &Rooms;
}

// The same body as GetRoomDataList.
// Retail: 0x06261dd0
std::list<RoomData*> const* BaseData::GetConstRoomDataList() const
{
    return &Rooms;
}

// An all-default line is a no-op: it does not erase an existing entry. Otherwise the entry is
// overwritten whether or not the key was already there.
// Retail: 0x06264b60
void BaseData::SetMarketGood(unsigned goodID, int minInventory, int maxInventory,
                               TransactionType type, float priceMult, float minLevel,
                               float minRep)
{
    if (minInventory == 0 && maxInventory == 0 && type == TRANSACTION_BUY_AND_SELL &&
        priceMult == 1.0f && minLevel == 0.0f && minRep == -1.0f)
    {
        return;
    }

    // A good that does not exist has no price; the market is left as it is.
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    if (good == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Base 0x%08x: market good 0x%08x does not exist; the market "
              "entry is not set\n",
              g_BaseDataSource, __LINE__, BaseID, goodID);
        return;
    }

    MarketGoodInfo entry;
    entry.GoodID = goodID;
    // The product is exact in a double, so it truncates as the x87 one does.
    entry.Price = (float)(int)((double)good->Price * priceMult);
    entry.MinInventory = minInventory;
    entry.MaxInventory = maxInventory;
    entry.Type = type;
    entry.MinLevel = minLevel;
    entry.MinRep = minRep;

    Market[goodID] = entry;
}

// [Base]/[BaseInfo] block.
// Retail: 0x06264d80
void BaseData::ReadBaseBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            continue;
        if (reader->IsValue("start_room"))
        {
            char combined[0x100];
            sprintf(combined, "%X_%s", BaseID, reader->GetValueString());
            StartRoomID = CreateID(combined);
        }
        else if (reader->IsValue("price_variance"))
        {
            PriceVariance = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("ship_repair_cost"))
        {
            ShipRepairCost = reader->GetValueFloat(0);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini data in file %s\n",
                  g_BaseDataSource, 0x89, reader->GetFileName());
        }
    }
    if (StartRoomID == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base ini file %s\n",
              g_BaseDataSource, 0x90, reader->GetFileName());
    }
}

// [Room] block. The RoomData is new-ed and appended BEFORE the keys are read; when
// the block lacks a nickname or a file the never-initialised RoomData stays in the list, its
// Loaded whatever the heap held (RoomData's constructor does not write it), as in the
// original.
// Retail: 0x06264ea0
void BaseData::ReadRoomBlock(INIReader* reader)
{
    // As in the original, a (possibly null) pointer is appended either way.
    RoomData* room = new (std::nothrow) RoomData();
    Rooms.push_back(room);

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
        // Init copies both strings with MallocStrcpy; RoomData::Destroy frees them.
        char combined[0x100];
        sprintf(combined, "%X_%s", BaseID, nickname.c_str());
        room->Init(BaseID, CreateID(combined), nickname.c_str(), file.c_str());
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid [Room] entry in ini file %s, nickname or file is missing\n",
              g_BaseDataSource, 0xc1, reader->GetFileName());
    }
}

// BaseID is stored before the open.
// Retail: 0x06265100
void BaseData::ReadFromINI(char const* relPath, unsigned newBaseID)
{
    BaseID = newBaseID;

    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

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

// Copy ctor / operator= are defaulted.
// Retail: 0x06265450
BaseDataList::BaseDataList()
{
}

// Retail: 0x06265560
BaseDataList::~BaseDataList()
{
    for (std::list<BaseData*>::iterator it = m_Bases.begin(); it != m_Bases.end(); ++it)
        delete *it;
}

// Retail: 0x06265f80
BaseData* BaseDataList::GetBaseData(unsigned baseID) const
{
    std::map<unsigned, BaseData*>::const_iterator found = m_ByID.find(baseID);
    if (found != m_ByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base %u\n", g_BaseDataSource, 0x1e8,
          baseID);
    return nullptr;
}

// Retail: 0x06261260
std::list<BaseData*>* BaseDataList::GetBaseDataList()
{
    return &m_Bases;
}

// The same body as GetBaseDataList.
// Retail: 0x06261260
std::list<BaseData*> const* BaseDataList::GetConstBaseDataList() const
{
    return &m_Bases;
}

// The same body as GetUnloadedRoomData. It does not load the room.
// Retail: 0x06266080
RoomData* BaseDataList::GetRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %u\n", g_BaseDataSource, 0x1fc,
          roomID);
    return nullptr;
}

// Retail: 0x06266000
RoomData* BaseDataList::GetUnloadedRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %u\n", g_BaseDataSource, 0x1fc,
          roomID);
    return nullptr;
}

// A base without an ini keeps BaseID 0 (ReadFromINI is what stores it). The two maps are
// filled only after the whole walk, by insert, so the first of two equal keys wins.
// Retail: 0x06265780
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
        m_ByID.insert(std::pair<unsigned const, BaseData*>(data->BaseID, data));
        for (std::list<RoomData*>::iterator roomIt = data->Rooms.begin();
             roomIt != data->Rooms.end(); ++roomIt)
        {
            m_RoomByID.insert(std::pair<unsigned const, RoomData*>((*roomIt)->RoomID, *roomIt));
        }
    }
}

// An unknown "base" name only warns and leaves the current base as it was.
// Retail: 0x06265900
void BaseDataList::LoadMarketData(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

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
                    goodID = info->ID;

                // The record is assembled only once the line is kept.
                float valueLevel = 0.0f;        // index 1  -> MinLevel
                float valueRep = -1.0f;         // index 2  -> MinRep
                int valueMinInventory = 0;      // index 3  -> MinInventory
                int valueMaxInventory = 0;         // index 4  -> MaxInventory
                int valueType = 0;              // index 5  -> Type
                float valuePriceMult = 1.0f;    // index 6  -> feeds Price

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
                    market.GoodID = goodID;
                    // No null test of the good; the product of two floats is exact in a
                    // double, so it truncates as the x87 one does.
                    double const product =
                        (double)GoodList::FindByID(goodID)->Price * valuePriceMult;
                    market.Price = (float)(int)product;
                    market.MinInventory = valueMinInventory;
                    market.MaxInventory = valueMaxInventory;
                    market.Type = (TransactionType)valueType;
                    market.MinLevel = valueLevel;
                    market.MinRep = valueRep;

                    // Assign-over-existing, not insert-if-absent.
                    current->Market[goodID] = market;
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

// The previous list is not destroyed -- it is simply overwritten, as in the original.
// Retail: 0x06266110
void __cdecl BaseDataListLoad()
{
    g_BaseDataList = new BaseDataList();
    g_BaseDataList->Load();
}

// No null test of the global.
// Retail: 0x06266270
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
