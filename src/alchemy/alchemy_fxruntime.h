// CFXRuntime, the g_FXRuntime component (IFxRuntime): holds the bindings that tie the effects
// module together (the Alchemy instance, the effect library and the mesh factory), and its
// aggregate facet.
//
// Retail: alchemy.dll.

#pragma once

#include "alchemy_types.h"
#include "alchemy_common.h"

namespace AlchemyImpl
{
    class CFXRuntime;

    class CFXRuntimeAggregate final : public IAggregateComponent
    {
    public:
        explicit CFXRuntimeAggregate(CFXRuntime* outer) : m_Outer(outer) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        Genresult DACOM_API Initialize() override
        {
            return GR_OK;
        }

    private:
        CFXRuntime* m_Outer;
    };

    class CFXRuntime final : public IFxRuntime
    {
    public:
        CFXRuntime()
            : m_Aggregate(this), m_Inner(this), m_Controller(&m_Inner)
        {
        }

        CFXRuntimeAggregate* Aggregate() { return &m_Aggregate; }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        void SetController(IDAComponent* outerUnknown)
        {
            m_Controller = outerUnknown != nullptr ? outerUnknown : &m_Inner;
        }
        IDAComponent* InnerUnknown() { return &m_Inner; }
        Genresult InitializeFromFactory(Aggdesc*) { return GR_OK; }

        Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) override;
        Genresult DACOM_API BindUnknown(void* value) override;
        Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) override;
        Genresult DACOM_API GetAlchemy(void** out) override;
        Genresult DACOM_API GetUnknown(void** out) override;
        Genresult DACOM_API GetEffectLibrary(void** out) override;
        Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) override;
        Genresult DACOM_API GetMeshFactory(void** out) override;

    private:
        class CInnerUnknown final : public IDAComponent
        {
        public:
            explicit CInnerUnknown(CFXRuntime* owner) : m_RefCount(1), m_Owner(owner) {}

            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;

        private:
            unsigned long m_RefCount;
            CFXRuntime* m_Owner;
        };

        CFXRuntimeAggregate m_Aggregate;
        CInnerUnknown m_Inner;
        IDAComponent* m_Controller;
        // The three bound pointers are module globals in retail (DAT_06257b98 / b94 /
        // b90), read directly by the particle appearance; see g_RuntimeAlchemy.
    };

} // namespace AlchemyImpl
