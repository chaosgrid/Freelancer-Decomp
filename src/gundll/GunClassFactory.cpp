// The class object of gundll.dll and its class table.
//
// Retail: gundll.dll, CGunClassFactory (0x10001180..0x100012bf), class table 0x10050040.

#include "GunClassFactory.h"

#include "GunConnection.h"
#include "GunMemory.h"
#include "gun_api.h"

// 0x10050040: {&CLSID 0x1005006c, 0x10001560, "GUN 2.0 API Object" 0x10050058, "Both" 0x10050050}.
const FGunClassEntry GGunClasses[1] = {
    {&CLSID_GunConnection, &CGunConnection::CreateInstance, "GUN 2.0 API Object", "Both"},
};

// 0x10001180
CGunClassFactory::CGunClassFactory(unsigned long ClassIndexIn)
{
    RefCount = 1;
    ClassIndex = ClassIndexIn;
}

// 0x100011f0
HRESULT __stdcall CGunClassFactory::QueryInterface(REFIID Iid, void** Object)
{
    if (Iid != IID_IUnknown && Iid != IID_IClassFactory)
        return E_NOINTERFACE;
    AddRef();
    *Object = this;
    return S_OK;
}

// 0x100011a0
ULONG __stdcall CGunClassFactory::AddRef()
{
    InterlockedIncrement(&RefCount);
    return RefCount;
}

// 0x100011c0
ULONG __stdcall CGunClassFactory::Release()
{
    const long Count = InterlockedDecrement(&RefCount);
    if (Count == 0)
        GunFree(this);
    return Count;
}

// 0x10001240. Object is not written on a failure.
HRESULT __stdcall CGunClassFactory::CreateInstance(IUnknown* Outer, REFIID Iid, void** Object)
{
    IUnknown* Instance = nullptr;
    if (Outer != nullptr)
        return CLASS_E_NOAGGREGATION;
    HRESULT Result = GGunClasses[ClassIndex].Create(&Instance);
    if (Result < 0)
        return Result;
    Result = Instance->QueryInterface(Iid, Object);
    Instance->Release();
    return Result;
}

// 0x100012a0. An unlock can free the factory.
HRESULT __stdcall CGunClassFactory::LockServer(BOOL bLock)
{
    if (bLock)
        AddRef();
    else
        Release();
    return S_OK;
}
