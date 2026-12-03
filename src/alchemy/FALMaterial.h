// CFALMaterial, the stub material that alchemy.dll builds at load, and its batched material
// facet. It answers "1.11_IMaterial" and "1.11_IBatchedMaterial" and is not one of the
// registered component names.
//
// Retail: alchemy.dll, ALMaterial.

#pragma once

#include "AlchemyInternal.h"

// CFALMaterial ("ALMaterial", retail 0x062031b0..0x06203460): a stub material that
// answers "1.11_IMaterial" (offset 0) and "1.11_IBatchedMaterial" (offset 4, adjustor
// thunks LAB_06203440/50/60). It is not one of the RegisterComponent names. Its
// interfaces are an alchemy-local shape (21 and 9 slots), smaller than flmaterials'
// IMaterial; the slot names follow the shared IMaterial / IBatchedMaterial ones.
// The refcount is at this+8; Release frees via FUN_062460e0.
//
// One global instance is built at DLL load by a CRT static initializer (LAB_062031b0,
// table DAT_06255000..0625504c). No code in alchemy.dll queries it; the consumer, if
// any, is outside the module (possibly the Alchemy.useMaterialBatcher path).
namespace AlchemyImpl
{
    class CFALMaterial;

    // Retail vtable2 (PTR_LAB_0624b334, "1.11_IBatchedMaterial"): a facet at object+4
    // whose QueryInterface/AddRef/Release delegate to the outer object.
    struct IALBatchedMaterial : IDAComponent
    {
        virtual Genresult DACOM_API CreateInnerMaterial(void* a) = 0;       // +0x0C LAB_062032a0, -1
        virtual Genresult DACOM_API SetBatchBin(void* a) = 0;               // +0x10 LAB_062032b0, -1
        virtual Genresult DACOM_API GetBatchBin(unsigned long* out) = 0;    // +0x14 LAB_062032c0, *Out=1
        virtual Genresult DACOM_API Bind(void* a) = 0;                      // +0x18 LAB_06203300
        virtual Genresult DACOM_API Teardown(void* a) = 0;                  // +0x1C LAB_06203310
        virtual Genresult DACOM_API Submit(void* a, void* b, void* c, void* d,
                                           void* e, void* f, void* g) = 0;  // +0x20 LAB_062032f0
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

    // Retail vtable1 (PTR_LAB_0624b358, "1.11_IMaterial").
    struct IALMaterial : IDAComponent
    {
        virtual Genresult DACOM_API Initialize(void* a) = 0;                // +0x0C LAB_062031d0
        virtual Genresult DACOM_API LoadFromFileSystem(void* a) = 0;        // +0x10 LAB_062031e0
        virtual Genresult DACOM_API SaveProperties(void* a) = 0;            // +0x14 LAB_062031f0
        virtual Genresult DACOM_API ApplyVerify(void* a, void* b) = 0;      // +0x18 LAB_06203200
        virtual Genresult DACOM_API ResolveTextures(void* a) = 0;           // +0x1C LAB_06203210
        virtual Genresult DACOM_API Bind(void* a) = 0;                      // +0x20 LAB_06203320
        virtual Genresult DACOM_API Teardown(void* a) = 0;                  // +0x24 LAB_06203330
        virtual Genresult DACOM_API Submit(void* a, void* b, void* c, void* d,
                                           void* e, void* f, void* g) = 0;  // +0x28 LAB_062032e0, -1
        virtual Genresult DACOM_API SetName(void* a) = 0;                   // +0x2C LAB_06203220, -1
        virtual Genresult DACOM_API GetName(void* a, void* b) = 0;          // +0x30 LAB_06203230, -1
        virtual Genresult DACOM_API CopyClassName(void* a, void* b) = 0;    // +0x34 LAB_06203240, -1
        virtual Genresult DACOM_API GetPassCount(unsigned long* out) = 0;   // +0x38 LAB_06203250, *Out=1
        virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0; // +0x3C LAB_062032d0, *Out=2
        virtual Genresult DACOM_API GetParameterCount(unsigned long* out) = 0; // +0x40 LAB_06203260, *Out=0
        virtual Genresult DACOM_API GetParameterDescriptor(void* a, void* b) = 0; // +0x44 LAB_06203270, -1
        virtual Genresult DACOM_API GetParameterValue(void* a, void* b) = 0; // +0x48 LAB_06203280, -1
        virtual Genresult DACOM_API SetParameterValue(void* a, void* b) = 0; // +0x4C LAB_06203290, -1
        // +0x50 LAB_06203340 -> "ALMaterial". Pops no stack argument, so __thiscall, as the
        // shared IMaterial::ClassName (render/IMaterial.h) declares the same slot.
        virtual const char* __thiscall GetClassName() = 0;
    };

    class CFALMaterial final : public IALMaterial
    {
    public:
        CFALMaterial() : m_Facet(this), m_RefCount(1) {}

        CFALBatchedMaterialFacet* Facet() { return &m_Facet; }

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

        // LAB_06203300 / LAB_06203320 call the same render/texture-stage
        // state block as BeginDraw (FUN_0623f450), then return success.
        static Genresult ApplyDefaultRenderPipelineState();

    private:
        // Both interface identities share m_RefCount. No retail ABI: the port's facet keeps an
        // outer pointer instead of relying on retail's object layout.
        CFALBatchedMaterialFacet m_Facet;
        unsigned long m_RefCount;
    };

    // The global instance (DAT_06257920/24/28) built by LAB_062031b0 at DLL load.
    extern CFALMaterial g_DefaultALMaterial;

} // namespace AlchemyImpl
