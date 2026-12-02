// The method bodies of CFXRuntime and its aggregate facet. Declared in alchemy_fxruntime.h.
//
// Retail: alchemy.dll.

#include "alchemy_fxruntime.h"

#include "alchemy_common.h"

namespace AlchemyImpl
{
    Genresult DACOM_API CFXRuntimeAggregate::QueryInterface(const char* iid, void** out)
    {
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFXRuntimeAggregate::AddRef() { return m_Outer->AddRef(); }

    unsigned long DACOM_API CFXRuntimeAggregate::Release() { return m_Outer->Release(); }

    Genresult DACOM_API CFXRuntime::CInnerUnknown::QueryInterface(const char* iid, void** out)
    {
        // LAB_062043a0: only IFxRuntime and IAggregateComponent are listed.
        if (Iids::EqualNoNullTest(iid, Iids::g_FXRuntime))
        {
            IFxRuntime* const interfaceObject = m_Owner;
            interfaceObject->AddRef();
            *out = interfaceObject;
            return GR_OK;
        }
        if (Iids::EqualNoNullTest(iid, Iids::g_AggregateComponent))
        {
            IAggregateComponent* const interfaceObject = &m_Owner->m_Aggregate;
            interfaceObject->AddRef();
            *out = interfaceObject;
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFXRuntime::CInnerUnknown::AddRef()
    {
        return ++m_RefCount;
    }

    unsigned long DACOM_API CFXRuntime::CInnerUnknown::Release()
    {
        if (m_RefCount != 0)
            --m_RefCount;
        const unsigned long next = m_RefCount;
        if (next != 0)
            return next;

        m_RefCount = 1;
        if (m_Owner != nullptr)
            delete m_Owner;
        return 0;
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

    Genresult DACOM_API CFXRuntime::BindAlchemy(IAlchemy* alchemy)
    {
        // LAB_0623b670 (DAT_06257b98): raw store, no AddRef / no Release of the
        // previous value.
        g_RuntimeAlchemy = alchemy;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::BindUnknown(void* value)
    {
        // LAB_0623b680 (DAT_06257b94): raw store, no AddRef / no Release.
        g_RuntimeUnknown = value;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::BindEffectLibrary(IFxEffectLibrary* library)
    {
        // LAB_0623b690 (DAT_06257b90): raw store, no AddRef / no Release.
        g_RuntimeEffectLibrary = library;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::GetAlchemy(void** out)
    {
        // LAB_0623b6b0: a miss leaves Out untouched. Reload the global after
        // AddRef, since the bound object's callback may change the binding.
        if (g_RuntimeAlchemy == nullptr)
            return GR_GENERIC;
        g_RuntimeAlchemy->AddRef();
        *out = g_RuntimeAlchemy;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::GetUnknown(void** out)
    {
        // LAB_0623b6e0: miss does not write Out; hit reloads after AddRef.
        if (g_RuntimeUnknown == nullptr)
            return GR_GENERIC;
        static_cast<IDAComponent*>(g_RuntimeUnknown)->AddRef();
        *out = g_RuntimeUnknown;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::GetEffectLibrary(void** out)
    {
        // LAB_0623b710: miss does not write Out; hit reloads after AddRef.
        if (g_RuntimeEffectLibrary == nullptr)
            return GR_GENERIC;
        g_RuntimeEffectLibrary->AddRef();
        *out = g_RuntimeEffectLibrary;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::BindMeshFactory(IFxMeshFactory* factory)
    {
        // LAB_0623b6a0: raw store, no AddRef / no Release of the previous.
        g_FXMeshFactory = factory;
        return GR_OK;
    }
    Genresult DACOM_API CFXRuntime::GetMeshFactory(void** out)
    {
        // LAB_0623b740: miss does not write Out; hit reloads after AddRef.
        if (g_FXMeshFactory == nullptr)
            return GR_GENERIC;
        g_FXMeshFactory->AddRef();
        *out = g_FXMeshFactory;
        return GR_OK;
    }

} // namespace AlchemyImpl
