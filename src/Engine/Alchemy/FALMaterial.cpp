// The method bodies of CFALMaterial and CFALBatchedMaterialFacet, and the global default
// instance. Declared in FALMaterial.h.
//
// Retail: alchemy.dll, ALMaterial.

#include "FALMaterial.h"

#include "Alchemy.h"
#include "Shared.h"

namespace AlchemyImpl
{
    CFALMaterial g_DefaultALMaterial;

    // ---- CFALBatchedMaterialFacet ("1.11_IBatchedMaterial") -----

    // Retail: 0x06203440
    Genresult DACOM_API CFALBatchedMaterialFacet::QueryInterface(const char* iid, void** out)
    {
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::AddRef()
    {
        return m_Outer->AddRef();
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::Release()
    {
        return m_Outer->Release();
    }

    // Retail: 0x062032a0
    Genresult DACOM_API CFALBatchedMaterialFacet::CreateInnerMaterial(void* /*A*/)
    {
        return -1;
    }

    // Retail: 0x062032b0
    Genresult DACOM_API CFALBatchedMaterialFacet::SetBatchBin(void* /*A*/)
    {
        return -1;
    }

    // Retail: 0x062032c0
    Genresult DACOM_API CFALBatchedMaterialFacet::GetBatchBin(unsigned long* out)
    {
        *out = 1;
        return GR_OK;
    }

    // Retail: 0x06203300
    Genresult DACOM_API CFALBatchedMaterialFacet::Bind(void* /*A*/)
    {
        return CFALMaterial::ApplyDefaultRenderPipelineState();
    }

    // Retail: 0x06203310
    Genresult DACOM_API CFALBatchedMaterialFacet::Teardown(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x062032f0
    Genresult DACOM_API CFALBatchedMaterialFacet::Submit(void* /*A*/, void* /*B*/, void* /*C*/,
                                                        void* /*D*/, void* /*E*/, void* /*F*/,
                                                        void* /*G*/)
    {
        return GR_OK;
    }

    // ---- CFALMaterial ("1.11_IMaterial") -------------------------

    // Retail: 0x06203350
    Genresult DACOM_API CFALMaterial::QueryInterface(const char* iid, void** out)
    {
        // A two-entry IID table walk: "1.11_IBatchedMaterial" gives the facet,
        // "1.11_IMaterial" the object itself.
        if (Iids::EqualNoNullTest(iid, Iids::g_BatchedMaterial))
        {
            m_Facet.AddRef();
            *out = static_cast<IALBatchedMaterial*>(&m_Facet);
            return GR_OK;
        }
        if (Iids::EqualNoNullTest(iid, Iids::g_Material))
        {
            AddRef();
            *out = static_cast<IALMaterial*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06203410
    unsigned long DACOM_API CFALMaterial::Release()
    {
        // At zero the count is set back to 1 before the object is freed.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Retail: 0x062031d0
    Genresult DACOM_API CFALMaterial::Initialize(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x062031e0
    Genresult DACOM_API CFALMaterial::LoadFromFileSystem(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x062031f0
    Genresult DACOM_API CFALMaterial::SaveProperties(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203200
    Genresult DACOM_API CFALMaterial::ApplyVerify(void* /*A*/, void* /*B*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203210
    Genresult DACOM_API CFALMaterial::ResolveTextures(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203320
    Genresult DACOM_API CFALMaterial::Bind(void* /*A*/)
    {
        return ApplyDefaultRenderPipelineState();
    }

    // Retail: 0x06203330
    Genresult DACOM_API CFALMaterial::Teardown(void* /*A*/)
    {
        return GR_OK;
    }

    // Retail: 0x062032e0
    Genresult DACOM_API CFALMaterial::Submit(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                            void* /*E*/, void* /*F*/, void* /*G*/)
    {
        return -1;
    }

    // Retail: 0x06203220
    Genresult DACOM_API CFALMaterial::SetName(void* /*A*/)
    {
        return -1;
    }

    // Retail: 0x06203230
    Genresult DACOM_API CFALMaterial::GetName(void* /*A*/, void* /*B*/)
    {
        return -1;
    }

    // Retail: 0x06203240
    Genresult DACOM_API CFALMaterial::CopyClassName(void* /*A*/, void* /*B*/)
    {
        return -1;
    }

    // Retail: 0x06203250
    Genresult DACOM_API CFALMaterial::GetPassCount(unsigned long* out)
    {
        *out = 1;
        return GR_OK;
    }

    // Retail: 0x062032d0
    Genresult DACOM_API CFALMaterial::GetRenderFlags(unsigned long* out)
    {
        *out = 2;
        return GR_OK;
    }

    // Retail: 0x06203260
    Genresult DACOM_API CFALMaterial::GetParameterCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x06203270
    Genresult DACOM_API CFALMaterial::GetParameterDescriptor(void* /*A*/, void* /*B*/)
    {
        return -1;
    }

    // Retail: 0x06203280
    Genresult DACOM_API CFALMaterial::GetParameterValue(void* /*A*/, void* /*B*/)
    {
        return -1;
    }

    // Retail: 0x06203290
    Genresult DACOM_API CFALMaterial::SetParameterValue(void* /*A*/, void* /*B*/)
    {
        return -1;
    }

    // Retail: 0x06203340
    const char* __thiscall CFALMaterial::GetClassName()
    {
        // Returns the class string without accessing the receiver.
        return "ALMaterial";
    }

    Genresult CFALMaterial::ApplyDefaultRenderPipelineState()
    {
        // ApplyParticleDrawRenderState (Alchemy.cpp); both Bind methods then return GR_OK.
        ApplyParticleDrawRenderState();
        return GR_OK;
    }

} // namespace AlchemyImpl
