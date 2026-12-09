// The growable vertex and index batch the effect draw code fills, and its flush to the renderer.
//
// The batch is declared in EffectVertexBatch.h; this file also holds the batch's static init
// and shutdown and the effect math-engine cache (g_EffectMathEngine).
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectVertexBatch.h"

#include "DALib/DALib.h"
#include "BeamEffect.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"   // ICamera (EffectVertexBatch::Flush, vt+0x40)
#include "Shading/Shading.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstring>
#include <new>

EffectVertexBatch g_EffectVertexBatch = {};
unsigned char g_EffectVertexBatchDtorOnce = 0;
CI3DMathEngine* g_EffectMathEngine = nullptr; // DAT_00674f50 (Effect.cpp math cache)

// Types and helpers local to this file.
namespace
{
    struct EffectVertexBatchAutoInit
    {
        EffectVertexBatchAutoInit()
        {
            EffectVertexBatch::StaticInit();
        }
        ~EffectVertexBatchAutoInit()
        {
            EffectVertexBatch::StaticShutdown();
        }
    };

    EffectVertexBatchAutoInit g_EffectVertexBatchAutoInit;

    constexpr unsigned EFFECT_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    constexpr int DEFAULT_GROWTH = 0x80;

    // DAT_005d9a04 — SetTextureStageState stage 0: (type,value) chain, type starts at 1.
    // Walked as: value=[p+4], next_type=[p+8], p+=8 until next_type==0.
    int const g_TssStage0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE,
        D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE,
        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
        D3DTSS_ALPHAARG2, D3DTA_DIFFUSE,
        0
    };

    // DAT_005d9a3c — stage 1.
    int const g_TssStage1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE,
        D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT,
        D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
        D3DTSS_ALPHAARG2, D3DTA_CURRENT,
        0
    };

    // DAT_005d99dc — SetRenderState chain, state starts at 0x8d.
    int const g_RsSetup[] = {
        D3DRS_COLORVERTEX, 1,
        D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1,
        0
    };

    // DAT_005d99f4 — restore.
    int const g_RsRestore[] = {
        D3DRS_COLORVERTEX, 0,
        0
    };

    void BatchFree(void* ptr)
    {
        operator delete(ptr);
    }

} // namespace

void EffectVertexBatch::GrowIndexBuffer(unsigned extraWords)
{
    unsigned short* newBuf = static_cast<unsigned short*>(operator new(
        (size_t)(m_IndexCapacity + extraWords) * sizeof(unsigned short), std::nothrow));
    if (newBuf == nullptr)
        return;
    if (m_Indices != nullptr)
        std::memcpy(newBuf, m_Indices,
                    (size_t)m_IndexCapacity * sizeof(unsigned short));
    BatchFree(m_Indices);
    m_Indices = newBuf;
    m_IndexCapacity = m_IndexCapacity + extraWords;
}

namespace
{
    void ApplyTssTable(IRenderPipeline* pipe, int stage, int const* table)
    {
        int type = table[0];
        int const* p = table;
        while (type != 0)
        {
            int const value = p[1];
            pipe->SetTextureStageState(stage, type, value);
            type = p[2];
            p = p + 2;
        }
    }

    void ApplyRsTable(IRenderPipeline* pipe, int const* table)
    {
        int state = table[0];
        int const* p = table;
        while (state != 0)
        {
            int const value = p[1];
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, value);
            state = p[2];
            p = p + 2;
        }
    }

    // The shape's GPU texture handle for a frame, or 0 without a texture.
    // Retail: 0x00425640
    void* ResolveBeamTextureHandle(void* shapeObj, int frame)
    {
        return (static_cast<TexShape const*>(shapeObj))->GetGPUHandle(frame);
    }
} // namespace

void EffectVertexBatch::StaticInit()
{
    g_EffectVertexBatch.m_Vertices = nullptr;
    g_EffectVertexBatch.m_VertCount = 0;
    g_EffectVertexBatch.m_Indices = nullptr;
    g_EffectVertexBatch.m_IndexCount = 0;
    g_EffectVertexBatch.m_Pipeline = nullptr;
    g_EffectVertexBatch.m_VertCapacity = 0;
    g_EffectVertexBatch.m_IndexCapacity = 0;
    g_EffectVertexBatch.m_CloseLoop = 0;
    g_EffectVertexBatch.m_StripMode = 0;
    g_EffectVertexBatch.m_StripCounter = 0;
    g_EffectVertexBatch.m_Type = 1;
    g_EffectVertexBatch.m_Fvf = EFFECT_FVF;
    g_EffectVertexBatch.m_Growth = DEFAULT_GROWTH;
    g_EffectVertexBatch.m_ColorA = 0xff;
    g_EffectVertexBatch.m_ColorB = 0xff;
    g_EffectVertexBatch.m_ColorG = 0xff;
    g_EffectVertexBatch.m_ColorR = 0xff;
    g_EffectVertexBatch.m_V = 0.0f;
    g_EffectVertexBatch.m_U = 0.0f;
}

