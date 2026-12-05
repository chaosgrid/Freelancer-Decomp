// DataConfig: reads the [Data] section of the game's ini file at start-up, passes each entry to
// its loader, and loads the AI state graphs; shutdown frees what was loaded.
//
// Start-up and shutdown are reference counted. The declarations are in DataConfig.h.
//
// Retail: Common.dll, Common\DataConfig.cpp.

#include "Common/DataConfig.h"
#include "Common/Archetype.h"  // Archetype::Load* / Free / FreeExplosions
#include "Common/Fuse.h"      // FuseDB
#include "Common/PetalInterfaceDatabase.h"  // PetalDB_*
#include "Common/WeaponModDB.h"  // WeaponModDB_*
#include "Common/BaseData.h"       // BaseDataList_*
#include "Common/Constants.h"      // ReadConstants
#include "Common/GoodList.h"       // GoodList_*
#include "Common/Loadout.h"        // Loadout
#include "Common/INIReader.h"        // INI_Reader
#include "Common/CmnMisc.h"       // GetFileSysPath
#include "Common/NewCharDB.h"    // NewChar::TheDB
#include "Common/PubStateGraph.h"  // pub::StateGraph
#include "Common/RTCSlider.h"    // RtcSlider
#include "Common/Reputation.h" // Reputation::Startup / Shutdown
#include "Common/Universe.h"   // Universe::Startup / Shutdown
#include "DALib/DALib.h"             // DALib::g_Data
#include "DACOM/DACOM.h"             // FDUMP

// Helpers local to this file.
namespace
{
    const char g_DataConfigSource[] = "E:\\FL\\Scratch\\Source\\Common\\DataConfig.cpp";
    const unsigned long PATH_CHARS = 0x104;

    // DAT_063fcee8, the startup refcount.
    int g_DataConfigRefCount = 0;

    const char g_FmtEquipmentEmpty[] =
        "%s(%d) : *** WARNING: EQUIPMENT file '%s' contains no new definitions.\n";
    const char g_FmtSolarEmpty[] =
        "%s(%d) : *** WARNING: SOLAR file '%s' contains no new definitions.\n";
    const char g_FmtShipsEmpty[] =
        "%s(%d) : *** WARNING: SHIPS file '%s' contains no new definitions.\n";
    const char g_FmtAsteroidsEmpty[] =
        "%s(%d) : *** WARNING: ASTEROIDS file '%s' contains no new definitions.\n";
    const char g_FmtExplosionsEmpty[] =
        "%s(%d) : *** WARNING: Explosion file '%s' contains no new definitions.\n";
    const char g_FmtLoadoutsEmpty[] =
        "%s(%d) : *** WARNING: LOADOUTS file '%s' contains no new definitions.\n";

    int CallProgressCb(DataConfig::CProgressCB* progress, char const* valueString)
    {
        // Vtable slot 0.
        return progress->OnProgress(valueString);
    }

