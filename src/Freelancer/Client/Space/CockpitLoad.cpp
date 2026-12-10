// The cockpit half of the in-flight init: resolves the player ship's cockpit ini, runs the
// cockpit camera loaders over it and loads the HUD elements.
//
// The declarations are in CockpitLoad.h.
//
// Retail: freelancer.exe, Client\space\space.cpp (the in-flight init).

#include "CockpitLoad.h"

#include "Common/CliArch.h"
#include "PlayerSpawn.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/HUD/HUD.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"

#include <cstddef>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The fallback when the ship archetype names no cockpit.
    static const char g_DefaultCockpitINIRel[] = "cockpits\\cockpit.ini";
    // The source file and line the fallback warning reports.
    static const char g_SpaceCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp";
    static const int NO_COCKPIT_WARNING_LINE = 0x5d5;

    // Empty (instance -1); nothing in this file binds a mesh to it.
    static CCockpitMeshHolder g_CockpitMeshHolder;

    bool g_CockpitResourceStringLoading = false;


    // The archetype of the ship behind the IObjRW. The object counts only when it is a
    // CLASS_SHIP. A failed test leaves null and, as in the original, it is dereferenced anyway.
    // Retail: 0x00543350
    Archetype::CRootArchetype* ShipArchetypeOf(IObjRW* objRW)
    {
        CEqObj* eqObj = nullptr;
        if (objRW == nullptr)
            return eqObj->GetArchetype();

        CBase* const base = static_cast<IObjInspectImpl*>(objRW);
        if (base != nullptr)
        {
            CEqObj* const candidate = static_cast<CEqObj*>(base->Cobject());
            if (candidate != nullptr && IsObjectClass(candidate, CObject::CLASS_SHIP))
                eqObj = candidate;
        }
        return eqObj->GetArchetype();
    }
} // namespace

bool InitPlayerCockpitSlice()
{
    // The player's IObjRW from the player ship watcher, or null.
    IObjRW* const objRW = ObjRwFromWatchable(GetPlayerShipWatcher());

    // As in the original, only the first character is tested; the path pointer itself is never
    // null-tested.
    Archetype::CRootArchetype* const arch = ShipArchetypeOf(objRW);
    const char* const cockpitPath =
        static_cast<Archetype::CCliShipArchetype*>(arch->Companion)->CockpitINI.Value;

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

    // The first-person loader is what loads the cockpit mesh.
    CSpaceApp::LoadCockpitCameras(fullPath);

    LoadHUDElementsFromINI();

    // The rest of the in-flight init continues in CSpaceApp::Init (SpaceApp.cpp).
    return true;
}

// Retail: 0x004c7290
void SetCockpitResourceStringLoading(bool loading)
{
    g_CockpitResourceStringLoading = loading;
}

bool IsCockpitResourceStringLoading()
{
    return g_CockpitResourceStringLoading;
}
