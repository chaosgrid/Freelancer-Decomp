// The material classes of Shading.dll: parameter schemas and property tables, bind, submit and
// teardown of every material type through the fixed-function pipeline, and the render-state tables
// they apply. Declared in Material.h; BatchedMaterial is in BatchedMaterial.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\AtmosphereMaterial.cpp.

#include "Material.h"
#include "Port/BitCast.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/Slots.h"
#include "Render/FvfSize.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

// Helpers local to this file.
namespace
{
    // Retail Shading.dll state tables: 0-terminated {state, value} pairs (render-state or
    // texture-stage-state); the name suffix is the DAT_ address.
    const unsigned long g_DetailTable_06ed188c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_DetailTable_06ed18ac[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long g_DetailTable_06ed18dc[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_DetailTable_06ed1914[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailTable_06ed194c[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailTable_06ed1e7c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_DetailTable_06ed1e9c[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long g_DetailTable_06ed1ecc[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_DetailTable_06ed1f04[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailTable_06ed1f3c[] = {
        D3DTSS_COLOROP, D3DTOP_SELECTARG1, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_DetailTable_06ed1f74[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailTable_06ed220c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_DetailTable_06ed222c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long g_DetailTable_06ed225c[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_DetailTable_06ed2294[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailTable_06ed22cc[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    // LAB_06eb81e0.
    const unsigned long g_DetailMapTable_06ed1a9c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_DetailMapTable_06ed1abc[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_DetailMapTable_06ed1af4[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_DetailMapTable_06ed1b2c[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    // State tables for the material Bind callbacks.
    const unsigned long g_BindTable_06ed209c[] = {
        D3DRS_COLORVERTEX, FALSE, 0, 0};
    const unsigned long g_BindTable_06ed20ac[] = {
        D3DTSS_COLOROP, D3DTOP_SELECTARG1, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_BindTable_06ed20e4[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_BindTable_06ed206c[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR, D3DRS_DESTBLEND, D3DBLEND_ZERO, 0, 0};

    const unsigned long g_BindTable_06ed26dc[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_BindTable_06ed2714[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_BindTable_06ed26ac[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long g_BindTable_06ed268c[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};

    const unsigned long g_BindTable_06ed1484[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_BindTable_06ed14a4[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_BindTable_06ed14dc[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_BindTable_06ed1514[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    const unsigned long g_BindTable_06ed16cc[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long g_BindTable_06ed16ec[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_BindTable_06ed1724[] = {
        D3DTSS_COLOROP, D3DTOP_ADD, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_BindTable_06ed175c[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    const unsigned long g_BindTable_06ed1c84[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_BindTable_06ed1cbc[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long g_BindTable_06ed1c54[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_ONE, D3DRS_DESTBLEND, D3DBLEND_ONE, 0, 0};

    // FUN_06eb7120: one texture block, four calls in the original order.
    void BindDetailTexture(IRenderPipeline* pipeline, const TexBlock& block,
                           unsigned long stage)
    {
        pipeline->SetTextureStageTexture((int)stage,
                                        (void*)(block.handle));
        pipeline->SetTextureStageState((int)stage, D3DTSS_TEXCOORDINDEX,
                                      block.flags >= 4 ? block.flags - 4 : 0);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSU, block.addressU + 1);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSV, block.addressV + 1);
    }

    void ApplyDetailTable(IRenderPipeline* pipeline, const unsigned long* table,
                          bool textureStage, unsigned long stage)
    {
        for (unsigned long index = 0; table[index] != 0; index += 2)
        {
            if (textureStage)
                pipeline->SetTextureStageState((int)stage, table[index], table[index + 1]);
            else
                pipeline->SetRenderState((D3DRENDERSTATETYPE)table[index], table[index + 1]);
        }
    }

    void BindMaterialAndContext(IRenderPipeline* pipeline, const float* material,
                                MaterialSubmitContext* context)
    {
        SetMaterialBlock(pipeline, material);
        if (context != nullptr)
        {
            const RpVertexSrcDesc* source = (context)->sourceVertices;
            if (source != nullptr && source->diffuse.base != nullptr)
                pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
        }
    }

    void SetDetailTileTransform(IRenderPipeline* pipeline, float tileRate)
    {
        // Only elements 0 and 5 are written after the sixteen-dword zero fill.
        float matrix[16] = {};
        matrix[0] = tileRate;
        matrix[5] = tileRate;
        pipeline->SetTextureStageTransform(1, matrix);
    }
} // namespace

bool CDetailMap2PassMaterial::ApplyDetailPassState(unsigned long pass)
{
    // FUN_06eb71f0: +0x74 is the pass count, +0x79 is stage-1 verification.
    if (m_DetailPassCount == 1)
    {
        SetMaterialBlock(m_Pipeline, &m_DiffuseR);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed18dc, true, 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed194c, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed188c, false, 0);
        return true;
    }
    if (pass == 0)
    {
        SetMaterialBlock(m_Pipeline, &m_DiffuseR);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed18dc, true, 0);
        unsigned long disabledStage = 1;
        if (m_DetailSecondStageVerified)
        {
            BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
            ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1914, true, 1);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
            disabledStage = 2;
        }
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed194c, true, disabledStage);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed188c, false, 0);
    }
    else if (pass == 1 && m_DetailSecondStageVerified)
    {
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed194c, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed18ac, false, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    return true;
}

bool CIllumDetailMapMaterial::ApplyIllumDetailPassState(unsigned long pass)
{
    // FUN_06eb9b10: no pass-count test; pass 1 always uses the third block.
    if (pass == 0)
    {
        SetMaterialBlock(m_Pipeline, &m_DiffuseR);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1ecc, true, 0);
        unsigned long disabledStage = 1;
        if (m_DetailSecondStageVerified)
        {
            BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
            ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f04, true, 1);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
            disabledStage = 2;
        }
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f74, true, disabledStage);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1e7c, false, 0);
    }
    else if (pass == 1)
    {
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f3c, true, 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f04, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f74, true, 2);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1e9c, false, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
    return true;
}

bool CMasked2DetailMapMaterial::ApplyMaskedDetailPassState(unsigned long pass)
{
    // FUN_06ebb890: mode 1 ignores the requested pass.
    if (m_DetailPassCount == 1)
    {
        SetMaterialBlock(m_Pipeline, &m_DiffuseR);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed225c, true, 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed22cc, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed220c, false, 0);
        return true;
    }
    if (pass == 0)
    {
        SetMaterialBlock(m_Pipeline, &m_DiffuseR);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed225c, true, 0);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed2294, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed22cc, true, 2);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed220c, false, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
    }
    else if (pass == 1)
    {
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed2294, true, 1);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed22cc, true, 2);
        ApplyDetailTable(m_Pipeline, g_DetailTable_06ed222c, false, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
    return true;
}

// Constants local to this file.
namespace
{
    // Raw retail tables at 06ed1140/1178 and 06ed23fc/2434 are identical.
    const unsigned long g_AtmosphereNebulaTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long g_AtmosphereNebulaTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    // Raw retail RS tables 06ed1100 and 06ed23cc.
    const unsigned long g_AtmosphereRs[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long g_NebulaRs[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_ONE, 0, 0};
} // namespace

// FUN_06eb2a60 clears only metadata, tags and first payload words.
ShadingPropertyRecord* ShadingPropertyRecord::Construct()
{
    current.m_Type = MATERIAL_PARAM_NONE;
    current.m_Payload0 = 0;
    minimum.m_Type = MATERIAL_PARAM_NONE;
    minimum.m_Payload0 = 0;
    maximum.m_Type = MATERIAL_PARAM_NONE;
    maximum.m_Payload0 = 0;
    flags = 0;
    name = nullptr;
    description = nullptr;
    callback = nullptr;
    return this;
}

// Helpers local to this file.
namespace
{
// Shared contiguous property schemas; lazy initialization publishes the guard first.
char g_PropertyMetadata_06ed56c4[4] = {};
ShadingPropertyRecord g_AtmospherePropertySchema[9] = {};
bool g_AtmospherePropertySchemaInitialized = false;

// Single-pass and detail families share their respective contiguous property tables.
ShadingPropertyRecord g_SinglePassPropertySchema[10] = {};
bool g_SinglePassPropertySchemaInitialized = false;
ShadingPropertyRecord g_IllumDetailPropertySchema[18] = {};
bool g_IllumDetailPropertySchemaInitialized = false;
ShadingPropertyRecord g_MaskedDetailPropertySchema[18] = {};
bool g_MaskedDetailPropertySchemaInitialized = false;
ShadingPropertyRecord g_BtDetailPropertySchema[13] = {};
bool g_BtDetailPropertySchemaInitialized = false;
ShadingPropertyRecord g_DetailMapPropertySchema[13] = {};
bool g_DetailMapPropertySchemaInitialized = false;
ShadingPropertyRecord g_Detail2PassPropertySchema[13] = {};
bool g_Detail2PassPropertySchemaInitialized = false;
ShadingPropertyRecord g_EcEtPropertySchema[5] = {};
bool g_EcEtPropertySchemaInitialized = false;
ShadingPropertyRecord g_DcDtEtPropertySchema[9] = {};
bool g_DcDtEtPropertySchemaInitialized = false;
ShadingPropertyRecord g_NebulaPropertySchema[4] = {};
bool g_NebulaPropertySchemaInitialized = false;
ShadingPropertyRecord g_LightMapPropertySchema[4] = {};
bool g_LightMapPropertySchemaInitialized = false;

void ConstructPropertyRecords(ShadingPropertyRecord* records, unsigned long count)
{
    for (unsigned long index = 0; index < count; ++index)
        records[index].Construct();
}

// All schema on-exit bodies clear the COM pointer before calling Release.
void ReleaseSchemaPayload(ShadingPropertyValue& value)
{
    if (value.m_Type == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* component = reinterpret_cast<IDAComponent*>(value.m_Payload0);
        value.m_Payload0 = 0;
        if (component != nullptr)
            component->Release();
        value.m_Payload0 = 0;
    }
    else
        value.ReleaseOwnedPayload();
}

void DestroyPropertyRecords(ShadingPropertyRecord* records, unsigned long count)
{
    for (unsigned long remaining = count; remaining != 0; --remaining)
    {
        ShadingPropertyRecord& record = records[remaining - 1];
        record.flags = 0;
        record.name = nullptr;
        record.description = nullptr;
        record.callback = nullptr;
        ReleaseSchemaPayload(record.maximum);
        ReleaseSchemaPayload(record.minimum);
        ReleaseSchemaPayload(record.current);
    }
}

void DestroyAtmospherePropertySchema()
{
    DestroyPropertyRecords(g_AtmospherePropertySchema, 9);
}

void DestroySinglePassPropertySchema()
{
    DestroyPropertyRecords(g_SinglePassPropertySchema, 10);
}

void DestroyIllumDetailPropertySchema()
{
    DestroyPropertyRecords(g_IllumDetailPropertySchema, 18);
}

void DestroyEcEtPropertySchema()
{
    DestroyPropertyRecords(g_EcEtPropertySchema, 5);
}

void DestroyDcDtEtPropertySchema()
{
    DestroyPropertyRecords(g_DcDtEtPropertySchema, 9);
}

void SetAtmospherePropertyRecord(ShadingPropertyRecord& record, unsigned long flags,
                                 const char* name, const char* description,
                                 unsigned long currentType, const void* current,
                                 unsigned long minimumType, const void* minimum,
                                 unsigned long maximumType, const void* maximum)
{
    record.flags = flags;
    record.name = name;
    record.description = description;
    record.callback = g_PropertyMetadata_06ed56c4;
    record.current.Assign(currentType, current);
    record.minimum.Assign(minimumType, minimum);
    record.maximum.Assign(maximumType, maximum);
}

void SetSinglePassPropertyRecord(ShadingPropertyRecord& record, unsigned long flags,
                                 const char* name, const char* description,
                                 unsigned long currentType, const void* current,
                                 unsigned long minimumType, const void* minimum,
                                 unsigned long maximumType, const void* maximum)
{
    record.flags = flags;
    record.name = name;
    record.description = description;
    // Retail stores the address 06ed56c4 itself, not its contents.
    record.callback = g_PropertyMetadata_06ed56c4;
    record.current.Assign(currentType, current);
    record.minimum.Assign(minimumType, minimum);
    record.maximum.Assign(maximumType, maximum);
}

void InitializeAtmospherePropertySchema()
{
    if (!g_AtmospherePropertySchemaInitialized)
    {
        g_AtmospherePropertySchemaInitialized = true;
        ConstructPropertyRecords(g_AtmospherePropertySchema, 9);
        std::atexit(DestroyAtmospherePropertySchema);
    }
    if (g_AtmospherePropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    static const unsigned long payload1_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload1_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload1_2[] = {0x41200000, 0x41200000, 0x41200000};
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, payload1_0,
                                MATERIAL_PARAM_VECTOR3, payload1_1,
                                MATERIAL_PARAM_VECTOR3, payload1_2);
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_NAME], 0x0, "Dt_name", "Fade 1D Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_WRAP], 0x0, "Dt_flags", "Fade 1D Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Fade 1D Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (void*)2,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Fade 1D Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (void*)2,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    static const unsigned long payload6_0[] = {0x3F800000};
    static const unsigned long payload6_1[] = {0xFF7FFFFF};
    static const unsigned long payload6_2[] = {0x7F7FFFFF};
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_FADE_OFF], 0x0, "Fade", "Fade Off",
                                MATERIAL_PARAM_FLOAT, payload6_0,
                                MATERIAL_PARAM_FLOAT, payload6_1,
                                MATERIAL_PARAM_FLOAT, payload6_2);
    static const unsigned long payload7_0[] = {0x3F400000};
    static const unsigned long payload7_1[] = {0xFF7FFFFF};
    static const unsigned long payload7_2[] = {0x7F7FFFFF};
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_ALPHA], 0x0, "Alpha", "Alpha",
                                MATERIAL_PARAM_FLOAT, payload7_0,
                                MATERIAL_PARAM_FLOAT, payload7_1,
                                MATERIAL_PARAM_FLOAT, payload7_2);
    static const unsigned long payload8_0[] = {0x3F833333};
    static const unsigned long payload8_1[] = {0xFF7FFFFF};
    static const unsigned long payload8_2[] = {0x7F7FFFFF};
    SetAtmospherePropertyRecord(g_AtmospherePropertySchema[ATMOSPHERE_SCALE], 0x0, "Scale", "Scale",
                                MATERIAL_PARAM_FLOAT, payload8_0,
                                MATERIAL_PARAM_FLOAT, payload8_1,
                                MATERIAL_PARAM_FLOAT, payload8_2);
}

void InitializeSinglePassPropertySchema()
{
    if (!g_SinglePassPropertySchemaInitialized)
    {
        g_SinglePassPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_SinglePassPropertySchema, 10);
        std::atexit(DestroySinglePassPropertySchema);
    }
    if (g_SinglePassPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    static const unsigned long payload1_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload1_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload1_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, payload1_0,
                                MATERIAL_PARAM_VECTOR3, payload1_1,
                                MATERIAL_PARAM_VECTOR3, payload1_2);
    static const unsigned long payload2_0[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload2_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload2_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_EMISSIVE], 0x0, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, payload2_0,
                                MATERIAL_PARAM_VECTOR3, payload2_1,
                                MATERIAL_PARAM_VECTOR3, payload2_2);
    static const unsigned long payload3_0[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload3_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload3_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_SPECULAR], 0x0, "Sc", "Specular Color",
                                MATERIAL_PARAM_VECTOR3, payload3_0,
                                MATERIAL_PARAM_VECTOR3, payload3_1,
                                MATERIAL_PARAM_VECTOR3, payload3_2);
    static const unsigned long payload4_0[] = {0x00000000};
    static const unsigned long payload4_1[] = {0x00000000};
    static const unsigned long payload4_2[] = {0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_SPECULAR_POWER], 0x0, "Sp", "Specular Power",
                                MATERIAL_PARAM_FLOAT, payload4_0,
                                MATERIAL_PARAM_FLOAT, payload4_1,
                                MATERIAL_PARAM_FLOAT, payload4_2);
    static const unsigned long payload5_0[] = {0x3F800000};
    static const unsigned long payload5_1[] = {0x00000000};
    static const unsigned long payload5_2[] = {0x3F800000};
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_OPACITY], 0x0, "Oc", "Opacity ",
                                MATERIAL_PARAM_FLOAT, payload5_0,
                                MATERIAL_PARAM_FLOAT, payload5_1,
                                MATERIAL_PARAM_FLOAT, payload5_2);
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_NAME], 0x0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_WRAP], 0x0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

void InitializeDetailPropertyRecords(ShadingPropertyRecord* records)
{
    static const unsigned long ZERO3[3] = {0, 0, 0};
    static const unsigned long WHITE3[3] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long FOUR_BITS = 0x40800000;
    static const unsigned long FLOAT_MIN_BITS = 0xFF7FFFFF;
    static const unsigned long FLOAT_MAX_BITS = 0x7F7FFFFF;

    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_AMBIENT], 0, "Ac", "Ambient Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE], 0, "Dc", "Diffuse Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0, "Dt_name",
                                "Diffuse Texture Name", MATERIAL_PARAM_TEXTURE_NAME, "(None)", MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0, "Dt_flags",
                                "Diffuse Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags",
                                "Diffuse Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (void*)2, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags",
                                "Diffuse Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (void*)2, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_FLIP_U], 0, "flip u", "Flip U ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_FLIP_V], 0, "flip v", "Flip V ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME], 0, "Dm0_name",
                                "Detail Texture Alpha0 Name", MATERIAL_PARAM_TEXTURE_NAME, "(None)", MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP], 0, "Dm0_flags",
                                "Detail Texture Alpha0 Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (void*)4, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm0_flags",
                                "Detail Texture Alpha0 U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm0_flags",
                                "Detail Texture Alpha0 V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_TILE_RATE0], 0, "TileRate0",
                                "Tile Rate Alpha0", MATERIAL_PARAM_FLOAT, &FOUR_BITS, MATERIAL_PARAM_FLOAT, &FLOAT_MIN_BITS, MATERIAL_PARAM_FLOAT,
                                &FLOAT_MAX_BITS);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME], 0, "Dm1_name",
                                "Detail Texture Alpha1 Name", MATERIAL_PARAM_TEXTURE_NAME, "(None)", MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP], 0, "Dm1_flags",
                                "Detail Texture Alpha1 Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (void*)4, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm1_flags",
                                "Detail Texture Alpha1 U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm1_flags",
                                "Detail Texture Alpha1 V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_TILE_RATE1], 0, "TileRate1",
                                "Tile Rate Alpha1", MATERIAL_PARAM_FLOAT, &FOUR_BITS, MATERIAL_PARAM_FLOAT, &FLOAT_MIN_BITS, MATERIAL_PARAM_FLOAT,
                                &FLOAT_MAX_BITS);
}

