// DllMain of the effects module: chooses the math implementation for the CPU and registers the
// effect components with DACOM.
//
// Retail: alchemy.dll.

#include "DACOM/DACOM.h"

#include "AlchemyInternal.h"
#include "Shared.h"
#include "Alchemy.h"
#include "FXRuntime.h"
#include "FXEffectArchetype.h"
#include "FXEffectObject.h"
#include "FXEffectLibrary.h"
#include "GenericFXObjectBase.h"
#include "Ramp.h"
#include "ComponentFactory.h"

// The CPU selection comes before the ordered factory, INI and pool startup.
// Retail: 0x06203b60
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        AlchemyImpl::SelectAlchemyMathImplementation();
        AlchemyImpl::InitializeAlchemyModule();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        AlchemyImpl::FreeAllAppearancePools();
    }
    return TRUE;
}
