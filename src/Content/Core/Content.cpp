// The module's entry points: DllMain, the CreateInstance factory that builds every Content
// controller by name, and DestroyInstance.
//
// CreateInstance (FUN_06eeec50) matches the name against the 23 controllers (GameSupport,
// SpaceSupport, BaseSupport, DestroyMission, SpacePop, BasePop, StoryLauncher, Story,
// Mission_01a .. Mission_13, GenericMission), each with its own factory function. The file
// also holds the GCS clamp switch and the lazily acquired 3DMathEngine the module shares.
//
// Retail: Content.dll, TU26 (CreateInstance, FUN_06eeec50).

#include "Core/ContentInternal.h"
#include "Core/ContentStaticIds.h" // TU26 static IDs 06eeea30..06eeec10
#include "Core/ContentDefaultId.h" // TU26 06eeec30

#include <cstdio>
#include <cstring>
#include <string.h>

HMODULE G_ContentModule = nullptr;

// Retail DAT_06fce76c.
unsigned int GContentNextUniqueId = 1;

namespace
{
    // Retail DAT_06fce368 starts at 01h and stores the inverse of GCS clamp.
    unsigned char G_bContentGcsClampDisabled = 1;
}

void __cdecl ContentSetGcsClampEnabled(unsigned char EnabledByte)
{
    // FUN_06eeba10.
    G_bContentGcsClampDisabled = EnabledByte == 0 ? 1 : 0;
}

bool __cdecl ContentIsGcsClampEnabled()
{
    // FUN_06eeba20.
    return G_bContentGcsClampDisabled == 0;
}

void __cdecl SpacePopSetGcsClampEnabled(unsigned char EnabledByte)
{
    // FUN_06f5cf60 is a tail jump to FUN_06eeba10.
    ContentSetGcsClampEnabled(EnabledByte);
}

I3DMathEngine* __cdecl ContentAcquire3DMathEngine()
{
    // FUN_06fa8fa0.
    FMathDesc Desc = { sizeof(FMathDesc), "3DMathEngine", nullptr };
    void* Instance = nullptr;
    ICOManager* Manager = DACOM_Acquire();
    Manager->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Instance);
    return static_cast<I3DMathEngine*>(Instance);
}

// Deviation from retail (docs/re/deviations.md): retail keeps one lazily filled engine pointer
// per source file, each filled by its own ContentAcquire3DMathEngine call the first time that file needs
// it, and every user inlines the fetch. The port keeps one.
I3DMathEngine* ContentMathEngine()
{
    static I3DMathEngine* Engine = nullptr;
    if (Engine == nullptr)
        Engine = ContentAcquire3DMathEngine();
    return Engine;
}

IDLL::IDLL()
{
}

IDLL::IDLL(IDLL const& /*Other*/)
{
}

IDLL& IDLL::operator=(IDLL const& /*Other*/)
{
    return *this;
}

IDLL::~IDLL()
{
}

namespace
{
    typedef IDLL* (*PCreateFactory)(char const* Name, unsigned int ControllerId,
                                    void const* Parms);

    struct FFactoryEntry
    {
        char const* Name;
        PCreateFactory Create;
    };

    // FUN_06eeec50: stricmp chain in this order; each name has its own operator new
    // size (GameSupport 8, SpaceSupport 4, BaseSupport 8, DestroyMission 0x29c,
    // SpacePop 8, BasePop 0x1c, StoryLauncher 8, Story 0x3c, Mission_01a 0x440,
    // Mission_01b 0x330, Mission_02..13 and GenericMission 0x32c) and its own ctor.
    // A failed new or an unknown name returns 0; first match wins.
    FFactoryEntry const G_Factories[] = {
        { "GameSupport", &CreateGameSupport },
        { "SpaceSupport", &CreateSpaceSupport },
        { "BaseSupport", &CreateBaseSupport },
        { "DestroyMission", &CreateDestroyMission },
        { "SpacePop", &CreateSpacePop },
        { "BasePop", &CreateBasePop },
        { "StoryLauncher", &CreateStoryLauncher },
        { "Story", &CreateStory },
        { "Mission_01a", &CreateMission01a },
        { "Mission_01b", &CreateMission01b },
        { "Mission_02", &CreateMission02 },
        { "Mission_03", &CreateMission03 },
        { "Mission_04", &CreateMission04 },
        { "Mission_05", &CreateMission05 },
        { "Mission_06", &CreateMission06 },
        { "Mission_07", &CreateMission07 },
        { "Mission_08", &CreateMission08 },
        { "Mission_09", &CreateMission09 },
        { "Mission_10", &CreateMission10 },
        { "Mission_11", &CreateMission11 },
        { "Mission_12", &CreateMission12 },
        { "Mission_13", &CreateMission13 },
        { "GenericMission", &CreateGenericMission },
    };

    int const G_FactoryCount = sizeof(G_Factories) / sizeof(G_Factories[0]);
    static_assert(G_FactoryCount == 23, "retail CreateInstance has 23 names");
}

IDLL* __cdecl CreateInstance(unsigned int ControllerId, char const* Name, void const* Parms)
{
    for (int Index = 0; Index < G_FactoryCount; ++Index)
    {
        if (_stricmp(Name, G_Factories[Index].Name) == 0)
        {
            return G_Factories[Index].Create(G_Factories[Index].Name, ControllerId, Parms);
        }
    }

    return nullptr;
}

void __cdecl DestroyInstance(IDLL* Instance)
{
    if (Instance != nullptr)
        delete Instance;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID /*Reserved*/)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        G_ContentModule = Instance;
        return TRUE;
    }

    if (Reason == DLL_PROCESS_DETACH)
    {
        G_ContentModule = nullptr;
        return TRUE;
    }

    return TRUE;
}