void InitializeIllumDetailPropertySchema()
{
    if (!g_IllumDetailPropertySchemaInitialized)
    {
        g_IllumDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_IllumDetailPropertySchema, 18);
        std::atexit(DestroyIllumDetailPropertySchema);
    }
    // Retail's second guard tests record 0's Current.Type on its own.
    if (g_IllumDetailPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetailPropertyRecords(g_IllumDetailPropertySchema);
}

void DestroyMaskedDetailPropertySchema()
{
    DestroyPropertyRecords(g_MaskedDetailPropertySchema, 18);
}

void InitializeMaskedDetailPropertySchema()
{
    if (!g_MaskedDetailPropertySchemaInitialized)
    {
        g_MaskedDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_MaskedDetailPropertySchema, 18);
        std::atexit(DestroyMaskedDetailPropertySchema);
    }
    // Retail's second guard tests record 0's Current.Type on its own.
    if (g_MaskedDetailPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetailPropertyRecords(g_MaskedDetailPropertySchema);
}

void InitializeDetail2PassPropertyRecords(ShadingPropertyRecord* records)
{
    static const unsigned long ZERO3[3] = {0, 0, 0};
    static const unsigned long WHITE3[3] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long TEN3[3] = {0x41200000, 0x41200000, 0x41200000};
    static const unsigned long FOUR_BITS = 0x40800000;
    static const unsigned long FLOAT_MIN_BITS = 0xFF7FFFFF;
    static const unsigned long FLOAT_MAX_BITS = 0x7F7FFFFF;

    SetSinglePassPropertyRecord(records[DETAIL_MAP_AMBIENT], 0, "Ac", "Ambient Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE], 0, "Dc", "Diffuse Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, TEN3);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0, "Dt_name",
                                "Diffuse Texture Name", MATERIAL_PARAM_TEXTURE_NAME, "(None)", MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0, "Dt_flags",
                                "Diffuse Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags",
                                "Diffuse Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (void*)2, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags",
                                "Diffuse Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (void*)2, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_FLIP_U], 0, "flip u", "Flip U ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_FLIP_V], 0, "flip v", "Flip V ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_NAME], 0, "Dm1_name",
                                "Detail Texture Name", MATERIAL_PARAM_TEXTURE_NAME, "(None)", MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_WRAP], 0, "Dm1_flags",
                                "Detail Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (void*)4, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm1_flags",
                                "Detail Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm1_flags",
                                "Detail Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_TILE_RATE], 0, "TileRate",
                                "Tile Rate ", MATERIAL_PARAM_FLOAT, &FOUR_BITS, MATERIAL_PARAM_FLOAT, &FLOAT_MIN_BITS, MATERIAL_PARAM_FLOAT,
                                &FLOAT_MAX_BITS);
}

void DestroyDetail2PassPropertySchema()
{
    DestroyPropertyRecords(g_Detail2PassPropertySchema, 13);
}

void InitializeDetail2PassPropertySchema()
{
    if (!g_Detail2PassPropertySchemaInitialized)
    {
        g_Detail2PassPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_Detail2PassPropertySchema, 13);
        std::atexit(DestroyDetail2PassPropertySchema);
    }
    // Retail's second guard tests record 0's Current.Type on its own.
    if (g_Detail2PassPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetail2PassPropertyRecords(g_Detail2PassPropertySchema);
}

// LAB_06eb7ce0/7d00.
void DestroyDetailMapPropertySchema()
{
    DestroyPropertyRecords(g_DetailMapPropertySchema, 13);
}

void InitializeDetailMapPropertySchema()
{
    if (!g_DetailMapPropertySchemaInitialized)
    {
        g_DetailMapPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_DetailMapPropertySchema, 13);
        std::atexit(DestroyDetailMapPropertySchema);
    }
    if (g_DetailMapPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    static const unsigned long payload1_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload1_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload1_2[] = {0x41200000, 0x41200000, 0x41200000};
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, payload1_0,
                                MATERIAL_PARAM_VECTOR3, payload1_1,
                                MATERIAL_PARAM_VECTOR3, payload1_2);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0x0, "Dt_name", "Diffuse Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0x0, "Dt_flags", "Diffuse Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Diffuse Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (void*)2,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Diffuse Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (void*)2,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_FLIP_U], 0x0, "flip u", "Flip U ",
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_FLIP_V], 0x0, "flip v", "Flip V ",
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_NAME], 0x0, "Dm_name", "Detail Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_WRAP], 0x0, "Dm_flags", "Detail Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm_flags", "Detail Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm_flags", "Detail Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    static const unsigned long payload12_0[] = {0x40800000};
    static const unsigned long payload12_1[] = {0xFF7FFFFF};
    static const unsigned long payload12_2[] = {0x7F7FFFFF};
    SetSinglePassPropertyRecord(g_DetailMapPropertySchema[DETAIL_MAP_TILE_RATE], 0x0, "TileRate", "Tile Rate ",
                                MATERIAL_PARAM_FLOAT, payload12_0,
                                MATERIAL_PARAM_FLOAT, payload12_1,
                                MATERIAL_PARAM_FLOAT, payload12_2);
}

void DestroyBtDetailPropertySchema()
{
    DestroyPropertyRecords(g_BtDetailPropertySchema, 13);
}

