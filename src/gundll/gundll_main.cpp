// Entry point and exported functions of gundll.dll, the list-server client library.
//
// DllMain keeps the module handle. DllRegisterServer registers nothing (E_FAIL);
// DllUnregisterServer deletes HKCR\CLSID\{class id}\InprocServer32 and HKCR\CLSID\{class id} of
// every class of the table; DllCanUnloadNow always answers S_FALSE; DllGetClassObject hands out
// the class factory. The original's registration helper 0x100012d0 (InprocServer32 and
// ThreadingModel values) is called by nothing and has no counterpart here.
//
// Retail: gundll.dll, DllMain and exports (0x10001000..0x1000117f), registry removal
// (0x10001450..0x10001511).

#include "GunClassFactory.h"
#include "GunMemory.h"
#include "GunText.h"

#include <windows.h>

#include <new>
#include <string.h>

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

// 0x10001020 (export 1): E_FAIL; the original registers nothing.
STDAPI DllRegisterServer()
{
    return E_FAIL;
}

// 0x10001450: under HKEY_CLASSES_ROOT\CLSID (opened with RegCreateKeyExA, KEY_WRITE), deletes
// ClassText\InprocServer32 (its result is not tested) and then ClassText. S_OK when the second
// deletion succeeds, otherwise E_FAIL.
static HRESULT __stdcall GunUnregisterInprocServer(const char* ClassText)
{
    HKEY Key = nullptr;
    DWORD Disposition = 0;
    HRESULT Result = E_FAIL;
    if (RegCreateKeyExA(HKEY_CLASSES_ROOT, "CLSID", 0, nullptr, 0, KEY_WRITE, nullptr, &Key, &Disposition) ==
        ERROR_SUCCESS)
    {
        if (Key == nullptr)
            return E_FAIL;
        char SubKey[80];
        strcpy(SubKey, ClassText);
        strcat(SubKey, "\\InprocServer32");
        RegDeleteKeyA(Key, SubKey);
        if (RegDeleteKeyA(Key, ClassText) == ERROR_SUCCESS)
            Result = S_OK;
    }
    if (Key != nullptr)
        RegCloseKey(Key);
    return Result;
}

// 0x10001030 (export 2): every class of the table in turn; E_OUTOFMEMORY when the class id's
// text cannot be made (whatever the reason, 0x10001057), the first failure of the removal
// otherwise.
STDAPI DllUnregisterServer()
{
    for (unsigned long Index = 0; Index < sizeof(GGunClasses) / sizeof(GGunClasses[0]); ++Index)
    {
        char* ClassText = nullptr;
        GunGuidToAnsiAlloc(GGunClasses[Index].ClassId, &ClassText);
        if (ClassText == nullptr)
            return E_OUTOFMEMORY;
        const HRESULT Result = GunUnregisterInprocServer(ClassText);
        GunFree(ClassText);
        if (Result < 0)
            return Result;
    }
    return S_OK;
}

// 0x100010a0 (export 3): the original never reports that it can be unloaded.
STDAPI DllCanUnloadNow()
{
    return S_FALSE;
}

// 0x100010b0 (export 4): a new class factory for a class of the table, asked for InterfaceId
// (IClassFactory or IUnknown), then its creation reference released. Object is not written on a
// failure.
STDAPI DllGetClassObject(REFCLSID ClassId, REFIID InterfaceId, LPVOID* Object)
{
    if (Object == nullptr)
        return E_INVALIDARG;
    if (InterfaceId != IID_IClassFactory && InterfaceId != IID_IUnknown)
        return E_NOINTERFACE;
    unsigned long Index = 0;
    while (ClassId != *GGunClasses[Index].ClassId)
    {
        ++Index;
        if (Index >= sizeof(GGunClasses) / sizeof(GGunClasses[0]))
            return CLASS_E_CLASSNOTAVAILABLE;
    }
    CGunClassFactory* const Factory = new (std::nothrow) CGunClassFactory(Index);
    if (Factory == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT Result = Factory->QueryInterface(InterfaceId, Object);
    Factory->Release();
    return Result;
}
