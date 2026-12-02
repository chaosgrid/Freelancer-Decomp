// The cockpit half of the in-flight init: resolves the player ship's cockpit ini, runs the
// cockpit camera loaders over it and loads the HUD elements.
//
// The declarations are in cockpit_load.h.
//
// Retail: freelancer.exe, Client\space\space.cpp (the in-flight init FUN_0054ab40).

#include "Space/cockpit_load.h"

#include "Common/client_cliobj.h"
#include "Space/player_spawn.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"  // IObjInspectImpl
#include "Common/CmnMisc.h" // GetFileSysPath
#include "DACOM/DACOM.h"
#include "Space/HUD/hud_element_list.h"
#include "Space/Cameras/space_camera.h"

#include <cstddef>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    // .rdata 0x005e07bc -- the fallback when the ship archetype names no cockpit.
    static const char g_DefaultCockpitINIRel[] = "cockpits\\cockpit.ini";
    // .rdata 0x005e0704 and the line FUN_0054ab40 reports the fallback from.
    static const char g_SpaceCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp";
    static const int NO_COCKPIT_WARNING_LINE = 0x5d5;

    // Same `- 8` as everywhere else: the watcher holds the Watchable, eight bytes into the
    // IObjRW.
    const int WATCHABLE_OFFSET = 8;

    // Empty (instance -1); nothing in this file binds a mesh to it.
    static CCockpitMeshHolder g_CockpitMeshHolder;

    // FUN_004c7290 — .data:00673560.
    bool g_CockpitResourceStringLoading = false;


    // FUN_00543350 (thiscall on the IObjRW). The CEqObj is the IObjRW's +0x10, and it counts
    // only when its class word at +0x4c carries all of 0x503. A failed test leaves null and
    // retail dereferences it anyway, so no guard is added here either.
    Archetype::CRootArchetype* ShipArchetypeOf(IObjRW* objRW)
    {
        CEqObj* eqObj = nullptr;
        if (objRW == nullptr)
            return eqObj->m_Archetype;

        unsigned char* const base = reinterpret_cast<unsigned char*>(objRW) + 0x0c;
        if (base != nullptr)
        {
            CEqObj* const candidate =
                static_cast<CEqObj*>(static_cast<IObjInspectImpl*>(objRW)->m_Object);
            if (candidate != nullptr && IsObjectClass(candidate, CObject::CLASS_SHIP))
                eqObj = candidate;
        }
        return eqObj->m_Archetype;
    }
}

bool InitPlayerCockpitSlice()
{
    // The player's IObjRW -- the watcher at DAT_00679744 minus eight, or null.
    CWatchable* const watched = GetPlayerShipWatcher();
    IObjRW* const objRW =
        (watched != nullptr)
            ? reinterpret_cast<IObjRW*>(reinterpret_cast<unsigned char*>(watched) - WATCHABLE_OFFSET)
            : nullptr;

    // Retail tests only the first character -- the path pointer itself is never null-tested.
    Archetype::CRootArchetype* const arch = ShipArchetypeOf(objRW);
    const char* const cockpitPath =
        static_cast<Archetype::CCliShipArchetype*>(arch->m_Companion)->m_CockpitINI.m_Value;

    char fullPath[MAX_PATH];
    if (cockpitPath[0] == '\0')
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_SpaceCpp, NO_COCKPIT_WARNING_LINE,
              "ship has no cockpit definition");
        GetFileSysPath(fullPath, g_DefaultCockpitINIRel, nullptr);
    }
    else
    {
        GetFileSysPath(fullPath, cockpitPath, nullptr);
    }

    // The first-person loader (FUN_005173c0) is what loads the cockpit mesh.
    SpaceCameraLoadCockpit(fullPath);

    LoadHUDElementsFromINI(); // FUN_004c73d0

    // The rest of FUN_0054ab40 continues in space_app.cpp SpaceApp::Init.
    return true;
}

void SetCockpitResourceStringLoading(bool loading)
{
    g_CockpitResourceStringLoading = loading;
}

bool IsCockpitResourceStringLoading()
{
    return g_CockpitResourceStringLoading;
}
