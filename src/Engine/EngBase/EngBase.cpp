// DllMain and component registration (Engine, Animation, Hardpoint, g_ChannelArchetype), the
// factory base class and the 3DMathEngine accessor.
//
// The typed animation channels are in TypedChannel.cpp.
//
// Retail: EngBase.dll.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <new>

#pragma comment(lib, "dacom.lib")

static_assert(sizeof(EngineComponentDesc) == 0x18, "creation descriptor 0x18");

// Always 0; factories destroy the object if nonzero.
// Retail: 0x0661d700
int DACOM_API EngBaseAggregationHook(void* desc)
{
    (void)desc;
    return 0;
}

// Variables local to this file.
namespace
{
    CI3DMathEngine* g_MathEngine = nullptr;
} // namespace

// Shared with Mixer.cpp; see EngBaseInternal.h for the per-site caches retail keeps instead.
CI3DMathEngine* Acquire3DMathEngine()
{
    if (g_MathEngine == nullptr)
        g_MathEngine = Create3DMathEngine();
    return g_MathEngine;
}

// Helpers local to this file.
namespace
{
    // Each component's registrar (FUN_066171d0, FUN_0661e620, FUN_06626e00, FUN_06621d90) allocates
    // its factory with operator new(0xC) and skips the registration when that fails.
    void RegisterFactory(CDacomComponentFactory* factory, const char* name, unsigned long priority)
    {
        if (factory == nullptr)
            return;
        ICOManager* dacom = DACOM_Acquire();
        if (dacom != nullptr)
        {
            dacom->RegisterComponent(factory, name,
                                     (void*)priority);
            factory->Release();
        }
        else
        {
            factory->Release();
        }
    }
} // namespace

void RegisterEngBaseComponents()
{
    RegisterFactory(new (std::nothrow) CAnimationFactory(g_NameAnimation), g_NameAnimation,
                    PRIORITY_ANIMATION);
    RegisterFactory(new (std::nothrow) CChannelArchetypeFactory(g_NameChannelArchetype),
                    g_NameChannelArchetype, PRIORITY_CHANNEL_ARCHETYPE);
    RegisterFactory(new (std::nothrow) CHardpointFactory(g_NameHardpoint), g_NameHardpoint,
                    PRIORITY_HARDPOINT);
    RegisterFactory(new (std::nothrow) CEngineFactory(g_NameEngine), g_NameEngine, PRIORITY_ENGINE);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID Reserved)
{
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        RegisterEngBaseComponents();
    }
    return TRUE;
}
