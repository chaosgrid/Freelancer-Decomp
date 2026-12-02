// The method bodies of CFALMaterial and CFALBatchedMaterialFacet, and the global default
// instance. Declared in alchemy_material.h.
//
// Retail: alchemy.dll, ALMaterial.

#include "alchemy_material.h"

#include "alchemy_alchemy.h"
#include "alchemy_common.h"

namespace AlchemyImpl
{
    CFALMaterial g_DefaultALMaterial;

    // ---- CFALBatchedMaterialFacet ("1.11_IBatchedMaterial", object+4) -----

    Genresult DACOM_API CFALBatchedMaterialFacet::QueryInterface(const char* iid, void** out)
    {
        // LAB_06203440: this -= 4, then the outer QI (LAB_06203350).
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::AddRef()
    {
        // LAB_06203450 -> LAB_06203400.
        return m_Outer->AddRef();
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::Release()
    {
        // LAB_06203460 -> LAB_06203410.
        return m_Outer->Release();
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::CreateInnerMaterial(void* /*A*/)
    {
        // LAB_062032a0.
        return -1;
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::SetBatchBin(void* /*A*/)
    {
        // LAB_062032b0.
        return -1;
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::GetBatchBin(unsigned long* out)
    {
        // LAB_062032c0.
        *out = 1;
        return GR_OK;
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::Bind(void* /*A*/)
    {
        // LAB_06203300.
        return CFALMaterial::ApplyDefaultRenderPipelineState();
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::Teardown(void* /*A*/)
    {
        // LAB_06203310.
        return GR_OK;
    }

    Genresult DACOM_API CFALBatchedMaterialFacet::Submit(void* /*A*/, void* /*B*/, void* /*C*/,
                                                        void* /*D*/, void* /*E*/, void* /*F*/,
                                                        void* /*G*/)
    {
        // LAB_062032f0.
        return GR_OK;
    }

    // ---- CFALMaterial ("1.11_IMaterial", object+0) -------------------------

    Genresult DACOM_API CFALMaterial::QueryInterface(const char* iid, void** out)
    {
        // LAB_06203350: a 2-entry IID table walk ("1.11_IBatchedMaterial" -> offset 4,
        // "1.11_IMaterial" -> offset 0).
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

    unsigned long DACOM_API CFALMaterial::Release()
    {
        // LAB_06203410: re-arms the count to 1 at zero before freeing (FUN_062460e0).
        if (m_RefCount != 0)
            --m_RefCount;
        const unsigned long next = m_RefCount;
        if (next == 0)
        {
            m_RefCount = 1;
            delete this;
            return 0;
        }
        return next;
    }

    Genresult DACOM_API CFALMaterial::Initialize(void* /*A*/)
    {
        // LAB_062031d0.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::LoadFromFileSystem(void* /*A*/)
    {
        // LAB_062031e0.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::SaveProperties(void* /*A*/)
    {
        // LAB_062031f0.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::ApplyVerify(void* /*A*/, void* /*B*/)
    {
        // LAB_06203200.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::ResolveTextures(void* /*A*/)
    {
        // LAB_06203210.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::Bind(void* /*A*/)
    {
        // LAB_06203320.
        return ApplyDefaultRenderPipelineState();
    }

    Genresult DACOM_API CFALMaterial::Teardown(void* /*A*/)
    {
        // LAB_06203330.
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::Submit(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                            void* /*E*/, void* /*F*/, void* /*G*/)
    {
        // LAB_062032e0.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::SetName(void* /*A*/)
    {
        // LAB_06203220.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::GetName(void* /*A*/, void* /*B*/)
    {
        // LAB_06203230.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::CopyClassName(void* /*A*/, void* /*B*/)
    {
        // LAB_06203240.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::GetPassCount(unsigned long* out)
    {
        // LAB_06203250.
        *out = 1;
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::GetRenderFlags(unsigned long* out)
    {
        // LAB_062032d0.
        *out = 2;
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::GetParameterCount(unsigned long* out)
    {
        // LAB_06203260.
        *out = 0;
        return GR_OK;
    }

    Genresult DACOM_API CFALMaterial::GetParameterDescriptor(void* /*A*/, void* /*B*/)
    {
        // LAB_06203270.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::GetParameterValue(void* /*A*/, void* /*B*/)
    {
        // LAB_06203280.
        return -1;
    }

    Genresult DACOM_API CFALMaterial::SetParameterValue(void* /*A*/, void* /*B*/)
    {
        // LAB_06203290.
        return -1;
    }

    const char* __thiscall CFALMaterial::GetClassName()
    {
        // LAB_06203340 returns the class string without accessing the receiver.
        return "ALMaterial";
    }

    Genresult CFALMaterial::ApplyDefaultRenderPipelineState()
    {
        // FUN_0623f450 = ApplyParticleDrawRenderState (alchemy_alchemy.cpp). Both retail
        // callers (LAB_06203300, LAB_06203320) discard its result and return 0.
        ApplyParticleDrawRenderState();
        return GR_OK;
    }

} // namespace AlchemyImpl
