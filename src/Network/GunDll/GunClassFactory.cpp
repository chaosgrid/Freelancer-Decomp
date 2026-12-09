// The class object of gundll.dll and its class table.
//
// Retail: gundll.dll, CGunClassFactory (0x10001180..0x100012bf), class table 0x10050040.

#include "GunClassFactory.h"

#include "GunConnection.h"
#include "GunMemory.h"
#include "GunDll/GunDll.h"

// 0x10050040: {&CLSID 0x1005006c, 0x10001560, "GUN 2.0 API Object" 0x10050058, "Both" 0x10050050}.
const GunClassEntry g_GunClasses[1] = {
    {&CLSID_GunConnection, &CGunConnection::CreateInstance, "GUN 2.0 API Object", "Both"},
};

// Retail: 0x10001180
CGunClassFactory::CGunClassFactory(unsigned long classIndexIn)
{
    m_RefCount = 1;
    m_ClassIndex = classIndexIn;
}

// Retail: 0x100011f0
HRESULT __stdcall CGunClassFactory::QueryInterface(REFIID iid, void** object)
{
    if (iid != IID_IUnknown && iid != IID_IClassFactory)
        return E_NOINTERFACE;
    AddRef();
    *object = this;
    return S_OK;
}

// Retail: 0x100011a0
ULONG __stdcall CGunClassFactory::AddRef()
{
    InterlockedIncrement(&m_RefCount);
    return m_RefCount;
}

// Retail: 0x100011c0
ULONG __stdcall CGunClassFactory::Release()
{
    const long count = InterlockedDecrement(&m_RefCount);
    if (count == 0)
        GunFree(this);
    return count;
}

// Object is not written on a failure.
// Retail: 0x10001240
HRESULT __stdcall CGunClassFactory::CreateInstance(IUnknown* outer, REFIID iid, void** object)
{
    IUnknown* instance = nullptr;
    if (outer != nullptr)
        return CLASS_E_NOAGGREGATION;
    HRESULT result = g_GunClasses[m_ClassIndex].Create(&instance);
    if (result < 0)
        return result;
    result = instance->QueryInterface(iid, object);
    instance->Release();
    return result;
}

// An unlock can free the factory.
// Retail: 0x100012a0
HRESULT __stdcall CGunClassFactory::LockServer(BOOL lock)
{
    if (lock)
        AddRef();
    else
        Release();
    return S_OK;
}
