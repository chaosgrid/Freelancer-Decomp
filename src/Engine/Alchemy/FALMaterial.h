// CFALMaterial, the stub material that alchemy.dll builds at load, and its batched material
// facet. It answers "1.11_IMaterial" and "1.11_IBatchedMaterial" and is not one of the
// registered component names.
//
// Retail: alchemy.dll, ALMaterial.

#pragma once

#include "AlchemyInternal.h"

// CFALMaterial ("ALMaterial"): a stub material that answers "1.11_IMaterial" itself and
// "1.11_IBatchedMaterial" through its facet. It is not one of the RegisterComponent names.
// Its interfaces are an alchemy-local shape (21 and 9 methods), smaller than flmaterials'
// IMaterial; the method names follow the shared IMaterial / IBatchedMaterial ones.
//
// One global instance is built at DLL load by a static initializer. No code in alchemy.dll
// queries it; the consumer, if any, is outside the module (possibly the
// Alchemy.useMaterialBatcher path).
namespace AlchemyImpl
{
    class CFALMaterial;

    // The "1.11_IBatchedMaterial" interface: a facet whose QueryInterface/AddRef/Release
    // delegate to the outer object.
    struct IALBatchedMaterial : IDAComponent
    {
        virtual Genresult DACOM_API CreateInnerMaterial(void* a) = 0;
        virtual Genresult DACOM_API SetBatchBin(void* a) = 0;
        virtual Genresult DACOM_API GetBatchBin(unsigned long* out) = 0;
        virtual Genresult DACOM_API Bind(void* a) = 0;
        virtual Genresult DACOM_API Teardown(void* a) = 0;
        virtual Genresult DACOM_API Submit(void* a, void* b, void* c, void* d,
                                           void* e, void* f, void* g) = 0;
    };

    class CFALBatchedMaterialFacet final : public IALBatchedMaterial
    {
    public:
        explicit CFALBatchedMaterialFacet(CFALMaterial* outer) : m_Outer(outer) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API CreateInnerMaterial(void* a) override;
        Genresult DACOM_API SetBatchBin(void* a) override;
        Genresult DACOM_API GetBatchBin(unsigned long* out) override;
        Genresult DACOM_API Bind(void* a) override;
        Genresult DACOM_API Teardown(void* a) override;
        Genresult DACOM_API Submit(void* a, void* b, void* c, void* d, void* e, void* f,
                                   void* g) override;

    private:
        CFALMaterial* m_Outer;
    };

    // The "1.11_IMaterial" interface.
    struct IALMaterial : IDAComponent
    {
        virtual Genresult DACOM_API Initialize(void* a) = 0;
        virtual Genresult DACOM_API LoadFromFileSystem(void* a) = 0;
        virtual Genresult DACOM_API SaveProperties(void* a) = 0;
        virtual Genresult DACOM_API ApplyVerify(void* a, void* b) = 0;
        virtual Genresult DACOM_API ResolveTextures(void* a) = 0;
        virtual Genresult DACOM_API Bind(void* a) = 0;
        virtual Genresult DACOM_API Teardown(void* a) = 0;
        virtual Genresult DACOM_API Submit(void* a, void* b, void* c, void* d,
                                           void* e, void* f, void* g) = 0;
        virtual Genresult DACOM_API SetName(void* a) = 0;
        virtual Genresult DACOM_API GetName(void* a, void* b) = 0;
        virtual Genresult DACOM_API CopyClassName(void* a, void* b) = 0;
        virtual Genresult DACOM_API GetPassCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterDescriptor(void* a, void* b) = 0;
        virtual Genresult DACOM_API GetParameterValue(void* a, void* b) = 0;
        virtual Genresult DACOM_API SetParameterValue(void* a, void* b) = 0;
        // Returns "ALMaterial". __thiscall, as the shared IMaterial::ClassName
        // (Render/IMaterial.h) declares the same method.
        virtual const char* __thiscall GetClassName() = 0;
    };

    class CFALMaterial final : public IALMaterial
    {
    public:
        CFALMaterial() : m_Facet(this), m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Initialize(void* a) override;
        Genresult DACOM_API LoadFromFileSystem(void* a) override;
        Genresult DACOM_API SaveProperties(void* a) override;
        Genresult DACOM_API ApplyVerify(void* a, void* b) override;
        Genresult DACOM_API ResolveTextures(void* a) override;
        Genresult DACOM_API Bind(void* a) override;
        Genresult DACOM_API Teardown(void* a) override;
        Genresult DACOM_API Submit(void* a, void* b, void* c, void* d, void* e, void* f,
                                   void* g) override;
        Genresult DACOM_API SetName(void* a) override;
        Genresult DACOM_API GetName(void* a, void* b) override;
        Genresult DACOM_API CopyClassName(void* a, void* b) override;
        Genresult DACOM_API GetPassCount(unsigned long* out) override;
        Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
        Genresult DACOM_API GetParameterCount(unsigned long* out) override;
        Genresult DACOM_API GetParameterDescriptor(void* a, void* b) override;
        Genresult DACOM_API GetParameterValue(void* a, void* b) override;
        Genresult DACOM_API SetParameterValue(void* a, void* b) override;
        const char* __thiscall GetClassName() override;

        // Both Bind methods apply the same render and texture-stage state block as
        // BeginDraw (ApplyParticleDrawRenderState), then return success.
        static Genresult ApplyDefaultRenderPipelineState();

    private:
        // Both interfaces share m_RefCount. The facet keeps an outer pointer instead of
        // relying on the object layout.
        CFALBatchedMaterialFacet m_Facet;
        unsigned long m_RefCount;
    };

    // The global instance built at DLL load.
    extern CFALMaterial g_DefaultALMaterial;

} // namespace AlchemyImpl
