// The component factory that several modules register from DllMain: retail's 0xC-byte object
// {vtable, reference count, registered name}, created with a count of 1.
//
// Every module carries its own copy of the three IUnknown slots; the copies agree in effect (the
// behavior of QueryInterface, AddRef and Release is described below). Derived factories add only
// CreateInstance and, in some modules, members after +0xC.
//
// Retail: every DACOM module; each carries its own factory copy.

#pragma once

#include "dacom.h"
#include "dacom_iids.h"

#include <cstring>
#include <new>

// The DACOM component factory several modules register from DllMain: retail's 0xC-byte object
// {vtable, reference count, registered name}, created with a count of 1. Every module carries
// its own copy of the three IUnknown slots (each module's retail addresses are given at its
// factory class); the copies agree in effect:
//   QueryInterface  *Out = 0, then an exact compare of the IID with "1.11_IComponentFactory"
//                   (REPE CMPSB over the 0x17 bytes including the terminator; no null test of
//                   Iid or Out), then *Out = this and AddRef.
//   AddRef          ++RefCount, returned.
//   Release         RefCount saturates at zero; on zero it is reset to 1 and the block freed
//                   with operator delete (a factory has no destructor). Returns the new count.
// Derived factories add only CreateInstance (and, in some modules, members after +0xC).
class CDacomComponentFactory : public IComponentFactory
{
public:
    explicit CDacomComponentFactory(const char* inName) : m_RefCount(1), m_Name(inName) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        *out = nullptr;
        if (std::strncmp(iid, Iids::g_ComponentFactory, sizeof(Iids::g_ComponentFactory)) != 0)
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

    unsigned long DACOM_API Release() override
    {
        if (m_RefCount > 0)
            --m_RefCount;
        const unsigned long remaining = m_RefCount;
        if (remaining == 0)
        {
            m_RefCount = 1;
            ::operator delete(this);
        }
        return remaining;
    }

    unsigned long m_RefCount; // +0x04
    const char* m_Name;       // +0x08  the registered component name
};

static_assert(sizeof(CDacomComponentFactory) == 0xC, "a retail factory is 0xC bytes");
static_assert(sizeof(Iids::g_ComponentFactory) == 0x17, "the IID compare covers 0x17 bytes");