void EffectVertexBatch::StaticShutdown()
{
    if ((g_EffectVertexBatchDtorOnce & 1) != 0)
        return;
    g_EffectVertexBatchDtorOnce =
        (unsigned char)(g_EffectVertexBatchDtorOnce | 1u);

    if (g_EffectVertexBatch.m_Pipeline != nullptr)
    {
        g_EffectVertexBatch.m_Pipeline->Release();
        g_EffectVertexBatch.m_Pipeline = nullptr;
    }
    if (g_EffectVertexBatch.m_Vertices != nullptr)
    {
        BatchFree(g_EffectVertexBatch.m_Vertices);
        g_EffectVertexBatch.m_Vertices = nullptr;
    }
    if (g_EffectVertexBatch.m_Indices != nullptr)
    {
        BatchFree(g_EffectVertexBatch.m_Indices);
        g_EffectVertexBatch.m_Indices = nullptr;
    }
}

void EffectVertexBatch::Destroy()
{
    // FUN_0046e9c0. The buffers are freed without a null test.
    if (m_Pipeline != nullptr)
    {
        m_Pipeline->Release();
        m_Pipeline = nullptr;
    }
    BatchFree(m_Vertices);
    m_Vertices = nullptr;
    BatchFree(m_Indices);
    m_Indices = nullptr;
}

void EffectVertexBatch::GrowVertices()
{
    // FUN_0046ecd0: nothing while count < capacity (unsigned). Otherwise grow by +0x1c; a null
    // from VC6's operator new leaves the batch untouched (std::nothrow here), and the old buffer
    // is freed even when null.
    if ((unsigned)m_VertCount < m_VertCapacity)
        return;

    EffectVertex* newBuf = static_cast<EffectVertex*>(operator new(
        (size_t)((unsigned)m_Growth + m_VertCapacity) *
            sizeof(EffectVertex),
        std::nothrow));
    if (newBuf == nullptr)
        return;

    if (m_Vertices != nullptr)
        std::memcpy(newBuf, m_Vertices,
                    (size_t)m_VertCapacity * sizeof(EffectVertex));
    BatchFree(m_Vertices);
    m_Vertices = newBuf;
    m_VertCapacity = m_VertCapacity + (unsigned)m_Growth;
}

// Retail: 0x0046ebc0
void EffectVertexBatch::Reset()
{
    m_VertCount = 0;
    m_StripMode = 0;
    m_CloseLoop = 0;
    m_StripCounter = 0;
    m_IndexCount = 0;
    GrowVertices();
    if (m_IndexCapacity < (unsigned)m_IndexCount + 1)
        GrowIndexBuffer((unsigned)(m_Growth * 3));
}

// Retail: 0x0046eab0
int EffectVertexBatch::Append(float x, float y, float z)
{
    if (m_StripMode != 0)
    {
        if ((m_StripCounter & 3) == 3)
        {
            m_VertCount = m_VertCount + 2;
            GrowVertices();
            EffectVertex* base = m_Vertices;
            int const c = m_VertCount;
            base[c - 2] = base[c - 5];
            base[c - 1] = base[c - 3];
        }
        m_StripCounter = m_StripCounter + 1;
    }

    EffectVertex* vert = &m_Vertices[m_VertCount];
    vert->r = m_ColorR;
    vert->g = m_ColorG;
    vert->b = m_ColorB;
    vert->a = m_ColorA;
    vert->u = m_U;
    vert->v = m_V;
    vert->x = x;
    vert->y = y;
    vert->z = z;
    m_VertCount = m_VertCount + 1;
    GrowVertices();
    return m_VertCount - 1;
}

// Retail: 0x004fcb40
void EffectVertexBatch::EnsureIndices(int needed)
{
    if (m_IndexCapacity >= (unsigned)(m_IndexCount + needed))
        return;
    GrowIndexBuffer((unsigned)(m_Growth * 3));
}

