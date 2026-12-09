// The class object of gundll.dll and its class table: DllGetClassObject hands out one factory per
// call, whose CreateInstance makes a connection object.
//
// Retail: gundll.dll, CGunClassFactory (0x10001180..0x100012bf, vtable 0x1004926c), class table
// 0x10050040.

#pragma once

#include <windows.h>
#include <unknwn.h>

// One entry of the class table (0x10050040, 0x10 bytes).
struct GunClassEntry
{
    const GUID* ClassID;
    HRESULT(__stdcall* Create)(IUnknown** object);    // +0x04 called by CreateInstance (0x10001269)
    const char* Name;                                 // +0x08 the registration's description
    const char* ThreadingModel;
};

// The table: one class, CLSID_GunConnection.
extern const GunClassEntry g_GunClasses[1];

// 0xc bytes, vtable 0x1004926c (IClassFactory).
class CGunClassFactory : public IClassFactory
{
public:
    // Reference count 1.
    explicit CGunClassFactory(unsigned long classIndexIn);

    // IUnknown and IClassFactory; E_NOINTERFACE (Object not written) for any other.
    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    // The count read back after the increment.
    ULONG __stdcall AddRef() override;
    // The block is freed at zero (no destructor).
    ULONG __stdcall Release() override;
    // CLASS_E_NOAGGREGATION with an outer object; otherwise the class's object is
    // made and asked for Iid, then its creation reference released.
    HRESULT __stdcall CreateInstance(IUnknown* outer, REFIID iid, void** object) override;
    // AddRef for a lock, Release for an unlock, on the factory itself. S_OK.
    HRESULT __stdcall LockServer(BOOL lock) override;

private:
    volatile long m_RefCount;
    unsigned long m_ClassIndex;    // +0x08 entry of g_GunClasses
};