void InitializeBtDetailPropertySchema()
{
    if (!g_BtDetailPropertySchemaInitialized)
    {
        g_BtDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_BtDetailPropertySchema, 13);
        std::atexit(DestroyBtDetailPropertySchema);
    }
    if (g_BtDetailPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    static const unsigned long payload1_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload1_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload1_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, payload1_0,
                                MATERIAL_PARAM_VECTOR3, payload1_1,
                                MATERIAL_PARAM_VECTOR3, payload1_2);
    static const unsigned long payload2_0[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload2_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload2_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_EMISSIVE], 0x0, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, payload2_0,
                                MATERIAL_PARAM_VECTOR3, payload2_1,
                                MATERIAL_PARAM_VECTOR3, payload2_2);
    static const unsigned long payload3_0[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload3_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload3_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_SPECULAR], 0x0, "Sc", "Specular Color",
                                MATERIAL_PARAM_VECTOR3, payload3_0,
                                MATERIAL_PARAM_VECTOR3, payload3_1,
                                MATERIAL_PARAM_VECTOR3, payload3_2);
    static const unsigned long payload4_0[] = {0x00000000};
    static const unsigned long payload4_1[] = {0x00000000};
    static const unsigned long payload4_2[] = {0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_SPECULAR_POWER], 0x0, "Sp", "Specular Power",
                                MATERIAL_PARAM_FLOAT, payload4_0,
                                MATERIAL_PARAM_FLOAT, payload4_1,
                                MATERIAL_PARAM_FLOAT, payload4_2);
    static const unsigned long payload5_0[] = {0x3F800000};
    static const unsigned long payload5_1[] = {0x00000000};
    static const unsigned long payload5_2[] = {0x3F800000};
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_OPACITY], 0x0, "Oc", "Opacity ",
                                MATERIAL_PARAM_FLOAT, payload5_0,
                                MATERIAL_PARAM_FLOAT, payload5_1,
                                MATERIAL_PARAM_FLOAT, payload5_2);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_TEXTURE_NAME], 0x0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_TEXTURE_WRAP], 0x0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_NAME], 0x0, "Bt_name", "DetailTexture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_WRAP], 0x0, "Bt_flags", "DetailTexture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Bt_flags", "DetailTexture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);

    // Retail (06eb4d94/06eb4d99) also writes a fourteenth descriptor, "DetailTexture V Address
    // Mode" (Bt_flags, addressV), one record past this 13-record table: over the Atmosphere
    // schema's construction guard and its first record, which the next Atmosphere access then
    // rebuilds. No reader sees it (GetParameterTable lists 13); the port does not write it.
}

// LAB_06ebc3f0 / LAB_06eba540.
void InitializeTexturePropertyRecords(ShadingPropertyRecord* records)
{
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_NAME], 0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_WRAP], 0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

void DestroyNebulaPropertySchema()
{
    // FUN_06ebc720: four records in reverse Saved/Default/Current order.
    DestroyPropertyRecords(g_NebulaPropertySchema, 4);
}

void InitializeNebulaPropertySchema()
{
    if (!g_NebulaPropertySchemaInitialized)
    {
        g_NebulaPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_NebulaPropertySchema, 4);
        std::atexit(DestroyNebulaPropertySchema);
    }
    if (g_NebulaPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;
    InitializeTexturePropertyRecords(g_NebulaPropertySchema);
}

void DestroyLightMapPropertySchema()
{
    // FUN_06ebaab0: separate four-record table and registration.
    DestroyPropertyRecords(g_LightMapPropertySchema, 4);
}

void InitializeLightMapPropertySchema()
{
    if (!g_LightMapPropertySchemaInitialized)
    {
        g_LightMapPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_LightMapPropertySchema, 4);
        std::atexit(DestroyLightMapPropertySchema);
    }
    if (g_LightMapPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;
    InitializeTexturePropertyRecords(g_LightMapPropertySchema);
}

void InitializeEcEtPropertySchema()
{
    if (!g_EcEtPropertySchemaInitialized)
    {
        g_EcEtPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_EcEtPropertySchema, 5);
        std::atexit(DestroyEcEtPropertySchema);
    }
    if (g_EcEtPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_EcEtPropertySchema[EC_ET_EMISSIVE], 0x4, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    SetSinglePassPropertyRecord(g_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_NAME], 0x0, "Et_name", "Emissive Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_WRAP], 0x0, "Et_flags", "Emissive Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Et_flags", "Emissive Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Et_flags", "Emissive Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

void InitializeDcDtEtPropertySchema()
{
    if (!g_DcDtEtPropertySchemaInitialized)
    {
        g_DcDtEtPropertySchemaInitialized = true;
        ConstructPropertyRecords(g_DcDtEtPropertySchema, 9);
        std::atexit(DestroyDcDtEtPropertySchema);
    }
    if (g_DcDtEtPropertySchema[0].current.m_Type != MATERIAL_PARAM_NONE)
        return;

    static const unsigned long payload0_0[] = {0x3F800000, 0x3F800000, 0x3F800000};
    static const unsigned long payload0_1[] = {0x00000000, 0x00000000, 0x00000000};
    static const unsigned long payload0_2[] = {0x3F800000, 0x3F800000, 0x3F800000};
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, payload0_0,
                                MATERIAL_PARAM_VECTOR3, payload0_1,
                                MATERIAL_PARAM_VECTOR3, payload0_2);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_NAME], 0x0, "Dt_name", "Diffuse Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_WRAP], 0x0, "Dt_flags", "Diffuse Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Diffuse Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Diffuse Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_NAME], 0x0, "Et_name", "Emissive Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, "(None)",
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_WRAP], 0x0, "Et_flags", "Emissive Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (void*)4,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Et_flags", "Emissive Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(g_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Et_flags", "Emissive Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}
} // namespace

ShadingPropertyRecord* GetAtmospherePropertySchema()
{
    InitializeAtmospherePropertySchema();
    return g_AtmospherePropertySchema;
}

ShadingPropertyRecord* GetSinglePassPropertySchema()
{
    InitializeSinglePassPropertySchema();
    return g_SinglePassPropertySchema;
}

ShadingPropertyRecord* GetEcEtPropertySchema()
{
    InitializeEcEtPropertySchema();
    return g_EcEtPropertySchema;
}

ShadingPropertyRecord* GetDcDtEtPropertySchema()
{
    InitializeDcDtEtPropertySchema();
    return g_DcDtEtPropertySchema;
}

CMaterialInner::CMaterialInner(CMaterial* inOwner) : m_RefCount(1), m_Owner(inOwner) {}

Genresult DACOM_API CMaterialInner::QueryInterface(const char* iid, void** out)
{
    // LAB_06ebe3a0; raw PE table 06ed28f0 = {IMaterial, 0, nullptr, 0}.
    if (std::strcmp(iid, Iids::g_Material) == 0)
    {
        m_Owner->AddRef();
        *out = static_cast<IMaterial*>(m_Owner);
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialInner::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CMaterialInner::Release()
{
    // LAB_06eb65f0: the inner count never delegates to the aggregate outer.
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        m_Owner->ScalarDeletingDestructor(1);
    }
    return remaining;
}

CMaterial::CMaterial()
    : m_Pipeline(nullptr),
      m_TexLib(nullptr),
      m_VBMgr(nullptr),
      m_RPDraw(nullptr),
      m_InstanceName(nullptr),
      m_TexBlocks(nullptr),
      m_TexCount(0),
      m_DiffuseR(1.0f),
      m_DiffuseG(1.0f),
      m_DiffuseB(1.0f),
      m_Opacity(1.0f),
      m_SpecularPower(0.0f),
      m_Alphablend(0),
      m_Alphatest(0)
{
    m_Ambient[0] = 1.0f;
    m_Ambient[1] = 1.0f;
    m_Ambient[2] = 1.0f;
    m_Ambient[3] = 1.0f;
    m_Specular[0] = 0.0f;
    m_Specular[1] = 0.0f;
    m_Specular[2] = 0.0f;
    m_Specular[3] = 0.0f;
    m_Emissive[0] = 0.0f;
    m_Emissive[1] = 0.0f;
    m_Emissive[2] = 0.0f;
    m_Emissive[3] = 0.0f;
}

CSinglePassMaterial::CSinglePassMaterial() : m_MatAnim(nullptr) {}

CSinglePassMaterial::~CSinglePassMaterial() noexcept(false)
{
    // FUN_06ebe490: the held animation is released before any texture group.
    if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
}

CDcDtEtMaterial::CDcDtEtMaterial() : m_SecondaryTextureEnabled(true) {}

CAtmosphereMaterial::CAtmosphereMaterial() : m_FadeOff(1.0f), m_Alpha(0.75f), m_AtmosphereReady(0)
{
    m_Scale = 1.025f; // 0x3F833333
}

CBtDetailMapMaterial::CBtDetailMapMaterial()
    : m_SecondaryTextureEnabled(true), m_SecondaryTextureVerified(true)
{
}

CDetailMap2PassMaterial::CDetailMap2PassMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CDetailMapMaterial::CDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CTwoDetailMapMaterial::CTwoDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailTileRate1(4.0f),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CMaterial::~CMaterial() noexcept(false)
{
    // FUN_06ebc150: forward group release uses the live count.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        if (m_TexBlocks[index].textureID != -1)
        {
            m_TexLib->DecRefByID(m_TexBlocks[index].textureID);
            m_TexBlocks[index].textureID = -1;
        }
    }
    // The vector delete destroys the names in reverse over the allocation's count, not m_TexCount.
    delete[] m_TexBlocks;
    m_TexBlocks = nullptr;
    m_TexLib = nullptr;
    m_Pipeline = nullptr;
    m_VBMgr = nullptr;
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
}

// Helpers local to this file.
namespace
{
    CI3DMathEngine* g_MathEngine = nullptr;

    const unsigned long ATMOSPHERE_EPS_BITS = 0x33D6BF95;
} // namespace

struct CMaterial::LayoutCheck
{
    static_assert(offsetof(CMaterial, m_Pipeline) == 0x04, "Pipeline +4");
    static_assert(offsetof(CMaterial, m_TexLib) == 0x08, "TexLib +8");
    static_assert(offsetof(CMaterial, m_VBMgr) == 0x0C, "VBMgr +C");
    static_assert(offsetof(CMaterial, m_RPDraw) == 0x10, "IRPDraw +10");
    static_assert(offsetof(CMaterial, m_InstanceName) == 0x14, "instance name +14");
    static_assert(offsetof(CMaterial, m_TexBlocks) == 0x18, "texblock +18");
    static_assert(offsetof(CMaterial, m_TexCount) == 0x1C, "tex count +1C");
    static_assert(offsetof(CMaterial, m_DiffuseR) == 0x20, "Diffuse +20");
    static_assert(offsetof(CMaterial, m_Opacity) == 0x2C, "Opacity +2C");
    static_assert(offsetof(CMaterial, m_Ambient) == 0x30, "Ambient +30");
    static_assert(offsetof(CMaterial, m_Specular) == 0x40, "Specular +40");
    static_assert(offsetof(CMaterial, m_Emissive) == 0x50, "Emissive +50");
    static_assert(offsetof(CMaterial, m_SpecularPower) == 0x60, "SpecularPower +60");
    static_assert(offsetof(CMaterial, m_Alphablend) == 0x64, "Oc flag +64");
    static_assert(offsetof(CMaterial, m_Alphatest) == 0x65, "alphatest +65");
};

Genresult DACOM_API CMaterial::Initialize(IDAComponent* component)
{
    // FUN_06eb1200: these are borrowed component pointers after immediate Release.
    if (component == nullptr)
        return GR_GENERIC;
    if (component->QueryInterface(Iids::g_TextureLibraryA, (void**)&m_TexLib) < 0)
        return GR_GENERIC;
    m_TexLib->Release();
    if (component->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (component->QueryInterface(Iids::g_RPDraw, (void**)&m_RPDraw) < 0)
        return GR_GENERIC;
    m_RPDraw->Release();
    if (component->QueryInterface(Iids::g_VertexBufferManager, (void**)&m_VBMgr) < 0)
        return GR_GENERIC;
    m_VBMgr->Release();

    return InitializeOwnedSchema();
}

Genresult CMaterial::InitializeOwnedSchema()
{
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    m_TexCount = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (records[index].current.m_Type == MATERIAL_PARAM_TEXTURE_NAME)
            ++m_TexCount;
    }
    if (m_TexCount != 0)
    {
        m_TexBlocks = new (std::nothrow) TexBlock[m_TexCount];
        if (m_TexBlocks != nullptr)
        {
            for (unsigned long index = 0; index < m_TexCount; ++index)
            {
                m_TexBlocks[index].name = nullptr;
                m_TexBlocks[index].textureID = -1;
                m_TexBlocks[index].handle = 0;
                m_TexBlocks[index].flags = 4;
                m_TexBlocks[index].addressU = 0;
                m_TexBlocks[index].addressV = 0;
                m_TexBlocks[index].skipResolve = 0;
            }
        }
    }
    for (unsigned long index = 0; index < count; ++index)
        StoreParameterValue(index, &records[index], &records[index].current);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // FUN_06eb3450 / FUN_06eb3510: scalar output is committed only on full success.
    Genresult ReadSinglePassWord(IFileSystem* fileSystem, const char* name, unsigned long* output,
                                 bool floatFlag = false)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == -1)
            return GR_GENERIC;
        unsigned long readValue;
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, &readValue, sizeof(readValue), &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == sizeof(readValue);
        if (success)
        {
            // Retail moves a float word through FLD/FSTP (docs/deviations.md, "Float copies
            // through the x87 stack are plain assignments").
            if (floatFlag)
                *reinterpret_cast<float*>(output) = *reinterpret_cast<const float*>(&readValue);
            else
                *output = readValue;
        }
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // FUN_06eb35d0: vector reads write directly; optional count is in float elements.
    Genresult ReadSinglePassVector(IFileSystem* fileSystem, const char* name,
                                   unsigned long count, void* out, unsigned long* outCount)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == -1)
            return GR_GENERIC;
        if (outCount != nullptr)
        {
            const unsigned long available = fileSystem->GetSize(handle, 0) >> 2;
            if (available < count)
                count = available;
            *outCount = count;
        }
        const unsigned long size = count * 4;
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, out, size, &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // FUN_06eb36b0 publishes allocation before Read, including on a failed read.
    Genresult ReadSinglePassString(IFileSystem* fileSystem, const char* name,
                                   unsigned long size, char** out)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == -1)
            return GR_GENERIC;
        if (size == 0)
            size = fileSystem->GetSize(handle, 0);
        char* storage = new (std::nothrow) char[size];
        bool success = false;
        if (storage != nullptr)
        {
            *out = storage;
            unsigned long bytesRead;
            const int readResult = fileSystem->Read(handle, storage, size, &bytesRead, 0);
            success = readResult != 0 && bytesRead == size;
        }
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

