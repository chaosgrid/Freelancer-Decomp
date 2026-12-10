// The method bodies of CFXRuntime and its aggregate facet. Declared in FXRuntime.h.
//
// Retail: alchemy.dll.

#include "FXRuntime.h"

#include "Shared.h"

namespace AlchemyImpl
{
    Genresult DACOM_API CFXRuntimeAggregate::QueryInterface(const char* iid, void** out)
    {
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFXRuntimeAggregate::AddRef() { return m_Outer->AddRef(); }

    unsigned long DACOM_API CFXRuntimeAggregate::Release() { return m_Outer->Release(); }

    // Retail: 0x062043a0
    Genresult CFXRuntime::NonDelegatingQueryInterface(const char* iid, void** out)
    {
        // Only IFxRuntime and IAggregateComponent are listed.
        if (Iids::EqualNoNullTest(iid, Iids::g_FXRuntime))
        {
            IFxRuntime* const interfaceObject = this;
            interfaceObject->AddRef();
            *out = interfaceObject;
            return GR_OK;
        }
        if (Iids::EqualNoNullTest(iid, Iids::g_AggregateComponent))
        {
            IAggregateComponent* const interfaceObject = &m_Aggregate;
            interfaceObject->AddRef();
            *out = interfaceObject;
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    void CFXRuntime::DestroyFromInner()
    {
        delete this;
    }

    Genresult DACOM_API CFXRuntime::QueryInterface(const char* iid, void** out)
    {
        return m_Controller->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFXRuntime::AddRef()
    {
        return m_Controller->AddRef();
    }

    unsigned long DACOM_API CFXRuntime::Release()
    {
        return m_Controller->Release();
    }

    // Raw store, no AddRef / no Release of the previous value.
    // Retail: 0x0623b670
    Genresult DACOM_API CFXRuntime::BindAlchemy(IAlchemy* alchemy)
    {
        g_RuntimeAlchemy = alchemy;
        return GR_OK;
    }
    // Raw store, no AddRef / no Release.
    // Retail: 0x0623b680
    Genresult DACOM_API CFXRuntime::BindUnknown(void* value)
    {
        g_RuntimeUnknown = value;
        return GR_OK;
    }
    // Raw store, no AddRef / no Release.
    // Retail: 0x0623b690
    Genresult DACOM_API CFXRuntime::BindEffectLibrary(IFxEffectLibrary* library)
    {
        g_RuntimeEffectLibrary = library;
        return GR_OK;
    }
    // Retail: 0x0623b6b0
    Genresult DACOM_API CFXRuntime::GetAlchemy(void** out)
    {
        // A miss leaves out untouched. Reload the global after AddRef, since the bound
        // object's callback may change the binding.
        if (g_RuntimeAlchemy == nullptr)
            return GR_GENERIC;
        g_RuntimeAlchemy->AddRef();
        *out = g_RuntimeAlchemy;
        return GR_OK;
    }
    // Retail: 0x0623b6e0
    Genresult DACOM_API CFXRuntime::GetUnknown(void** out)
    {
        // Miss does not write out; hit reloads after AddRef.
        if (g_RuntimeUnknown == nullptr)
            return GR_GENERIC;
        static_cast<IDAComponent*>(g_RuntimeUnknown)->AddRef();
        *out = g_RuntimeUnknown;
        return GR_OK;
    }
    // Retail: 0x0623b710
    Genresult DACOM_API CFXRuntime::GetEffectLibrary(void** out)
    {
        // Miss does not write out; hit reloads after AddRef.
        if (g_RuntimeEffectLibrary == nullptr)
            return GR_GENERIC;
        g_RuntimeEffectLibrary->AddRef();
        *out = g_RuntimeEffectLibrary;
        return GR_OK;
    }
    // Raw store, no AddRef / no Release of the previous.
    // Retail: 0x0623b6a0
    Genresult DACOM_API CFXRuntime::BindMeshFactory(IFxMeshFactory* factory)
    {
        g_FXMeshFactory = factory;
        return GR_OK;
    }
    // Retail: 0x0623b740
    Genresult DACOM_API CFXRuntime::GetMeshFactory(void** out)
    {
        // Miss does not write out; hit reloads after AddRef.
        if (g_FXMeshFactory == nullptr)
            return GR_GENERIC;
        g_FXMeshFactory->AddRef();
        *out = g_FXMeshFactory;
        return GR_OK;
    }

} // namespace AlchemyImpl
