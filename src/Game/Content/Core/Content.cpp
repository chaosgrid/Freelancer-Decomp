// The module's entry points: DllMain, the CreateInstance factory that builds every Content
// controller by name, and DestroyInstance.
//
// CreateInstance matches the name against the 23 controllers (GameSupport,
// SpaceSupport, BaseSupport, DestroyMission, SpacePop, BasePop, StoryLauncher, Story,
// Mission_01a .. Mission_13, GenericMission), each with its own factory function. The file
// also holds the GCS clamp switch and the lazily acquired 3DMathEngine the module shares.
//
// Retail: Content.dll.

#include "ContentInternal.h"
#include "StaticIDs.h"
#include "DefaultID.h"

#include <cstdio>
#include <cstring>
#include <string.h>

HMODULE g_ContentModule = nullptr;

unsigned int g_ContentNextUniqueID = 1;

// Variables local to this file.
namespace
{
    // Starts at 1 and stores the inverse of the GCS clamp switch.
    unsigned char g_ContentGcsClampDisabled = 1;
} // namespace

// Retail: 0x06eeba10
void __cdecl ContentSetGcsClampEnabled(unsigned char enabledByte)
{
    g_ContentGcsClampDisabled = enabledByte == 0 ? 1 : 0;
}

// Retail: 0x06eeba20
bool __cdecl ContentIsGcsClampEnabled()
{
    return g_ContentGcsClampDisabled == 0;
}

// Retail: 0x06f5cf60
void __cdecl SpacePopSetGcsClampEnabled(unsigned char enabledByte)
{
    ContentSetGcsClampEnabled(enabledByte);
}

// The original keeps one lazily filled engine pointer per source file, each filled by its own
// Create3DMathEngine call the first time that file needs it, and every user fetches it in place.
// Here the module keeps one.
CI3DMathEngine* ContentMathEngine()
{
    static CI3DMathEngine* engine = nullptr;
    if (engine == nullptr)
        engine = Create3DMathEngine();
    return engine;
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

// Types and helpers local to this file.
namespace
{
    typedef IDLL* (*PCreateFactoryFn)(char const* name, unsigned int controllerID,
                                    void const* parms);

    struct FactoryEntry
    {
        char const* Name;
        PCreateFactoryFn Create;
    };

    // CreateInstance compares the name case-insensitively against the entries in this order;
    // the first match wins. A failed new or an unknown name returns null.
    FactoryEntry const g_Factories[] = {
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

    int const FACTORY_COUNT = sizeof(g_Factories) / sizeof(g_Factories[0]);
    static_assert(FACTORY_COUNT == 23, "retail CreateInstance has 23 names");
} // namespace

// Retail: 0x06eeec50
IDLL* __cdecl CreateInstance(unsigned int controllerID, char const* name, void const* parms)
{
    for (int index = 0; index < FACTORY_COUNT; ++index)
    {
        if (_stricmp(name, g_Factories[index].Name) == 0)
        {
            return g_Factories[index].Create(g_Factories[index].Name, controllerID, parms);
        }
    }

    return nullptr;
}

void __cdecl DestroyInstance(IDLL* instance)
{
    if (instance != nullptr)
        delete instance;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        g_ContentModule = instance;
        return TRUE;
    }

    if (reason == DLL_PROCESS_DETACH)
    {
        g_ContentModule = nullptr;
        return TRUE;
    }

    return TRUE;
}