Genresult CMaterial::LoadDeclaredSchema(IFileSystem* fileSystem)
{
    // LAB_06eb1370: walk the actual schema in order; no aliases or early texture resolve.
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    for (unsigned long index = 0; index < count; ++index)
    {
        ShadingPropertyRecord& record = records[index];
        if ((record.flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.m_Type = record.current.m_Type;
        Genresult result = GR_OK;
        switch (value.m_Type)
        {
        case MATERIAL_PARAM_INTEGER:
            result = ReadSinglePassWord(fileSystem, record.name, &value.m_Payload0);
            break;
        case MATERIAL_PARAM_FLOAT:
            result = ReadSinglePassWord(fileSystem, record.name, &value.m_Payload0, true);
            break;
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            result = ReadSinglePassVector(fileSystem, record.name, value.m_Type == MATERIAL_PARAM_VECTOR3 ? 3 : 4,
                                          &value.m_Payload0, nullptr);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char* rawString;
            result = ReadSinglePassString(fileSystem, record.name, 0, &rawString);
            if (result >= 0)
            {
                value.Assign(value.m_Type, rawString);
                delete[] rawString;
            }
            // Retail's failed read does not transfer RawString into Value.
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed;
            result = ReadSinglePassWord(fileSystem, record.name, &packed);
            if (result < 0)
                break;

            if (value.m_Type == MATERIAL_PARAM_WRAP_MODE)
                value.m_Payload0 = (packed >> 4) & 0xF;
            else
            {
                const bool v = (record.flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                value.m_Payload0 = (packed >> (v ? 2 : 0)) & 3;
            }
            break;
        }
        default:
            // Retail type6 and unknown tags fall through to the property store.
            break;
        }
        if (result >= 0)
            StoreParameterValue(index, &record, &value);
        value.ReleaseOwnedPayload();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    // LAB_06eb1370: every family walks its actual table, including Null's zero count.
    return LoadDeclaredSchema(fileSystem);
}

// Helpers local to this file.
namespace
{
    // FUN_06eb3780 (word), 3840 (float elements), 3900 (bytes).
    Genresult WriteMaterialPropertyBytes(IFileSystem* fileSystem, const char* name,
                                         const void* buffer, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        desc.m_Implementation = "UTF";
        desc.m_Access = GENERIC_READ | GENERIC_WRITE;
        desc.m_Creation = CREATE_ALWAYS;
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == -1)
            return (Genresult)0x80004005;
        unsigned long bytesWritten;
        const int writeResult = fileSystem->Write(
            (unsigned long)handle, buffer, size, &bytesWritten, nullptr);
        const bool success = writeResult != 0 && bytesWritten == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : (Genresult)0x80004005;
    }
} // namespace

Genresult DACOM_API CMaterial::SaveProperties(IFileSystem* fileSystem)
{
    // FUN_06eb1720: table-driven snapshot, then write, then typed cleanup.
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    IFileSystem* files = fileSystem;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        ShadingPropertyRecord& record = records[index];
        if ((record.flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.m_Type = record.current.m_Type;
        const unsigned long* target = (const unsigned long*)(GetParameterAddress(index));
        if (target == nullptr)
        {
            value.ReleaseOwnedPayload();
            result = GR_GENERIC;
            continue;
        }
        switch (value.m_Type)
        {
        case MATERIAL_PARAM_VECTOR4:
            value.m_Payload3 = target[3];
            [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            value.m_Payload2 = target[2];
            value.m_Payload1 = target[1];
            [[fallthrough]];
        default:
            value.m_Payload0 = target[0];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        case MATERIAL_PARAM_COMPONENT:
            value.Assign(value.m_Type, (const void*)(target[0]));
            break;
        }
        Genresult writeResult = GR_OK;
        switch (value.m_Type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
            writeResult = WriteMaterialPropertyBytes(files, record.name, &value.m_Payload0, 4);
            break;
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            writeResult = WriteMaterialPropertyBytes(files, record.name, &value.m_Payload0,
                                                     value.m_Type == MATERIAL_PARAM_VECTOR3 ? 12 : 16);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            const char* text = (const char*)(value.m_Payload0);
            writeResult = WriteMaterialPropertyBytes(files, record.name, text,
                (unsigned long)(std::strlen(text) + 1));
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed = 0;
            ReadSinglePassWord(files, record.name, &packed); // Read failure is ignored.
            if (value.m_Type == MATERIAL_PARAM_WRAP_MODE)
                packed = (packed & ~0xF0UL) | ((value.m_Payload0 << 4) & 0xF0UL);
            else
            {
                const bool v = (record.flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                if (!v)
                    packed = (packed & ~3UL) | (value.m_Payload0 & 3UL);
                // Retail quirk (06eb196c): U also writes the V bits.
                packed = (packed & ~0xCUL) | ((value.m_Payload0 << 2) & 0xCUL);
            }
            writeResult = WriteMaterialPropertyBytes(files, record.name, &packed, 4);
            break;
        }
        default:
            // Interface/tag0/10/future values are snapshotted and cleaned but not written.
            break;
        }
        if (writeResult < 0)
            result = GR_GENERIC;
        value.ReleaseOwnedPayload();
    }
    return result;
}

Genresult DACOM_API CSinglePassMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06ebd810..d8ac: retain the QI output across the whole verification.
    IMatAnimLibrary* animationLibrary = nullptr;
    const Genresult queryResult = m_Pipeline->QueryInterface(Iids::g_MatAnimLibrary, (void**)&animationLibrary);
    if (queryResult >= 0)
    {
        NameKey query;
        query.name = m_InstanceName;
        query.crc = DACOM_CRC::GetCRC32(m_InstanceName);
        if (m_MatAnim != nullptr)
        {
            m_MatAnim->Release();
            m_MatAnim = nullptr;
        }
        animationLibrary->CreateAnimationInstance(-1, &query, &m_MatAnim);
    }
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    if (animationLibrary != nullptr)
        animationLibrary->Release();
    return result;
}


Genresult DACOM_API CDetailMap2PassMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb6ef0: two verifies, then single-pass fallback.
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(0) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyDetailPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyDetailPassState(1);
    Genresult result = m_Pipeline->VerifyState();
    const bool secondVerified = result >= 0;
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        if (m_TexBlocks[1].textureID != -1)
        {
            m_TexLib->DecRefByID(m_TexBlocks[1].textureID);
            m_TexBlocks[1].textureID = -1;
        }
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        m_DetailPassCount = 1;
        ApplyDetailPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CMasked2DetailMapMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06ebb680: two verifies, then single-pass fallback.
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(0) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyMaskedDetailPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyMaskedDetailPassState(1);
    Genresult result = m_Pipeline->VerifyState();
    const bool secondVerified = result >= 0;
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        if (m_TexBlocks[1].textureID != -1)
        {
            m_TexLib->DecRefByID(m_TexBlocks[1].textureID);
            m_TexBlocks[1].textureID = -1;
        }
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        m_DetailPassCount = 1;
        ApplyMaskedDetailPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CIllumDetailMapMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb9920 returns zero on accepted pass configurations, not Verify's value.
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(0) >= 1;
    Setup();
    bool firstVerified = false;
    bool secondVerified = false;
    m_DetailSecondStageVerified = true;
    if (m_DetailMultiPassEnabled)
    {
        ApplyIllumDetailPassState(0);
        firstVerified = m_Pipeline->VerifyState() >= 0;
        ApplyIllumDetailPassState(1);
        secondVerified = m_Pipeline->VerifyState() >= 0;
    }
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    Genresult result = GR_OK;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        m_DetailPassCount = 1;
        m_DetailSecondStageVerified = firstVerified;
        if (!firstVerified || !m_DetailMultiPassEnabled)
        {
            if (m_TexBlocks[1].textureID != -1)
            {
                m_TexLib->DecRefByID(m_TexBlocks[1].textureID);
                m_TexBlocks[1].textureID = -1;
            }
            m_DetailPassCount = 1;
            m_DetailSecondStageVerified = false;
            m_DetailMultiPassEnabled = false;
            ApplyIllumDetailPassState(0);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CNullMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    return GR_OK;
}

Genresult DACOM_API CBtDetailMapMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb52b0: global base+4 is record 0.Value.
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(0) >= 1;
    Setup();
    m_SecondaryTextureVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_SecondaryTextureVerified = result >= 0;
    if (!m_SecondaryTextureVerified || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.textureID != -1)
        {
            m_TexLib->DecRefByID(secondary.textureID);
            secondary.textureID = -1;
        }
        // Retail rebinds before clearing both readiness flags.
        Bind(nullptr);
        m_SecondaryTextureVerified = false;
        m_SecondaryTextureEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CDcDtEtMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb63b0: global base+14 is record 2.Value.
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(2) >= 1;
    Setup();
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    if (result < 0 || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.textureID != -1)
        {
            m_TexLib->DecRefByID(secondary.textureID);
            secondary.textureID = -1;
        }
        if (m_SecondaryTextureEnabled)
        {
            Bind(nullptr);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CDetailMapMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb80d0: two distinct flags.
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(0) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_DetailSecondStageVerified = result >= 0;
    if (!m_DetailSecondStageVerified || !m_DetailMultiPassEnabled)
    {
        TexBlock& detail = m_TexBlocks[1];
        if (detail.textureID != -1)
        {
            m_TexLib->DecRefByID(detail.textureID);
            detail.textureID = -1;
        }
        Bind(nullptr);
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CAtmosphereMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb2cb0 verifies once, preserving the resolved readiness byte.
    Setup();
    const unsigned char savedReady = m_AtmosphereReady;
    m_AtmosphereReady = 1;
    Bind(nullptr);
    m_AtmosphereReady = savedReady;
    const Genresult result = m_Pipeline->VerifyState();
    if (result != GR_OK)
    {
        char message[0x2000];
        std::sprintf(message, "failed to verify %s", m_InstanceName);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\AtmosphereMaterial.cpp",
            0x97, message);
    }
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // LAB_06eb3aa0: the strict shared lifecycle.
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CAtmosphereMaterial::ResolveTextures(float /*Delta*/)
{
    // LAB_06eb2c40: unsigned count, mandatory block/library on lookup.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock& entry = m_TexBlocks[index];
        if (entry.textureID == -1)
            entry.handle = 0;
        else if (entry.skipResolve == 0)
            m_TexLib->GetFrame(entry.textureID, -1, &entry.handle);
    }
    // +0xC from the record base is record 1.Value, not Active.
    m_AtmosphereReady = GetMaterialGlobalRecordValue(1) >= 1 ? 1 : 0;
    return GR_OK;
}

Genresult DACOM_API CMaterial::ResolveTextures(float /*Delta*/)
{
    // LAB_06eb3ae0: TexBlock stride 0x2C; GetFrame is m_TexLib +0x70.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* entry = &m_TexBlocks[index];
        if (entry->textureID == -1)
        {
            entry->handle = 0;
            continue;
        }
        if (entry->skipResolve != 0)
            continue;
        m_TexLib->GetFrame(entry->textureID, -1, &entry->handle);
    }
    return GR_OK;
}

Genresult DACOM_API CDcDtEtMaterial::ResolveTextures(float delta)
{
    // 06eb6170: the shared walk, then the secondary-texture gate from global record 2.
    CMaterial::ResolveTextures(delta);
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(2) >= 1;
    return GR_OK;
}

Genresult DACOM_API CSinglePassMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06ebd8b0: all SinglePass variants share this body.
    BindMaterialAndContext(m_Pipeline, &m_DiffuseR, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed26dc, true, 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed2714, true, 1);
    ApplyDetailTable(m_Pipeline, m_Alphablend != 0 ? g_BindTable_06ed26ac :
                     g_BindTable_06ed268c, false, 0);
    if (m_MatAnim == nullptr)
        return GR_OK;

    float matrix[16];
    IImaInstance* instance = m_MatAnim;
    if (instance->FillUVMatrix(matrix) != 0)
    {
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        m_Pipeline->SetTextureStageTransform(0, matrix);
    }
    return GR_OK;
}

Genresult DACOM_API CFLightMapMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06eba720: unconditional stage tables.
    BindMaterialAndContext(m_Pipeline, &m_DiffuseR, context);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed209c, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed20ac, true, 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed20e4, true, 1);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed206c, false, 0);
    return GR_OK;
}

