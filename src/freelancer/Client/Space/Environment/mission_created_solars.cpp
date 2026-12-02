// Loader of Universe\MissionCreatedSolars.ini, on first use.
//
// The data and its readers are described in mission_created_solars.h.
//
// Retail: freelancer.exe, the MissionCreatedSolars loader (static init LAB_00476bf0).

#include "Space/Environment/mission_created_solars.h"

#include "Common/FLIDMaker.h"    // CreateID
#include "Common/INIReader.h"   // INI_Reader
#include "Common/CmnMisc.h"  // GetFileSysPath

std::vector<MissionCreatedSolar> g_MissionCreatedSolars;
unsigned char g_MissionCreatedSolarsLoaded = 0;

void LoadMissionCreatedSolars()
{
    // FUN_00476c40
    if (g_MissionCreatedSolarsLoaded != 0)
        return;

    // The latch first, then the path against no file system.
    char path[0x104];
    g_MissionCreatedSolarsLoaded = 1;
    GetFileSysPath(path, "Universe\\MissionCreatedSolars.ini", nullptr);

    INIReader reader;
    if (!reader.Open(path, false))
        return;

    unsigned baseID = 0;
    int idsInfo = 0;
    Vector pos = {0.0f, 0.0f, 0.0f};
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("MissionCreatedSolar"))
            continue;

        bool hasBase = false;
        bool hasInfo = false;
        bool hasPos = false;
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                baseID = CreateID(reader.GetValueString());
                hasBase = true;
            }
            else if (reader.IsValue("ids_info"))
            {
                idsInfo = (int)reader.GetValueFloat(0);
                hasInfo = true;
            }
            else if (reader.IsValue("pos"))
            {
                pos.x = reader.GetValueFloat(0);
                pos.y = reader.GetValueFloat(1);
                pos.z = reader.GetValueFloat(2);
                hasPos = true;
            }

            // All three seen -> push the record, start over (tested after every key).
            if (!hasBase || !hasInfo || !hasPos)
                continue;

            MissionCreatedSolar record;
            record.baseID = baseID;
            record.pos = pos;
            record.idsInfo = idsInfo;
            g_MissionCreatedSolars.push_back(record);
            hasBase = false;
            hasInfo = false;
            hasPos = false;
        }
    }
}

bool FindMissionCreatedSolar(unsigned baseID, Vector* outPos, int* outIDsInfo)
{
    // FUN_00476fe0
    LoadMissionCreatedSolars();

    int const count = (int)g_MissionCreatedSolars.size();
    for (int index = 0; index < count; ++index)
    {
        MissionCreatedSolar const& record = g_MissionCreatedSolars[index];
        if (record.baseID != baseID)
            continue;
        *outPos = record.pos;
        *outIDsInfo = record.idsInfo;
        return true;
    }
    return false;
}
