// Entry point and exported functions of gundll.dll, the list-server client library.
//
// DllMain keeps the module handle; DllRegisterServer and DllCanUnloadNow are the original's.
// This build has no class object and no registry removal: DllGetClassObject answers
// CLASS_E_CLASSNOTAVAILABLE and DllUnregisterServer E_NOTIMPL.
//
// Retail: gundll.dll, DllMain and exports (0x10001000..0x1000117f).

#include <windows.h>

// .data 0x10055020: the module handle, written on DLL_PROCESS_ATTACH.
HINSTANCE GGunModule = nullptr;

// 0x10001000
BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    (void)Reserved;
    if (Reason == DLL_PROCESS_ATTACH)
        GGunModule = Instance;
    return TRUE;
}

// 0x10001020 (export 1): registration is not implemented in the original either.
STDAPI DllRegisterServer()
{
    return E_FAIL;
}

// Export 2. Port-only: the original (0x10001030) deletes HKCR\CLSID\{class id}.
STDAPI DllUnregisterServer()
{
    return E_NOTIMPL;
}

// 0x100010a0 (export 3): the original never reports that it can be unloaded.
STDAPI DllCanUnloadNow()
{
    return S_FALSE;
}

// Export 4. Port-only: the original (0x100010b0) hands out its class factory.
STDAPI DllGetClassObject(REFCLSID ClassId, REFIID InterfaceId, LPVOID* Object)
{
    (void)ClassId;
    (void)InterfaceId;
    if (Object != nullptr)
        *Object = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}