Genresult DACOM_API CNebulaMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06ebc600: material first, then the optional mesh COLORVERTEX write.
    SetMaterialBlock(m_Pipeline, &m_DiffuseR);
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->sourceVertices;
        if (source != nullptr && source->diffuse.base != nullptr)
            PipeSetRs(m_Pipeline, RS_COLOR_VERTEX, TRUE);
    }
    TexBlock* block = &m_TexBlocks[0];
    PipeSetTexture(m_Pipeline, 0, block->handle);
    PipeSetTss(m_Pipeline, 0, TSS_TEX_COORD_INDEX, block->flags < 4 ? 0 : block->flags - 4);
    PipeSetTss(m_Pipeline, 0, TSS_ADDRESS_U, block->addressU + 1);
    PipeSetTss(m_Pipeline, 0, TSS_ADDRESS_V, block->addressV + 1);
    ApplyStateTable(m_Pipeline, g_AtmosphereNebulaTss0, true, 0);
    ApplyStateTable(m_Pipeline, g_AtmosphereNebulaTss1, true, 1);
    ApplyStateTable(m_Pipeline, g_NebulaRs, false, 0);
    return GR_OK;
}

Genresult DACOM_API CAtmosphereMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    // FUN_06eb2b40: nothing is bound until the textures are resolved.
    if (m_AtmosphereReady == 0)
        return GR_OK;
    SetMaterialBlock(m_Pipeline, &m_DiffuseR);
    TexBlock* block = &m_TexBlocks[0];
    PipeSetTexture(m_Pipeline, 0, block->handle);
    PipeSetTss(m_Pipeline, 0, TSS_TEX_COORD_INDEX, block->flags < 4 ? 0 : block->flags - 4);
    PipeSetTss(m_Pipeline, 0, TSS_ADDRESS_U, block->addressU + 1);
    PipeSetTss(m_Pipeline, 0, TSS_ADDRESS_V, block->addressV + 1);
    ApplyStateTable(m_Pipeline, g_AtmosphereNebulaTss0, true, 0);
    ApplyStateTable(m_Pipeline, g_AtmosphereNebulaTss1, true, 1);
    ApplyStateTable(m_Pipeline, g_AtmosphereRs, false, 0);
    return GR_OK;
}

Genresult DACOM_API CDcDtEtMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06eb61e0: enabled flag and the SECOND block's id control stage 1.
    BindMaterialAndContext(m_Pipeline, &m_DiffuseR, context);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed16cc, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed16ec, true, 0);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureEnabled && m_TexBlocks[1].textureID != -1)
    {
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, g_BindTable_06ed1724, true, 1);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed175c, true, disabledStage);
    return GR_OK;
}

Genresult DACOM_API CEcEtMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06eb8a40: mandatory material, optional marker, block0, fixed tables.
    BindMaterialAndContext(m_Pipeline, &m_DiffuseR, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1c84, true, 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1cbc, true, 1);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1c54, false, 0);
    return GR_OK;
}

Genresult DACOM_API CDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    // LAB_06eb81e0: mandatory material first, then optional mesh marker.
    SetMaterialBlock(m_Pipeline, &m_DiffuseR);
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->sourceVertices;
        if (source != nullptr && source->diffuse.base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    }
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_DetailMapTable_06ed1abc, true, 0);
    unsigned long disabledStage = 1;
    if (m_DetailSecondStageVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, g_DetailMapTable_06ed1af4, true, 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        float matrix[16] = {};
        matrix[0] = m_DetailTileRate0;
        matrix[5] = m_DetailTileRate0;
        m_Pipeline->SetTextureStageTransform(1, matrix);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, g_DetailMapTable_06ed1b2c, true, disabledStage);
    ApplyDetailTable(m_Pipeline, g_DetailMapTable_06ed1a9c, false, 0);
    return GR_OK;
}

Genresult DACOM_API CBtDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_06eb5100: +69 alone selects the optional second-stage body.
    BindMaterialAndContext(m_Pipeline, &m_DiffuseR, context);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1484, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed14a4, true, 0);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, g_BindTable_06ed14dc, true, 1);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1514, true, disabledStage);
    return GR_OK;
}

Genresult DACOM_API CMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    // LAB_06ec9560: Null and the two-pass detail classes bind nothing here.
    return GR_OK;
}

Genresult DACOM_API CMaterial::Teardown(MaterialSubmitContext* context)
{
    // LAB_06eb1a10: only the conditional COLORVERTEX reset.
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->sourceVertices;
        if (source != nullptr && source->diffuse.base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    }
    return GR_OK;
}

Genresult DACOM_API CNullMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    return GR_OK;
}

Genresult DACOM_API CSinglePassMaterial::Teardown(MaterialSubmitContext* context)
{
    // FUN_06ebda30: the animated texture-stage reset comes before Context is read.
    if (m_MatAnim != nullptr)
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterial::Teardown(context);
}

Genresult DACOM_API CBtDetailMapMaterial::Teardown(MaterialSubmitContext* context)
{
    // FUN_06eb50a0: all six stage-1 states are reset before Context is inspected.
    ApplyDetailTable(m_Pipeline, g_BindTable_06ed1514, true, 1);
    return CMaterial::Teardown(context);
}

Genresult DACOM_API CDetailMap2PassMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // FUN_06eb6e80: the stage-1 table, then three texture-stage resets; Context is ignored.
    ApplyDetailTable(m_Pipeline, g_DetailTable_06ed194c, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

Genresult DACOM_API CIllumDetailMapMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // FUN_06eb98b0: the stage-1 table, then three texture-stage resets; Context is ignored.
    ApplyDetailTable(m_Pipeline, g_DetailTable_06ed1f74, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

Genresult DACOM_API CMasked2DetailMapMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // FUN_06ebb610: the stage-1 table, then three texture-stage resets; Context is ignored.
    ApplyDetailTable(m_Pipeline, g_DetailTable_06ed22cc, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

Genresult DACOM_API CDetailMapMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // FUN_06eb8170: the stage-1 table, then three texture-stage resets; Context is ignored.
    ApplyDetailTable(m_Pipeline, g_DetailMapTable_06ed1b2c, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    float AtmosphereEps()
    {
        return BitCast<float>(ATMOSPHERE_EPS_BITS);
    }

    void NegateTwoPassNormals(const RpVertexSrcDesc* source, unsigned long start,
                              unsigned long count, void* vertices, unsigned long destStride,
                              unsigned long destPosSize)
    {
        // LAB_06ebe1ff: read original source normals, not the copied destination.
        uintptr_t destination = (uintptr_t)vertices + destPosSize;
        if ((source->flags & RP_VERTEX_SRC_INDEXED) != 0)
        {
            const unsigned long* indices = source->normal.indexArray + start;
            for (unsigned long index = 0; index < count; ++index)
            {
                const float* normal = (const float*)(
                    (uintptr_t)(source->normal.base) + indices[index] * source->normal.stride);
                float* out = (float*)destination;
                out[0] = -normal[0];
                out[1] = -normal[1];
                out[2] = -normal[2];
                destination += destStride;
            }
            return;
        }
        const unsigned long sourceStride = FvfPositionSize(source->srcFvf) + FvfNormalSize(source->srcFvf) +
                                           FvfColorSize(source->srcFvf) + FvfTexSize(source->srcFvf);
        uintptr_t normalAddress = (uintptr_t)(source->normal.base) + sourceStride * start;
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* normal = (const float*)normalAddress;
            float* out = (float*)destination;
            out[0] = -normal[0];
            out[1] = -normal[1];
            out[2] = -normal[2];
            normalAddress += sourceStride;
            destination += destStride;
        }
    }
} // namespace

Genresult CSinglePassTwoMaterial::SubmitSecondPass(MaterialSubmitContext* submitContext, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan)
{
    // LAB_06ebe0d2..06ebe38d: the caller has already tested first result and source presence.
    const RpVertexSrcDesc* source = submitContext->sourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->srcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destPosSize = FvfPositionSize(lock.listing.fvf);
    const unsigned long destStride = destPosSize + FvfNormalSize(lock.listing.fvf) +
                                     FvfColorSize(lock.listing.fvf) + FvfTexSize(lock.listing.fvf);
    void* destination = (void*)((uintptr_t)(lock.vertices) - destStride * start);
    manager->CopyVertexData(destination, lock.listing.fvf,
                           submitContext->sourceVertices, start,
                           count);
    if ((source->srcFvf & D3DFVF_NORMAL) != 0)
        NegateTwoPassNormals(source, start, count, lock.vertices, destStride, destPosSize);
    manager->UnlockVertexMemory(&lock);
    int savedCull;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &savedCull);
    // g_CullFlip is DAT_06ed4848 {0,1,3,2}.
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, g_CullFlip[savedCull]);
    const Genresult result = m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.listing.vertexBuffer,
        lock.listing.baseVertex, count,
        (unsigned short*)((uintptr_t)(submitContext->indices) + ibStart * 2),
        indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, savedCull);
    return result;
}

// Constants local to this file.
namespace
{
    // Each two-sided class has its own {-, 1, 3, 2} cull lookup indexed by D3DCULL (1..3). Word
    // zero is whatever precedes the table in .rdata: DAT_06ed44cc aliases the "Ec" string,
    // DAT_06ed46a8 the tail of another name, DAT_06ed4824 a zero.
    const unsigned long g_BtDetailTwoCullFlip[4] = {0x00006345, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
    const unsigned long g_EcEtTwoCullFlip[4] = {0x00656d61, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
    const unsigned long g_NebulaTwoCullFlip[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
} // namespace

Genresult CMaterial::SubmitBackFacePass(MaterialSubmitContext* submitContext, unsigned long primType, unsigned long start,
                                       unsigned long count, unsigned long ibStart,
                                       unsigned long indexSpan, const unsigned long* cullFlip)
{
    // LAB_06eb5655..593a (BtDetailMapTwo), and the same code in g_EcEtTwo 06eb8d90 and
    // g_NebulaTwo 06ebc970: no alpha-state scope surrounds this second pass.
    const RpVertexSrcDesc* source = submitContext->sourceVertices;
    VertexMemoryLock lock;
    const Genresult locked = m_VBMgr->LockVertexMemory(
        source->srcFvf, count, &lock);
    if (locked < 0)
        return locked;
    source = submitContext->sourceVertices;
    const bool hasNormals = (source->srcFvf & D3DFVF_NORMAL) != 0;
    const unsigned long destPosSize = FvfPositionSize(lock.listing.fvf);
    const unsigned long destStride = destPosSize + FvfNormalSize(lock.listing.fvf) +
                                     FvfColorSize(lock.listing.fvf) + FvfTexSize(lock.listing.fvf);
    void* destination = (void*)((uintptr_t)(lock.vertices) -
                                                destStride * start);
    m_VBMgr->CopyVertexData(
        destination, lock.listing.fvf,
        submitContext->sourceVertices, start,
        count);
    if (hasNormals)
    {
        // Retail re-reads the descriptor after CopyVertexData.
        source = submitContext->sourceVertices;
        NegateTwoPassNormals(source, start, count, lock.vertices, destStride, destPosSize);
    }
    m_VBMgr->UnlockVertexMemory(&lock);
    int savedCull;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &savedCull);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, cullFlip[savedCull]);
    const Genresult result = m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.listing.vertexBuffer,
        lock.listing.baseVertex, count,
        (unsigned short*)((uintptr_t)(submitContext->indices) +
                                           ibStart * 2), indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, savedCull);
    return result;
}