    void DispatchDataValue(INIReader& reader, Archetype::ICliObjFactory* factory)
    {
        char fullPath[PATH_CHARS];

        if (reader.IsValue("universe"))
        {
            // Relative path — Universe::Startup does GetFileSysPath internally.
            Universe::Startup(reader.GetValueString());
        }
        else if (reader.IsValue("constants"))
        {
            ReadConstants(reader.GetValueString());
        }
        else if (reader.IsValue("equipment"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadEquipment(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, g_FmtEquipmentEmpty, g_DataConfigSource, 0x5c, fullPath);
            }
        }
        else if (reader.IsValue("solar"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadSolar(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, g_FmtSolarEmpty, g_DataConfigSource, 0x68, fullPath);
            }
        }
        else if (reader.IsValue("ships"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadShips(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, g_FmtShipsEmpty, g_DataConfigSource, 0x75, fullPath);
            }
        }
        else if (reader.IsValue("asteroids"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadAsteroids(fullPath, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, g_FmtAsteroidsEmpty, g_DataConfigSource, 0x82, fullPath);
            }
        }
        else if (reader.IsValue("loadouts"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Loadout::Load(fullPath, false) == 0)
            {
                // Called through the FDUMP pointer with no test.
                g_Fdump(FDUMP_WARNING, g_FmtLoadoutsEmpty, g_DataConfigSource, 0x8e, fullPath);
            }
        }
        else if (reader.IsValue("bodyparts"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            LoadBodypartDescriptions(fullPath);
        }
        else if (reader.IsValue("costumes"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            LoadCostumeDescriptions(fullPath);
        }
        else if (reader.IsValue("bases"))
        {
            BaseDataListLoad();
        }
        else if (reader.IsValue("goods"))
        {
            GoodListLoad(reader.GetValueString());
        }
        else if (reader.IsValue("markets"))
        {
            BaseDataListLoadMarketData(reader.GetValueString());
        }
        else if (reader.IsValue("PetalDB"))
        {
            PetalDBLoad(reader.GetValueString());
        }
        else if (reader.IsValue("Groups"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            Reputation::Startup(fullPath);
        }
        else if (reader.IsValue("explosions"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadSimples(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, g_FmtExplosionsEmpty, g_DataConfigSource, 0xd3, fullPath);
            }
        }
        else if (reader.IsValue("fuses"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            FuseDB::AddFuseINIFile(fullPath);
        }
        else if (reader.IsValue("WeaponModDB"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            WeaponModDBLoad(fullPath);
        }
        else if (reader.IsValue("NewCharDB"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            // No null test.
            NewChar::g_TheDB->Load(fullPath);
        }
        else if (reader.IsValue("RtcSlider"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            RtcSlider::Load(fullPath);
        }
    }
} // namespace

int __cdecl DataConfig::Startup(char const* iniPath, Archetype::ICliObjFactory* factory,
                                CProgressCB* progress)
{
    // FUN_06308e60. No DALib::g_Data test.
    if (g_DataConfigRefCount != 0)
    {
        g_DataConfigRefCount += 1;
        return 0;
    }

    // Incremented before the open (a failed open still counts).
    g_DataConfigRefCount = 1;

    INIReader reader;
    bool abort = false;
    if (reader.Open(iniPath, false))
    {
        if (reader.ReadHeader())
        {
            do
            {
                // The abort byte is tested before each section.
                if (abort)
                    break;

                if (!reader.IsHeader("Data") || !reader.ReadValue())
                    continue;

                do
                {
                    // And before each value.
                    if (abort)
                        break;

                    // A non-zero callback answer aborts: the value is not dispatched, but
                    // the reader still advances once more before the loops leave.
                    if (progress != nullptr &&
                        CallProgressCb(progress, reader.GetValueString()) != 0)
                    {
                        abort = true;
                        continue;
                    }

                    DispatchDataValue(reader, factory);
                } while (reader.ReadValue());
            } while (reader.ReadHeader());
        }

        // After successful open (even on ProgressCB abort): state_graph binary.
        char stateGraphPath[PATH_CHARS];
        GetFileSysPath(stateGraphPath, "AI\\state_graph.db", nullptr);
        pub::StateGraph::LoadFromFile(stateGraphPath);
    }

    return abort ? 1 : 0;
}

void __cdecl DataConfig::Shutdown()
{
    // FUN_06309850. Shutdown without startup goes to -1 and skips the teardown.
    g_DataConfigRefCount -= 1;
    if (g_DataConfigRefCount != 0)
        return;

    pub::StateGraph::Free();
    Loadout::Free();
    Archetype::Free();
    Archetype::FreeExplosions();
    FreeCostumeDescriptions();
    GoodListDestroy();
    PetalDBDestroy();
    BaseDataListDestroy();
    Universe::Shutdown();
    Reputation::Shutdown();
    FuseDB::Shutdown();
    WeaponModDBDestroy();
    // No null test.
    NewChar::g_TheDB->Shutdown();
}
