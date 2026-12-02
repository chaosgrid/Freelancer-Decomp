// Loading, creating, destroying and querying the InfocardMap table. Declared in infocard_map.h.
//
// Retail: freelancer.exe.

#include "NeuroNet/Economy/infocard_map.h"

#include "Common/INIReader.h"   // INI_Reader
#include "Common/CmnMisc.h"  // GetFileSysPath

InfocardMap* g_InfocardMap = nullptr; // DAT_0066d320

void InfocardMap::Load()
{
    // FUN_004583a0.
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
            entry.extraIDs = (int)reader.GetValueFloat(1);
            entry.showEquipment = 1;
            entry.showCommodities = 1;
            entry.showShips = 1;
            if (!reader.IsValueEmpty(2))
            {
                entry.showEquipment = (int)reader.GetValueFloat(2);
            }
            if (!reader.IsValueEmpty(3))
            {
                entry.showCommodities = (int)reader.GetValueFloat(3);
            }
            if (!reader.IsValueEmpty(4))
            {
                entry.showShips = (int)reader.GetValueFloat(4);
            }
            // FUN_00458d00: a key already in the tree keeps its first line.
            m_Entries.insert(std::pair<unsigned const, InfocardMapEntry>(key, entry));
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

void InfocardMapCreate()
{
    // FUN_00458790.
    if (g_InfocardMap != nullptr)
    {
        return;
    }
    InfocardMap* const map = new InfocardMap();
    map->Load();
    g_InfocardMap = map;
}

void InfocardMapDestroy()
{
    // FUN_00458860.
    InfocardMap* const map = g_InfocardMap;
    if (map == nullptr)
    {
        return;
    }
    delete map;
    g_InfocardMap = nullptr;
}

bool InfocardMapFind(unsigned key, InfocardMapEntry const** outEntry)
{
    // FUN_00458890.
    InfocardMap const* const map = g_InfocardMap;
    if (map == nullptr)
    {
        return false;
    }
    std::map<unsigned, InfocardMapEntry>::const_iterator const it = map->m_Entries.find(key);
    if (it == map->m_Entries.end())
    {
        return false;
    }
    *outEntry = &it->second;
    return true;
}