Genresult CAtmosphereMaterial::SubmitAtmosphereLock(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan)
{
    // LAB_06eb2d40: readiness is the only early success branch.
    if (m_AtmosphereReady == 0)
        return GR_OK;
    MaterialSubmitContext* submitContext = context;
    const RpVertexSrcDesc* source = submitContext->sourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->srcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destStride = FvfTexSize(lock.listing.fvf) + FvfColorSize(lock.listing.fvf) +
                                     FvfNormalSize(lock.listing.fvf) + FvfPositionSize(lock.listing.fvf);
    void* destination = (void*)((uintptr_t)(lock.vertices) -
                                                 destStride * start);
    manager->CopyVertexData(destination, lock.listing.fvf,
                           submitContext->sourceVertices, start,
                           count);
    const unsigned long texOffset = FvfColorSize(lock.listing.fvf) + FvfNormalSize(lock.listing.fvf) +
                                    FvfPositionSize(lock.listing.fvf);
    uintptr_t destUV = (uintptr_t)(lock.vertices) + texOffset;

    Transform scaleTransform;
    std::memset(&scaleTransform, 0, sizeof(scaleTransform));
    scaleTransform.rotation.e[0][0] = m_Scale;
    scaleTransform.rotation.e[1][1] = m_Scale;
    scaleTransform.rotation.e[2][2] = m_Scale;
    Transform temporary;
    const Transform& world = *submitContext->world;
    const Transform& view = *submitContext->view;
    if (g_MathEngine == nullptr)
        g_MathEngine = Create3DMathEngine(); // FUN_06ed0b10
    g_MathEngine->MulTransform(temporary, world, scaleTransform);
    const Transform scaledWorld = temporary;
    int state7 = 1;
    m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state7);
    if (state7 != 0)
    {
        if (g_MathEngine == nullptr)
            g_MathEngine = Create3DMathEngine(); // FUN_06ed0b10
        g_MathEngine->MulTransform(temporary, view, scaledWorld);
        const Transform modelview = temporary;
        m_Pipeline->SetModelview(&modelview);
    }
    else
        m_Pipeline->SetWorld(&scaledWorld);

    Vector center = {};
    float radius = 1.0f;
    if (submitContext->materialContext != nullptr)
        (static_cast<IEngine*>(submitContext->materialContext))->GetInstanceExtent(
            submitContext->inst, 0, &radius, &center);
    const float radiusOverScale = (float)((double)radius / m_Scale);
    if (g_MathEngine == nullptr)
        g_MathEngine = Create3DMathEngine(); // FUN_06ed0b10
    g_MathEngine->MulTransform(temporary, view, world);
    const Transform viewWorld = temporary;
    const Vector origin = {};
    Vector camera;
    if (g_MathEngine == nullptr)
        g_MathEngine = Create3DMathEngine(); // FUN_06ed0b10
    g_MathEngine->InverseTransform(camera, viewWorld, origin);

    // (X*X + Y*Y) + Z*Z; the double sqrt is compared before rounding to float.
    const double squaredXY = (double)(camera.x) * camera.x +
                             (double)(camera.y) * camera.y;
    const double lengthWide = std::sqrt(squaredXY + (double)(camera.z) * camera.z);
    float length = (float)lengthWide;
    // Only an ordered <= 0 clamps; NaN is kept.
    if (lengthWide <= 0.0)
        length = AtmosphereEps();
    const double inverseLength = 1.0 / length;
    const Vector direction = {
        (float)((double)(camera.x) * inverseLength),
        (float)((double)(camera.y) * inverseLength),
        (float)((double)(camera.z) * inverseLength)};
    const float threshold = (float)(inverseLength * radius);
    double shell = ((double)m_Scale - 1.0) * radiusOverScale;
    // Same ordered <= 0 clamp; Shell stays double.
    if (shell <= 0.0)
        shell = AtmosphereEps();
    const double distance = (double)length - radius;
    const double factor = distance / (shell + distance);
    const float factorCubed = (float)((factor * factor) * factor);
    double fade = 1.0 - (double)m_Alpha;
    // Unordered skips the scale.
    if ((double)factorCubed < 0.5)
    {
        fade *= factorCubed;
        fade += fade;
    }
    uintptr_t normalAddress = (uintptr_t)(source->normal.base) + start * 12UL;
    uintptr_t uvCursor = (uintptr_t)(source->tex[0].base) + start * 8UL;
    const uintptr_t uvEnd = uvCursor + count * 8UL;
    if ((source->flags & RP_VERTEX_SRC_INDEXED) == 0)
    {
        while (uvCursor != uvEnd)
        {
            float* out = (float*)destUV;
            out[1] = (float)fade;
            const float* normal = (const float*)normalAddress;
            // Retail sums Z, then Y, then X, in double precision.
            const double dotZY = (double)(direction.z) * normal[2] +
                                 (double)(direction.y) * normal[1];
            const double dot = dotZY + (double)(direction.x) * normal[0];
            // Unordered takes the formula branch.
            if (dot < (double)threshold)
                out[0] = 0.0f;
            else
                out[0] = (float)(((dot - threshold) / (1.0 - threshold)) *
                                             m_FadeOff * factorCubed);
            destUV += destStride;
            uvCursor += 8;
            normalAddress += 12;
        }
    }
    manager->UnlockVertexMemory(&lock);
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    int savedZWrite;
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.listing.vertexBuffer, lock.listing.baseVertex, count,
        (unsigned short*)((uintptr_t)(submitContext->indices) + ibStart * 2),
        indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    // DAT_06ed1130 {COLORVERTEX, 0}, whether or not the mesh has diffuse colours.
    m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult CMaterial::SubmitIndexedListing(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    // FUN_06eb59a0: only the listing pointer is optional.
    if (context->vbListing == nullptr)
        return -1;
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, context->vbListing->vertexBuffer,
        context->vbListing->baseVertex + start, count,
        (unsigned short*)((uintptr_t)(context->indices) + ibStart * 2),
        indexSpan, 0);
}

Genresult CMaterial::SubmitCopiedVertices(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    // FUN_06eb59f0: all dependencies are mandatory; only lock failure exits early.
    const RpVertexSrcDesc* source = context->sourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult result = manager->LockVertexMemory(source->srcFvf, count, &lock);
    if (result < 0)
        return result;
    const unsigned long stride = FvfPositionSize(lock.listing.fvf) + FvfNormalSize(lock.listing.fvf) +
                                 FvfColorSize(lock.listing.fvf) + FvfTexSize(lock.listing.fvf);
    void* destination = (void*)((uintptr_t)(lock.vertices) -
                                               stride * start);
    manager->CopyVertexData(destination, lock.listing.fvf,
                           context->sourceVertices, start,
                           count);
    manager->UnlockVertexMemory(&lock);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.listing.vertexBuffer, lock.listing.baseVertex, count,
        (unsigned short*)((uintptr_t)(context->indices) + ibStart * 2),
        indexSpan, 0);
}

Genresult CMaterial::SubmitKernel(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                  unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                  unsigned long flags)
{
    // FUN_06eb3b90: direct draw, indexed listing, then vertex-copy fallback.
    MaterialSubmitContext* submitContext = context;
    Genresult result = -1;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        result = m_RPDraw->DrawIndexedPrimitive(primType, start, count,
            submitContext->ibScratch->bias + ibStart, indexSpan);
        if (result >= 0)
            return result;
    }
    result = SubmitIndexedListing(submitContext, primType, start, count, ibStart, indexSpan);
    if (result < 0 && submitContext->sourceVertices != nullptr && count > 0 && indexSpan > 0)
        result = SubmitCopiedVertices(submitContext, primType, start, count, ibStart, indexSpan);
    return result;
}

Genresult DACOM_API CSinglePassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    // LAB_06ebda80: alpha scope surrounds the complete FUN_06eb3b90 draw route.
    const bool setAlphaTest = m_Alphatest != 0 && (flags & MATERIAL_SUBMIT_NO_ALPHA_TEST) == 0;
    int saved18;
    int saved19;
    int saved0F;
    if (setAlphaTest)
    {
        m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &saved18);
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 0x80);
        m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &saved19);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
        m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &saved0F);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    }
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (setAlphaTest)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, saved18);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, saved19);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
    }
    return result;
}

Genresult DACOM_API CMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags)
{
    return SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CNullMaterial::Submit(MaterialSubmitContext* /*Context*/, unsigned long /*PrimType*/, unsigned long /*Start*/,
                                          unsigned long /*Count*/, unsigned long /*IbStart*/, unsigned long /*IndexSpan*/,
                                          unsigned long /*Flags*/)
{
    return GR_OK;
}

Genresult DACOM_API CAtmosphereMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long /*Flags*/)
{
    return SubmitAtmosphereLock(context, primType, start, count, ibStart, indexSpan);
}

Genresult DACOM_API CFLightMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    // LAB_06eba860: temporary ZFUNC=4; all draw/lock results are discarded.
    int saved17;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &saved17);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, saved17);
    return GR_OK;
}

Genresult DACOM_API CIllumDetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    // LAB_06eb9e40: first pass ALPHATEST=0 in either mode.
    int saved0F;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &saved0F);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    ApplyIllumDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (m_DetailPassCount == 1)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
        Teardown(nullptr);
        return GR_OK;
    }
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    int saved18;
    int saved19;
    int saved17;
    int saved0E;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 1);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &saved17);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &saved0E);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    ApplyIllumDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, saved0E);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, saved17);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
    Teardown(nullptr);
    return GR_OK;
}

Genresult DACOM_API CMasked2DetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                      unsigned long flags)
{
    // LAB_06ebbc40: one-pass fallback, or two unconditional kernel draws.
    int saved0F;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &saved0F);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, m_DetailPassCount == 1 ? 0 : 1);
    if (m_DetailPassCount == 1)
    {
        ApplyMaskedDetailPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
        Teardown(nullptr);
        return GR_OK;
    }
    int saved18;
    int saved19;
    int saved17;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 0xFE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
    ApplyMaskedDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 1);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &saved17);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    ApplyMaskedDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, saved17);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
    Teardown(nullptr);
    return GR_OK;
}

Genresult DACOM_API CDetailMap2PassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    // LAB_06eb7560: mode 1 draws once; mode 2 always draws both passes.
    int saved0F;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &saved0F);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, m_DetailPassCount == 1 ? 0 : 1);
    if (m_DetailPassCount == 1)
    {
        ApplyDetailPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
        Teardown(nullptr);
        return GR_OK;
    }
    int saved18;
    int saved19;
    int saved17;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 0xFE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
    ApplyDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, 1);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &saved17);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    ApplyDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    // Scope destructors +28/+34/+10/+1C: ZFUNC, DESTBLEND, SRCBLEND, ALPHATEST.
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, saved17);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, saved19);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, saved18);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, saved0F);
    Teardown(nullptr);
    return GR_OK;
}

Genresult DACOM_API CBtDetailMapTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    // LAB_06eb55b0: a successful first pass and a source descriptor enable the back-face pass.
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->sourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, g_BtDetailTwoCullFlip);
}

Genresult DACOM_API CEcEtTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    // 06eb8d90: a successful first pass and a source descriptor enable the back-face pass.
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->sourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, g_EcEtTwoCullFlip);
}

Genresult DACOM_API CNebulaTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                               unsigned long flags)
{
    // 06ebc970: a successful first pass and a source descriptor enable the back-face pass.
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->sourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, g_NebulaTwoCullFlip);
}

Genresult DACOM_API CSinglePassTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    // LAB_06ebdfc0: the first pass restores its alpha scope before the result and mesh tests.
    const Genresult result =
        CSinglePassMaterial::Submit(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->sourceVertices == nullptr)
        return result;
    return SubmitSecondPass(submitContext, primType, start, count, ibStart, indexSpan);
}

Genresult DACOM_API CMaterial::SetName(const char* name)
{
    // LAB_06eb1a50: release first, then copy at most 0x40 bytes including NUL.
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;
    size_t length = std::strlen(name) + 1;
    if (length > 0x40)
        length = 0x40;
    char* copy = new char[length];
    m_InstanceName = copy;
    std::strncpy(copy, name, length);
    copy[length - 1] = '\0';
    _strlwr(copy);
    return GR_OK;
}

