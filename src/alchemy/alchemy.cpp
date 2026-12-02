// DllMain of the effects module: chooses the math implementation for the CPU and registers the
// effect components with DACOM.
//
// Retail: alchemy.dll.

#include "DACOM/DACOM.h"

#include "alchemy_types.h"
#include "alchemy_common.h"
#include "alchemy_alchemy.h"
#include "alchemy_fxruntime.h"
#include "alchemy_effectarchetype.h"
#include "alchemy_effectobject.h"
#include "alchemy_effectlibrary.h"
#include "alchemy_genericfx.h"
#include "alchemy_ramp.h"
#include "alchemy_factory.h"

// FUN_06203b60: CPU selection precedes ordered factory/INI/pool startup.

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