// Retail: 0x004fc9a0
void EffectVertexBatch::PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2)
{
    if (m_IndexCapacity < (unsigned)(m_IndexCount + 3))
        GrowIndexBuffer((unsigned)(m_Growth * 3));

    m_Indices[m_IndexCount] = i0;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i1;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i2;
    m_IndexCount = m_IndexCount + 1;
}

// Retail: 0x004fca50
void EffectVertexBatch::PushQuad(unsigned short i0, unsigned short i1, unsigned short i2,
                                  unsigned short i3)
{
    if (m_IndexCapacity < (unsigned)(m_IndexCount + 6))
        GrowIndexBuffer((unsigned)(m_Growth * 3));

    m_Indices[m_IndexCount] = i0;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i1;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i2;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i0;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i2;
    m_IndexCount = m_IndexCount + 1;
    m_Indices[m_IndexCount] = i3;
    m_IndexCount = m_IndexCount + 1;
}

void EffectVertexBatch::SetColor(float r, float g, float b)
{
    // FUN_004fc950: each argument * 255.0 (double 0x005c89c0) truncated, the low byte stored.
    m_ColorR = (unsigned char)(long)((double)r * 255.0);
    m_ColorG = (unsigned char)(long)((double)g * 255.0);
    m_ColorB = (unsigned char)(long)((double)b * 255.0);
    m_ColorA = 0xff;
}

void EffectVertexBatch::ClearCounts()
{
    m_VertCount = 0;
    m_StripMode = 0;
    m_CloseLoop = 0;
    m_StripCounter = 0;
    m_IndexCount = 0;
}

void EffectVertexBatch::DrawPrimitive()
{
    int count = m_VertCount;
    if (count == 0)
        return;

    if (m_CloseLoop != 0)
    {
        m_Vertices[count] = m_Vertices[0];
        ++count;
        m_VertCount = count;
    }
    if (m_Pipeline != nullptr)
    {
        m_Pipeline->DrawPrimitive(m_Type, m_Fvf, m_Vertices,
                                  (unsigned)count, nullptr);
    }
}

// FUN_004f9de0. Its sole caller is the beam branch of FUN_004f7480. It works on the Effect.cpp
// batch DAT_00674c7c directly; DALib::g_Pipeline is re-read for every call and never tested.
void EffectVertexBatch::Flush(ICamera* cam)
{
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyTssTable(DALib::g_Pipeline, 0, g_TssStage0);
    ApplyTssTable(DALib::g_Pipeline, 1, g_TssStage1);
    ApplyRsTable(DALib::g_Pipeline, g_RsSetup);

    // The code_beam texture (DAT_00674f54), frame 0.
    DALib::g_Pipeline->SetTextureStageTexture(0, ResolveBeamTextureHandle(g_BeamEffectTexture, 0));

    DALib::g_Pipeline->SetRenderState(D3DRS_CLIPPING, 1);  // CLIPPING
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);  // CULLMODE = NONE
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 1);   // ZENABLE
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);   // ZWRITEENABLE
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);  // ALPHABLENDENABLE
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);  // SRCBLEND = ONE
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);  // DESTBLEND = ONE

    int savedLighting = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_LIGHTING, &savedLighting);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);

    IRenderPipeline* const modelviewPipe = DALib::g_Pipeline;
    modelviewPipe->SetModelview(cam->GetViewTransform());

    // The batch's pipeline reference (DAT_00674c94) is replaced; retail's own null test on the
    // smart-pointer assignment.
    if (batch->m_Pipeline != nullptr)
    {
        batch->m_Pipeline->Release();
        batch->m_Pipeline = nullptr;
    }
    IRenderPipeline* const taken = DALib::g_Pipeline;
    if (taken != nullptr)
    {
        batch->m_Pipeline = taken;
        taken->AddRef();
    }

    // No count or buffer test.
    if (batch->m_Pipeline != nullptr)
    {
        batch->m_Pipeline->DrawIndexedPrimitiveUp(
            4, batch->m_Fvf, batch->m_Vertices, (unsigned)batch->m_VertCount,
            batch->m_Indices, (unsigned)batch->m_IndexCount, 0);
        if (batch->m_Pipeline != nullptr)
        {
            batch->m_Pipeline->Release();
            batch->m_Pipeline = nullptr;
        }
    }

    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, savedLighting);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    ApplyRsTable(DALib::g_Pipeline, g_RsRestore);
}