Genresult DACOM_API CMaterial::GetName(char* out, unsigned long size)
{
    // LAB_06eb1ac0.
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterial::CopyClassName(char* out, unsigned long size)
{
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterial::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

Genresult DACOM_API CDetailMap2PassMaterial::GetPassCount(int* out)
{
    // LAB_06eb6e60 reads the live +0x74.
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

Genresult DACOM_API CTwoDetailMapMaterial::GetPassCount(int* out)
{
    // 06ec9a50 reads the live +0x78.
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

Genresult DACOM_API CMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0xA : 8; // LAB_06eb80b0: SinglePass, g_EcEt, DetailMap
    return GR_OK;
}

Genresult DACOM_API CSinglePassTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0x03 : 0x01; // LAB_06ebdfa0
    return GR_OK;
}

Genresult DACOM_API CEcEtTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0x03 : 0x01; // LAB_06ebdfa0
    return GR_OK;
}

Genresult DACOM_API CDcDtEtMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0x4A : 0x48; // LAB_06eb6150
    return GR_OK;
}

Genresult DACOM_API CBtDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0x4A : 0x48; // LAB_06eb6150
    return GR_OK;
}

Genresult DACOM_API CBtDetailMapTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Alphablend ? 0x43 : 0x41; // LAB_06eb5590
    return GR_OK;
}

Genresult DACOM_API CAtmosphereMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xA2;
    return GR_OK;
}

Genresult DACOM_API CDetailMap2PassMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}

Genresult DACOM_API CTwoDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}

Genresult DACOM_API CFLightMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xA; // 06eba700: the alpha flag is ignored
    return GR_OK;
}

Genresult DACOM_API CNebulaMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xA; // 06eba700: the alpha flag is ignored
    return GR_OK;
}

Genresult DACOM_API CNebulaTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x03; // 06ebc950
    return GR_OK;
}

Genresult DACOM_API CNullMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 8;
    return GR_OK;
}

Genresult DACOM_API CMaterial::GetParameterCount(unsigned long* outCount)
{
    // LAB_06eb1b50.
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

void ShadingPropertyValue::CopyFrom(const ShadingPropertyValue* source)
{
    // FUN_06eb1d40: capture the tag, then release before reading the live source payload.
    const unsigned long type = source->m_Type;
    SetType(type);
    switch (type)
    {
    case MATERIAL_PARAM_VECTOR4:
        m_Payload3 = source->m_Payload3;
        [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        m_Payload2 = source->m_Payload2;
        m_Payload1 = source->m_Payload1;
        [[fallthrough]];
    default:
        m_Payload0 = source->m_Payload0;
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
    {
        const char* text = (const char*)(source->m_Payload0);
        if (m_Payload0 != 0)
            HeapFree(GetProcessHeap(), 0, (void*)(m_Payload0));
        m_Payload0 = 0;
        if (text != nullptr)
        {
            char* copy = (char*)(HeapAlloc(GetProcessHeap(), 0, std::strlen(text) + 1));
            m_Payload0 = (unsigned long)copy;
            std::strcpy(copy, text);
        }
        break;
    }
    case MATERIAL_PARAM_COMPONENT:
    {
        IDAComponent* component = reinterpret_cast<IDAComponent*>(source->m_Payload0);
        IDAComponent* previous = reinterpret_cast<IDAComponent*>(m_Payload0);
        m_Payload0 = (unsigned long)component;
        if (component != nullptr)
            component->AddRef();
        if (previous != nullptr)
            previous->Release();
        break;
    }
    }
}

Genresult DACOM_API CMaterial::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    // LAB_06eb1b70: index is checked before the mandatory schema/output is used.
    ShadingPropertyRecord* destination = static_cast<ShadingPropertyRecord*>(outDesc);
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* source = static_cast<const ShadingPropertyRecord*>(base) + index;
    destination->flags = source->flags;
    destination->name = source->name;
    destination->description = source->description;
    destination->callback = source->callback;
    destination->current.CopyFrom(&source->current);
    destination->minimum.CopyFrom(&source->minimum);
    destination->maximum.CopyFrom(&source->maximum);
    return GR_OK;
}

Genresult DACOM_API CMaterial::GetParameterValue(unsigned long index, void* inOutDesc)
{
    ShadingPropertyValue* result = static_cast<ShadingPropertyValue*>(inOutDesc);
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    ShadingPropertyRecord* entryRecord = static_cast<ShadingPropertyRecord*>(base) + index;
    const unsigned long type = entryRecord->current.m_Type;
    if (result->m_Type != type)
        result->ReleaseOwnedPayload();
    result->m_Type = type;

    void* target = GetParameterAddress(index);
    if (target == nullptr)
        return GR_GENERIC;

    switch (result->m_Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        result->m_Payload0 = *(unsigned long*)target;
        break;
    case MATERIAL_PARAM_VECTOR4:
        result->m_Payload3 = ((unsigned long*)target)[3];
        [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        result->m_Payload2 = ((unsigned long*)target)[2];
        result->m_Payload1 = ((unsigned long*)target)[1];
        result->m_Payload0 = ((unsigned long*)target)[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
    {
        const char* source = *(const char* const*)target;
        if (result->m_Payload0 != 0)
            HeapFree(GetProcessHeap(), 0, (void*)(result->m_Payload0));
        result->m_Payload0 = 0;
        if (source == nullptr)
            break;

        const size_t size = std::strlen(source) + 1;
        char* copy = (char*)(HeapAlloc(GetProcessHeap(), 0, size));
        result->m_Payload0 = (unsigned long)copy;
        std::strcpy(copy, source);
        break;
    }
    case MATERIAL_PARAM_COMPONENT:
    {
        IDAComponent* component = *static_cast<IDAComponent**>(target);
        IDAComponent* previous = reinterpret_cast<IDAComponent*>(result->m_Payload0);
        result->m_Payload0 = (unsigned long)component;
        if (component != nullptr)
            component->AddRef();
        if (previous != nullptr)
            previous->Release();
        break;
    }
    default:
        // Retail copies the first dword for unknown types too.
        result->m_Payload0 = *(unsigned long*)target;
        break;
    }
    return GR_OK;
}

Genresult DACOM_API CMaterial::SetParameterValue(unsigned long index, void* value)
{
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    ShadingPropertyRecord* entryRecord = static_cast<ShadingPropertyRecord*>(base) + index;
    if (!ValueWithinDeclaredRange(index, entryRecord, value))
        return GR_GENERIC;

    // Retail re-reads the table entry after the virtual range check.
    StoreParameterValue(index, static_cast<ShadingPropertyRecord*>(base) + index, value);
    return GR_OK;
}

// Slot 20: each class answers with its own name.
const char* __thiscall CSinglePassMaterial::ClassName() { return "SinglePassMaterial"; }
const char* __thiscall CSinglePassTwoMaterial::ClassName() { return "SinglePassTwoMaterial"; }
const char* __thiscall CDcDtEtMaterial::ClassName() { return "DcDtEt"; }
const char* __thiscall CEcEtMaterial::ClassName() { return "EcEt"; }
const char* __thiscall CEcEtTwoMaterial::ClassName() { return "EcEtTwo"; }
const char* __thiscall CAtmosphereMaterial::ClassName() { return "AtmosphereMaterial"; }
const char* __thiscall CBtDetailMapMaterial::ClassName() { return "BtDetailMapMaterial"; }
const char* __thiscall CBtDetailMapTwoMaterial::ClassName() { return "BtDetailMapTwoMaterial"; }
const char* __thiscall CDetailMap2PassMaterial::ClassName() { return "DetailMap2Dm1Msk2PassMaterial"; }
const char* __thiscall CDetailMapMaterial::ClassName() { return "DetailMapMaterial"; }
const char* __thiscall CIllumDetailMapMaterial::ClassName() { return "IllumDetailMapMaterial"; }
const char* __thiscall CMasked2DetailMapMaterial::ClassName() { return "Masked2DetailMapMaterial"; }
const char* __thiscall CFLightMapMaterial::ClassName() { return "LightMap"; }
const char* __thiscall CNebulaMaterial::ClassName() { return "Nebula"; }
const char* __thiscall CNebulaTwoMaterial::ClassName() { return "NebulaTwo"; }
const char* __thiscall CNullMaterial::ClassName() { return "NullMaterial"; }

Genresult __thiscall CMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    return GR_OK;
}

Genresult __thiscall CAtmosphereMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // FUN_06eb2b10.
    m_AtmosphereReady = 1;
    return GR_OK;
}

Genresult __thiscall CMaterial::ApplyInitialRenderStates(void* arg)
{
    return GR_OK;
}

Genresult __thiscall CMaterial::Setup()
{
    // LAB_06eb2090: texture lookup and alpha-mode detection.
    void* record; // Retail does not clear this before the lookup.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* block = &m_TexBlocks[index];
        ITextureLibrary2* library = m_TexLib;
        const int previousID = block->textureID;
        block->handle = 0;
        block->textureID = -1;
        block->skipResolve = 1;
        bool suppressNotice = true;
        if (block->name != nullptr)
        {
            NameKey query;
            query.name = block->name;
            query.crc = DACOM_CRC::GetCRC32(block->name);
            if (library->FindTextureByCRC(&query, &record) >= 0)
            {
                int frameCount;
                library->GetFrameCount(record, &frameCount);
                block->skipResolve = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(record, &block->textureID) >= 0 &&
                    block->skipResolve != 0)
                {
                    library->GetFrame(block->textureID, 0, &block->handle);
                }
                library->ReleaseTextureRecord(record);
            }
            else
            {
                // Retail compares exactly seven bytes, including the terminating NUL.
                suppressNotice = std::strncmp(block->name, "(None)", 7) == 0;
            }
        }
        if (previousID != -1)
            library->DecRefByID(previousID);
        if (!suppressNotice)
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:texture verify failed: %s: %s",
                  __FILE__, __LINE__, m_InstanceName, m_TexBlocks[index].name);
    }
    // Only an ordered Opacity < 1 blends; NaN does not.
    m_Alphablend = m_Opacity < 1.0f ? 1 : 0;
    m_Alphatest = 0;
    if (m_Alphablend != 0)
        return GR_OK;
    int formatIndex = 0; // FUN_06ed0b60(0), fixed DAT_06ed51d8 first entry.
    const unsigned long handle = m_TexBlocks[0].handle;
    if (handle == 0)
        return GR_OK;
    if (m_Pipeline->GetTextureFormat((void*)handle, &formatIndex) < 0)
        return GR_OK;
    m_Alphatest = PixelFormatAlphaBits(formatIndex) == 1 ? 1 : 0;
    const bool hasAlpha = (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5) ||
                           PixelFormatHasAlpha(formatIndex) != 0;
    m_Alphablend = hasAlpha && m_Alphatest == 0 ? 1 : 0;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    bool IsShadingPropertyValueWithinRange(unsigned long valueBits, unsigned long minimumBits,
                                           unsigned long maximumBits)
    {
        // Compare widened bounds against the stored float without rounding the bounds.
        static const unsigned long RANGE_EPSILON_BITS = 0x34000000;
        const double value = BitCast<float>(valueBits);
        const double epsilon = BitCast<float>(RANGE_EPSILON_BITS);
        const double upper = (double)(BitCast<float>(maximumBits)) + epsilon;
        if (upper <= value)
            return false;
        const double lower = (double)(BitCast<float>(minimumBits)) - epsilon;
        return !(lower >= value);
    }
} // namespace

bool __thiscall CMaterial::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    // Require matching value types before checking the declared range.
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    if (typed->m_Type != record->current.m_Type)
        return false;

    if (typed->m_Type == MATERIAL_PARAM_FLOAT)
    {
        return IsShadingPropertyValueWithinRange(typed->m_Payload0, record->minimum.m_Payload0,
                                                 record->maximum.m_Payload0);
    }
    if (typed->m_Type != MATERIAL_PARAM_VECTOR3 && typed->m_Type != MATERIAL_PARAM_VECTOR4)
        return true;

    const unsigned long componentCount = typed->m_Type == MATERIAL_PARAM_VECTOR3 ? 3UL : 4UL;
    const unsigned long* valuePayload = &typed->m_Payload0;
    const unsigned long* minimumPayload = &record->minimum.m_Payload0;
    const unsigned long* maximumPayload = &record->maximum.m_Payload0;
    for (unsigned long componentIndex = 0; componentIndex < componentCount; ++componentIndex)
    {
        if (!IsShadingPropertyValueWithinRange(valuePayload[componentIndex],
                                               minimumPayload[componentIndex],
                                               maximumPayload[componentIndex]))
        {
            return false;
        }
    }
    return true;
}

