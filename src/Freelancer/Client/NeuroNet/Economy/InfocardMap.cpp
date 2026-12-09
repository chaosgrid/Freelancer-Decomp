// Loading, creating, destroying and querying the InfocardMap table. Declared in InfocardMap.h.
//
// Retail: freelancer.exe.

#include "InfocardMap.h"

#include "Common/INIReader.h"   // INI_Reader
#include "Common/CmnMisc.h"

InfocardMap* g_InfocardMap = nullptr;

// Retail: 0x004583a0
void InfocardMap::Load()
{
    char path[0x100];
    GetFileSysPath(path, "interface\\InfocardMap.ini", nullptr);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
    {
        return;
    }
    do
    {
        if (!reader.IsHeader("InfocardMapTable") || !reader.ReadValue())
        {
            continue;
        }
        do
        {
            if (!reader.IsValue("map"))
            {
                continue;
            }
            unsigned const key = (unsigned)(int)reader.GetValueFloat(0);
            InfocardMapEntry entry;
            entry.ExtraIDs = (int)reader.GetValueFloat(1);
            entry.ShowEquipment = 1;
            entry.ShowCommodities = 1;
            entry.ShowShips = 1;
            if (!reader.IsValueEmpty(2))
            {
                entry.ShowEquipment = (int)reader.GetValueFloat(2);
            }
            if (!reader.IsValueEmpty(3))
            {
                entry.ShowCommodities = (int)reader.GetValueFloat(3);
            }
            if (!reader.IsValueEmpty(4))
            {
                entry.ShowShips = (int)reader.GetValueFloat(4);
            }
            // FUN_00458d00: a key already in the tree keeps its first line.
            Entries.insert(std::pair<unsigned const, InfocardMapEntry>(key, entry));
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x00458790
void InfocardMapCreate()
{
    if (g_InfocardMap != nullptr)
    {
        return;
    }
    InfocardMap* const map = new InfocardMap();
    map->Load();
    g_InfocardMap = map;
}

// Retail: 0x00458860
void InfocardMapDestroy()
{
    InfocardMap* const map = g_InfocardMap;
    if (map == nullptr)
    {
        return;
    }
    delete map;
    g_InfocardMap = nullptr;
}

// Retail: 0x00458890
bool InfocardMapFind(unsigned key, InfocardMapEntry const** outEntry)
{
    InfocardMap const* const map = g_InfocardMap;
    if (map == nullptr)
    {
        return false;
    }
    std::map<unsigned, InfocardMapEntry>::const_iterator const it = map->Entries.find(key);
    if (it == map->Entries.end())
    {
        return false;
    }
    *outEntry = &it->second;
    return true;
}
