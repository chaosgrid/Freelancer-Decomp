// Entry point and exported functions of gundll.dll, the list-server client library.
//
// DllMain keeps the module handle. DllRegisterServer registers nothing (E_FAIL);
// DllUnregisterServer deletes HKCR\CLSID\{class id}\InprocServer32 and HKCR\CLSID\{class id} of
// every class of the table; DllCanUnloadNow always answers S_FALSE; DllGetClassObject hands out
// the class factory. The original's registration helper 0x100012d0 (InprocServer32 and
// threadingModel values) is called by nothing and has no counterpart here.
//
// Retail: gundll.dll, DllMain and exports (0x10001000..0x1000117f), registry removal
// (0x10001450..0x10001511).

#include "GunClassFactory.h"
#include "GunMemory.h"
#include "Text.h"

#include <windows.h>

#include <new>
#include <string.h>

// .data 0x10055020: the module handle, written on DLL_PROCESS_ATTACH.
HINSTANCE g_GunModule = nullptr;

// Retail: 0x10001000
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID Reserved)
{
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
        g_GunModule = instance;
    return TRUE;
}

// E_FAIL; the original registers nothing.
// Retail: 0x10001020
STDAPI DllRegisterServer()
{
    return E_FAIL;
}

// Helpers local to this file.
namespace
{
    // Under HKEY_CLASSES_ROOT\CLSID (opened with RegCreateKeyExA, KEY_WRITE), deletes
    // ClassText\InprocServer32 (its result is not tested) and then ClassText. S_OK when the second
    // deletion succeeds, otherwise E_FAIL.
    // Retail: 0x10001450
    HRESULT __stdcall GunUnregisterInprocServer(const char* classText)
    {
        HKEY key = nullptr;
        DWORD disposition = 0;
        HRESULT result = E_FAIL;
        if (RegCreateKeyExA(HKEY_CLASSES_ROOT, "CLSID", 0, nullptr, 0, KEY_WRITE, nullptr, &key, &disposition) ==
            ERROR_SUCCESS)
        {
            if (key == nullptr)
                return E_FAIL;
            char subKey[80];
            strcpy(subKey, classText);
            strcat(subKey, "\\InprocServer32");
            RegDeleteKeyA(key, subKey);
            if (RegDeleteKeyA(key, classText) == ERROR_SUCCESS)
                result = S_OK;
        }
        if (key != nullptr)
            RegCloseKey(key);
        return result;
    }
} // namespace

// 0x10001030 (export 2): every class of the table in turn; E_OUTOFMEMORY when the class id's
// text cannot be made (whatever the reason, 0x10001057), the first failure of the removal
// otherwise.
STDAPI DllUnregisterServer()
{
    for (unsigned long index = 0; index < sizeof(g_GunClasses) / sizeof(g_GunClasses[0]); ++index)
    {
        char* classText = nullptr;
        GunGUIDToAnsiAlloc(g_GunClasses[index].ClassID, &classText);
        if (classText == nullptr)
            return E_OUTOFMEMORY;
        const HRESULT result = GunUnregisterInprocServer(classText);
        GunFree(classText);
        if (result < 0)
            return result;
    }
    return S_OK;
}

// The original never reports that it can be unloaded.
// Retail: 0x100010a0
STDAPI DllCanUnloadNow()
{
    return S_FALSE;
}

// A new class factory for a class of the table, asked for InterfaceId
// (IClassFactory or IUnknown), then its creation reference released. Object is not written on a
// failure.
// Retail: 0x100010b0
STDAPI DllGetClassObject(REFCLSID classID, REFIID interfaceID, LPVOID* object)
{
    if (object == nullptr)
        return E_INVALIDARG;
    if (interfaceID != IID_IClassFactory && interfaceID != IID_IUnknown)
        return E_NOINTERFACE;
    unsigned long index = 0;
    while (classID != *g_GunClasses[index].ClassID)
    {
        ++index;
        if (index >= sizeof(g_GunClasses) / sizeof(g_GunClasses[0]))
            return CLASS_E_CLASSNOTAVAILABLE;
    }
    CGunClassFactory* const factory = new (std::nothrow) CGunClassFactory(index);
    if (factory == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = factory->QueryInterface(interfaceID, object);
    factory->Release();
    return result;
}