Genresult __thiscall CMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // FUN_06eb23c0: the target guard covers typed copy only.
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    void* target = GetParameterAddress(index);
    if (target != nullptr)
    {
        unsigned long* words = (unsigned long*)target;
        switch (typed->m_Type)
        {
        case MATERIAL_PARAM_VECTOR4:
            words[3] = typed->m_Payload3;
            [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            words[2] = typed->m_Payload2;
            words[1] = typed->m_Payload1;
            [[fallthrough]];
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            words[0] = typed->m_Payload0;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char** textTarget = (char**)target;
            delete[] *textTarget;
            *textTarget = nullptr;
            const char* source = (const char*)(typed->m_Payload0);
            if (source == nullptr)
                break;

            const size_t size = std::strlen(source) + 1;
            char* copy = new char[size];
            *textTarget = copy;
            // Retail re-reads the source after storing the allocation.
            std::strcpy(copy, (const char*)(typed->m_Payload0));
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent** componentTarget = static_cast<IDAComponent**>(target);
            IDAComponent* previous = *componentTarget;
            IDAComponent* component = reinterpret_cast<IDAComponent*>(typed->m_Payload0);
            *componentTarget = component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
            break;
        }
        default:
            break;
        }
    }
    if (std::strcmp(record->name, "Dc") == 0)
    {
        // Copied as stored: the colour may come straight from a material file.
        BitCopy(m_Ambient[0], m_DiffuseR);
        BitCopy(m_Ambient[1], m_DiffuseG);
        BitCopy(m_Ambient[2], m_DiffuseB);
        BitCopy(m_Ambient[3], m_Opacity);
    }
    else if (std::strcmp(record->name, "Oc") == 0)
        ApplyOcFlag();
    return GR_OK;
}

Genresult __thiscall CDetailMap2PassMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // FUN_06eb6c40: the shared store, then the flip flags are normalised to 0 / 1.
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

Genresult __thiscall CDetailMapMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // FUN_06eb6c40: the shared store, then the flip flags are normalised to 0 / 1.
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

Genresult __thiscall CTwoDetailMapMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // FUN_06ebb3f0: the shared store, then the flip flags are normalised to 0 / 1.
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == TWO_DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == TWO_DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

unsigned long __thiscall CNebulaMaterial::GetParameterTable(void** outBase)
{
    InitializeNebulaPropertySchema();
    if (outBase != nullptr)
        *outBase = g_NebulaPropertySchema;
    return 4;
}

unsigned long __thiscall CFLightMapMaterial::GetParameterTable(void** outBase)
{
    InitializeLightMapPropertySchema();
    if (outBase != nullptr)
        *outBase = g_LightMapPropertySchema;
    return 4;
}

unsigned long __thiscall CAtmosphereMaterial::GetParameterTable(void** outBase)
{
    // LAB_06eb25c0 / 06eb28ce; retail schema at DAT_06ed7ca0.
    ShadingPropertyRecord* schema = GetAtmospherePropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return 9;
}

unsigned long __thiscall CSinglePassMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetSinglePassPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return 10;
}

unsigned long __thiscall CEcEtMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetEcEtPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return 5;
}

unsigned long __thiscall CDcDtEtMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetDcDtEtPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return 9;
}

unsigned long __thiscall CBtDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeBtDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = g_BtDetailPropertySchema;
    return 13;
}

unsigned long __thiscall CDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeDetailMapPropertySchema();
    if (outBase != nullptr)
        *outBase = g_DetailMapPropertySchema;
    return 13;
}

unsigned long __thiscall CDetailMap2PassMaterial::GetParameterTable(void** outBase)
{
    InitializeDetail2PassPropertySchema();
    if (outBase != nullptr)
        *outBase = g_Detail2PassPropertySchema;
    return 13;
}

unsigned long __thiscall CIllumDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeIllumDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = g_IllumDetailPropertySchema;
    return 18;
}

unsigned long __thiscall CMasked2DetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeMaskedDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = g_MaskedDetailPropertySchema;
    return 18;
}

unsigned long __thiscall CNullMaterial::GetParameterTable(void** outBase)
{
    // LAB_06eb3da0: g_NullMaterial has no properties.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

void* __thiscall CNullMaterial::GetParameterAddress(unsigned long /*Index*/)
{
    // FUN_06eb1a00.
    return nullptr;
}

void* __thiscall CNebulaMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06ebc5a0: actual texture block, not fields of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].addressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].addressV;
    default: return nullptr;
    }
}

void* __thiscall CFLightMapMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06ebc5a0: actual texture block, not fields of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].addressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].addressV;
    default: return nullptr;
    }
}

void* __thiscall CAtmosphereMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case ATMOSPHERE_AMBIENT:
        return m_Ambient;
    case ATMOSPHERE_DIFFUSE:
        return &m_DiffuseR;
    case ATMOSPHERE_FADE_TEXTURE_NAME:
        return &m_TexBlocks[0].name;
    case ATMOSPHERE_FADE_TEXTURE_WRAP:
        return &m_TexBlocks[0].flags;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].addressU;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].addressV;
    case ATMOSPHERE_FADE_OFF:
        return &m_FadeOff;
    case ATMOSPHERE_ALPHA:
        return &m_Alpha;
    case ATMOSPHERE_SCALE:
        return &m_Scale;
    default:
        return nullptr;
    }
}

void* __thiscall CEcEtMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06eb89e0: g_EcEt's five-record table addresses Emissive at
    // +0x50 and the single Et texture block at +0x18/+1C/+20/+24.
    switch (index)
    {
    case EC_ET_EMISSIVE:
        return m_Emissive;
    case EC_ET_EMISSIVE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].name);
    case EC_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[0].flags;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].addressU;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].addressV;
    default:
        return nullptr;
    }
}

void* __thiscall CDcDtEtMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06eb5dd0: Dc, then the diffuse and emissive texture blocks.
    switch (index)
    {
    case DC_DT_ET_DIFFUSE:
        return &m_DiffuseR;
    case DC_DT_ET_DIFFUSE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].name);
    case DC_DT_ET_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].flags;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].addressU;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].addressV;
    case DC_DT_ET_EMISSIVE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[1].name);
    case DC_DT_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[1].flags;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].addressU;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].addressV;
    default:
        return nullptr;
    }
}

void* __thiscall CBtDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case BT_DETAIL_AMBIENT: return m_Ambient;
    case BT_DETAIL_DIFFUSE: return &m_DiffuseR;
    case BT_DETAIL_EMISSIVE: return m_Emissive;
    case BT_DETAIL_SPECULAR: return m_Specular;
    case BT_DETAIL_SPECULAR_POWER: return &m_SpecularPower;
    case BT_DETAIL_OPACITY: return &m_Opacity;
    case BT_DETAIL_TEXTURE_NAME: return &m_TexBlocks[0].name;
    case BT_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[0].flags;
    case BT_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].addressU;
    case BT_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].addressV;
    case BT_DETAIL_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].name;
    case BT_DETAIL_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].flags;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].addressU;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].addressV;
    default: return nullptr;
    }
}

void* __thiscall CDetailMap2PassMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06eb6b80, shared with g_DetailMapMaterial.
    switch (index)
    {
    case DETAIL_MAP_AMBIENT: return m_Ambient;
    case DETAIL_MAP_DIFFUSE: return &m_DiffuseR;
    case DETAIL_MAP_DIFFUSE_TEXTURE_NAME: return &m_TexBlocks[0].name;
    case DETAIL_MAP_DIFFUSE_TEXTURE_WRAP: return &m_TexBlocks[0].flags;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].addressU;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].addressV;
    case DETAIL_MAP_FLIP_U: return &m_DetailFlipU;
    case DETAIL_MAP_FLIP_V: return &m_DetailFlipV;
    case DETAIL_MAP_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].name;
    case DETAIL_MAP_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].flags;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].addressU;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].addressV;
    case DETAIL_MAP_TILE_RATE: return &m_DetailTileRate0;
    default: return nullptr;
    }
}

void* __thiscall CDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06eb6b80, shared with g_DetailMap2Dm1Msk2PassMaterial.
    switch (index)
    {
    case DETAIL_MAP_AMBIENT: return m_Ambient;
    case DETAIL_MAP_DIFFUSE: return &m_DiffuseR;
    case DETAIL_MAP_DIFFUSE_TEXTURE_NAME: return &m_TexBlocks[0].name;
    case DETAIL_MAP_DIFFUSE_TEXTURE_WRAP: return &m_TexBlocks[0].flags;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].addressU;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].addressV;
    case DETAIL_MAP_FLIP_U: return &m_DetailFlipU;
    case DETAIL_MAP_FLIP_V: return &m_DetailFlipV;
    case DETAIL_MAP_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].name;
    case DETAIL_MAP_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].flags;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].addressU;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].addressV;
    case DETAIL_MAP_TILE_RATE: return &m_DetailTileRate0;
    default: return nullptr;
    }
}

void* __thiscall CTwoDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06ebb2e0: all 18 targets, including the distinct third texture block.
    switch (index)
    {
    case TWO_DETAIL_MAP_AMBIENT:
        return m_Ambient;
    case TWO_DETAIL_MAP_DIFFUSE:
        return &m_DiffuseR;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME:
        return &m_TexBlocks[0].name;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].flags;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].addressU;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].addressV;
    case TWO_DETAIL_MAP_FLIP_U:
        return &m_DetailFlipU;
    case TWO_DETAIL_MAP_FLIP_V:
        return &m_DetailFlipV;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME:
        return &m_TexBlocks[1].name;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP:
        return &m_TexBlocks[1].flags;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].addressU;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].addressV;
    case TWO_DETAIL_MAP_TILE_RATE0:
        return &m_DetailTileRate0;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME:
        return &m_TexBlocks[2].name;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP:
        return &m_TexBlocks[2].flags;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[2].addressU;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[2].addressV;
    case TWO_DETAIL_MAP_TILE_RATE1:
        return &m_DetailTileRate1;
    default:
        return nullptr;
    }
}

void* __thiscall CSinglePassMaterial::GetParameterAddress(unsigned long index)
{
    // LAB_06ebd770: ten SinglePass targets; unsigned out-of-range returns null.
    switch (index)
    {
    case SINGLE_PASS_AMBIENT:
        return m_Ambient;
    case SINGLE_PASS_DIFFUSE:
        return &m_DiffuseR;
    case SINGLE_PASS_EMISSIVE:
        return m_Emissive;
    case SINGLE_PASS_SPECULAR:
        return m_Specular;
    case SINGLE_PASS_SPECULAR_POWER:
        return &m_SpecularPower;
    case SINGLE_PASS_OPACITY:
        return &m_Opacity;
    case SINGLE_PASS_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].name);
    case SINGLE_PASS_TEXTURE_WRAP:
        return &m_TexBlocks[0].flags;
    case SINGLE_PASS_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].addressU;
    case SINGLE_PASS_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].addressV;
    default:
        return nullptr;
    }
}

void CMaterial::ApplyOcFlag()
{
    // Run by FUN_06eb6c40 / FUN_06eb23c0 after a store to "Oc".
    const bool opacityBlend = (m_Opacity < 1.0f);
    m_Alphablend = opacityBlend ? 1 : 0;
    m_Alphatest = 0;
    if (opacityBlend)
        return;
    const unsigned long handle = m_TexBlocks[0].handle;
    if (handle == 0)
        return;
    // FUN_06ed0b60(0) = 0; GetTextureFormat (pipeline +0xC8) overwrites it.
    int formatIndex = 0;
    const Genresult result = m_Pipeline->GetTextureFormat((void*)handle, &formatIndex);
    if (result < 0)
        return;
    m_Alphatest = (PixelFormatAlphaBits(formatIndex) == 1) ? 1 : 0;
    const bool dxtRange =
        (formatIndex >= DXT_FORMAT_INDEX_MIN && formatIndex <= DXT_FORMAT_INDEX_MAX);
    const bool hasAlpha = dxtRange || (PixelFormatHasAlpha(formatIndex) != 0);
    if (hasAlpha && m_Alphatest == 0)
        m_Alphablend = 1;
    else
        m_Alphablend = 0;
}
