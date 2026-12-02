// The helpers Win3DDrawAll calls around its draw loop: the batched immediate lines, the button
// montage and the UI overlay pipeline state. Declared in win3d_renderables.h.
//
// Retail: freelancer.exe, Win3D draw helpers (FUN_0059e300 and neighbours).

#include "Interface/win3d_renderables.h"
#include "Interface/win3d.h"
#include "Interface/win3d_render.h"
#include "Interface/win3d_immediate.h"
#include "dacom.h"
#include "Common/Fonts/font_atlas.h"
#include "NeuroNet/Controls/nn_montage_draw.h"
#include "Common/Graphics/screen_quad_state.h"
#include "Space/Cameras/space_camera.h"
#include "DALib.h"
#include "render/IRenderPipeline.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

int g_DrawCallCount = 0;

static_assert(sizeof(ImmedVertex) == 0x10, "FImmedVertex is 0x10 bytes");
static_assert(offsetof(ImmedBatcher, m_VertBase) == 0x0c, "immed VertBase");
static_assert(offsetof(ImmedBatcher, m_VertCount) == 0x1c, "immed VertCount");
static_assert(offsetof(ImmedBatcher, m_Dirty) == 0x24, "immed Dirty");
static_assert(sizeof(ImmedBatcher) == 0x28, "FImmedBatcher is 0x28 bytes");

// Static initializers LAB_005a28c0 / LAB_005a2900.
ImmedBatcher g_ImmedBatchA = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                               nullptr, 0, 0, 1, 0, {0, 0}}; // DAT_0067dd90
ImmedBatcher g_ImmedBatchB = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                               nullptr, 0, 0, 1, 0, {0, 0}}; // DAT_0067dd68

namespace
{
    // DAT_006105b5 — default 1; forces texture stage states 0x10 / 0x11 on in the overlay prep.
    unsigned char g_UIOverlayForceTss = 1;

    IRenderPipeline* GetPipe()
    {
        if (DALib::g_Pipeline == nullptr)
            return nullptr;
        return DALib::g_Pipeline;
    }

    void ResetImmedBatchDirty()
    {
        // FUN_005a29b0
        if (g_ImmedBatchA.m_Dirty != 0)
        {
            g_ImmedBatchA.m_Dirty = 0;
            g_ImmedBatchA.m_VertCount = 0;
            g_ImmedBatchA.m_IndexCount = 0;
            g_ImmedBatchA.m_VertCursor = g_ImmedBatchA.m_VertBase;
            g_ImmedBatchA.m_IndexCursor = g_ImmedBatchA.m_IndexBase;
        }
        if (g_ImmedBatchB.m_Dirty == 0)
            return;

        g_ImmedBatchB.m_Dirty = 0;
        g_ImmedBatchB.m_VertCount = 0;
        g_ImmedBatchB.m_IndexCount = 0;
        g_ImmedBatchB.m_VertCursor = g_ImmedBatchB.m_VertBase;
        g_ImmedBatchB.m_IndexCursor = g_ImmedBatchB.m_IndexBase;
    }

    // {state, value} tables the flush walks until a zero state: DAT_005e6014 (render states
    // on), DAT_005e602c (render states off), DAT_005e603c (texture stage states, applied to
    // stage 0 and then stage 1).
    struct ImmedStatePair
    {
        int state;
        int value;
    };
    ImmedStatePair const g_ImmedRsOn[] = {{0x8d, 1}, {0x91, 1}, {0, 0}};
    ImmedStatePair const g_ImmedRsOff[] = {{0x8d, 0}, {0, 0}};
    ImmedStatePair const g_ImmedTss[] = {{1, 1}, {2, 2}, {3, 1}, {4, 1}, {5, 2}, {6, 1}, {0, 0}};

    // The handle the flush passes for "the pipeline's current buffer".
    void* const g_ImmedCurrentBuffer = reinterpret_cast<void*>((intptr_t)(-1));

    // Retail's EH-guarded stack object: the state is read into it and set to 0, and written
    // back when it goes out of scope.
    struct ImmedStateSaver
    {
        IRenderPipeline* pipe;
        int state;
        int saved;

        explicit ImmedStateSaver(int inState) : pipe(DALib::g_Pipeline), state(inState), saved(0)
        {
            pipe->GetRenderState((D3DRENDERSTATETYPE)state, &saved);
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, 0);
        }

        ~ImmedStateSaver()
        {
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, saved);
        }
    };

    // FUN_005a2ee0 (thiscall on a batcher).
    void FlushImmedBatch(ImmedBatcher* batch)
    {
        // The dirty byte is raised before the empty test.
        batch->m_Dirty = 1;
        if (batch->m_VertCount == 0)
            return;

        CSpaceCamera* const winCamera = Win3DGetCamera();
        if (batch->m_Ortho == 0)
        {
            Win3DApplyCamera(AsCamera(winCamera));
            Win3DDisable(WIN3D_LIGHTING_CAP);
            Win3DDisable(WIN3D_DEPTH_TEST);
            Win3DDisable(WIN3D_CULL_FACE);
            Win3DDisable(WIN3D_TEXTURE2D);
            Win3DEnable(WIN3D_BLEND);
            Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        }
        else
        {
            Win3DDisable(WIN3D_LIGHTING_CAP);
            Win3DDisable(WIN3D_TEXTURE2D);
            Win3DDisable(WIN3D_CULL_FACE);
            Win3DDisable(WIN3D_DEPTH_TEST);
            Win3DDisable(WIN3D_FOG);
            DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            Win3DSetOrtho2DForCamera(winCamera);
            DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
            Win3DEnable(WIN3D_BLEND);
            Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        }

        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.flags = 2;
        desc.position.base = reinterpret_cast<unsigned char const*>(batch->m_VertBase);
        desc.position.byteSize = 0xc;
        desc.position.stride = 0x10;
        desc.diffuse.base = reinterpret_cast<unsigned char const*>(batch->m_VertBase) + 0xc;
        desc.diffuse.byteSize = 4;
        desc.diffuse.stride = 0x10;
        desc.srcFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE;
        desc.srcCount = (unsigned int)batch->m_VertCount;

        for (ImmedStatePair const* pair = g_ImmedRsOn; pair->state != 0; ++pair)
            DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->state, pair->value);
        {
            ImmedStateSaver lightingSaver(0x89);
            for (ImmedStatePair const* pair = g_ImmedTss; pair->state != 0; ++pair)
                DALib::g_Pipeline->SetTextureStageState(0, pair->state, pair->value);
            for (ImmedStatePair const* pair = g_ImmedTss; pair->state != 0; ++pair)
                DALib::g_Pipeline->SetTextureStageState(1, pair->state, pair->value);

            // The first non-zero result skips the rest; the draw's own result is not read.
            unsigned int vbOffset = 0;
            unsigned int ibOffset = 0;
            if (batch->m_VB->CopyVertices(g_ImmedCurrentBuffer, &vbOffset, &desc, 0,
                                        (unsigned int)batch->m_VertCount) == 0 &&
                batch->m_IB->CopyIndices(g_ImmedCurrentBuffer, &ibOffset, batch->m_IndexBase,
                                       (unsigned int)batch->m_IndexCount) == 0 &&
                batch->m_VB->SelectVB(g_ImmedCurrentBuffer) == 0 &&
                batch->m_IB->SelectIB(g_ImmedCurrentBuffer, vbOffset, 0, 0) == 0)
            {
                batch->m_Draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0,
                                                  (unsigned int)batch->m_VertCount,
                                                  ibOffset,
                                                  (unsigned int)batch->m_IndexCount);
            }

            // The perspective again after an ortho flush; the saver restores RS 0x89 last.
            for (ImmedStatePair const* pair = g_ImmedRsOff; pair->state != 0; ++pair)
                DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->state, pair->value);
            if (batch->m_Ortho != 0)
                Win3DApplyCamera(AsCamera(winCamera));
        }
    }

    // FUN_005a2df0 (thiscall). The cursors are left to the reset; the query results are not
    // read.
    void CreateImmedBatch(ImmedBatcher* batch)
    {
        batch->m_VertBase = static_cast<ImmedVertex*>(operator new(0xc000));
        batch->m_IndexBase = static_cast<unsigned short*>(operator new(0x3000));
        batch->m_VertCount = 0;
        batch->m_IndexCount = 0;
        if (batch->m_VB == nullptr)
            DALib::g_Pipeline->QueryInterface(Iids::g_RPVertexBuffer,
                                            reinterpret_cast<void**>(&batch->m_VB));
        if (batch->m_IB == nullptr)
            DALib::g_Pipeline->QueryInterface(Iids::g_RPIndexBuffer,
                                            reinterpret_cast<void**>(&batch->m_IB));
        if (batch->m_Draw == nullptr)
            DALib::g_Pipeline->QueryInterface(Iids::g_RPDraw, reinterpret_cast<void**>(&batch->m_Draw));
    }

    // FUN_005a2e80 (thiscall).
    void DestroyImmedBatch(ImmedBatcher* batch)
    {
        if (batch->m_VertBase != nullptr)
        {
            operator delete(batch->m_VertBase);
            batch->m_VertBase = nullptr;
        }
        if (batch->m_IndexBase != nullptr)
        {
            operator delete(batch->m_IndexBase);
            batch->m_IndexBase = nullptr;
        }
        if (batch->m_VB != nullptr)
        {
            batch->m_VB->Release();
            batch->m_VB = nullptr;
        }
        if (batch->m_IB != nullptr)
        {
            batch->m_IB->Release();
            batch->m_IB = nullptr;
        }
        if (batch->m_Draw != nullptr)
        {
            batch->m_Draw->Release();
            batch->m_Draw = nullptr;
        }
    }

    void FlushImmedBatchers()
    {
        // FUN_005a2a20
        FlushImmedBatch(&g_ImmedBatchA);
        FlushImmedBatch(&g_ImmedBatchB);
    }

    void EnsureButtonMontage()
    {
        // FUN_00559c10
        if (!g_ButtonMontageLoaded)
            LoadButtonMontage();
    }

    void FlushMontageButtons()
    {
        // FUN_00559c20 -- the body lives in NNMontageFlushButtons (nn_montage_draw.cpp).
        NNMontageFlushButtons();
    }

    void PrepUIOverlayPipeline()
    {
        // FUN_00417f10. Retail first calls an empty function (0x00401e90) with 0x1701.
        Win3DPushProjection();
        Win3DSetOrtho2D();

        IRenderPipeline* pipe = GetPipe();
        if (pipe != nullptr)
        {
            int savedTss10 = 0;
            int savedTss11 = 0;
            pipe->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedTss10);
            pipe->GetTextureStageState(0, D3DTSS_MINFILTER, &savedTss11);
            if (g_UIOverlayForceTss != 0)
            {
                pipe->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
                pipe->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
            }

            int saved17 = 0;
            int saved0E = 0;
            pipe->GetRenderState(D3DRS_ZFUNC, &saved17);
            pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
            pipe->GetRenderState(D3DRS_ZWRITEENABLE, &saved0E);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);

            // The font atlas list (DAT_00616670), found by its key with no material-key call
            // before it.
            ScreenQuadFlush(pipe, FontAtlasMaterialKey());

            pipe->SetTextureStageState(0, D3DTSS_MAGFILTER, savedTss10);
            pipe->SetTextureStageState(0, D3DTSS_MINFILTER, savedTss11);
            Win3DPopProjection();
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, saved0E);
            pipe->SetRenderState(D3DRS_ZFUNC, saved17);
        }
        else
        {
            Win3DPopProjection();
        }
    }
}

void Win3DImmedBatchReset()
{
    ResetImmedBatchDirty();
}

void Win3DImmedBatchFlushAll()
{
    FlushImmedBatchers();
}

void ImmedBatcher::AddLine(Vector const* a, Vector const* b, unsigned long color,
                            unsigned long edgeColor, float width)
{
    // FUN_005a2a40. Signed compares; the reset is inlined.
    if (m_IndexCount + 12 >= 0x1800 || m_VertCount + 8 >= 0xc00)
    {
        FlushImmedBatch(&g_ImmedBatchA);
        FlushImmedBatch(&g_ImmedBatchB);
        ResetImmedBatchDirty();
    }

    // The index count first, then twelve indices on the current vertex count (16-bit adds),
    // then the vertex count.
    m_IndexCount += 12;
    static unsigned short const LINE_INDEX_OFFSETS[12] = {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5};
    for (int index = 0; index < 12; ++index)
    {
        *m_IndexCursor = (unsigned short)(
            (unsigned short)m_VertCount + LINE_INDEX_OFFSETS[index]);
        ++m_IndexCursor;
    }
    m_VertCount += 8;

    // atan2(dx, dy) -- the arguments in that order -- plus DAT_005d3e88. x87: the cosine is
    // rounded to float before the multiply; the sine * Width stays double.
    double const dx = (double)b->x - (double)a->x;
    double const dy = (double)b->y - (double)a->y;
    double const angle = atan2(dx, dy) + 1.57079632675;
    float const cosAngle = (float)cos(angle);
    double const sinW = sin(angle) * (double)width;
    double const cosW = (double)cosAngle * (double)width;

    // A, A + off, B, B + off, A, A - off, B, B - off with off = (SinW, CosW, 0).
    ImmedVertex vertices[8];
    vertices[0] = {a->x, a->y, a->z, color};
    vertices[1] = {(float)((double)a->x + sinW),
                   (float)((double)a->y + cosW), a->z, edgeColor};
    vertices[2] = {b->x, b->y, b->z, color};
    vertices[3] = {(float)((double)b->x + sinW),
                   (float)((double)b->y + cosW), b->z, edgeColor};
    vertices[4] = {a->x, a->y, a->z, color};
    vertices[5] = {(float)((double)a->x - sinW),
                   (float)((double)a->y - cosW), a->z, edgeColor};
    vertices[6] = {b->x, b->y, b->z, color};
    vertices[7] = {(float)((double)b->x - sinW),
                   (float)((double)b->y - cosW), b->z, edgeColor};
    for (int index = 0; index < 8; ++index)
    {
        *m_VertCursor = vertices[index];
        ++m_VertCursor;
    }
}

void Win3DImmedBatchCreateAll()
{
    // FUN_005a2970
    CreateImmedBatch(&g_ImmedBatchA);
    CreateImmedBatch(&g_ImmedBatchB);
    g_ImmedBatchB.m_Ortho = 1;
}

void Win3DImmedBatchDestroyAll()
{
    // FUN_005a2990
    DestroyImmedBatch(&g_ImmedBatchA);
    DestroyImmedBatch(&g_ImmedBatchB);
}

void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width)
{
    // FUN_005a2940
    g_ImmedBatchB.AddLine(a, b, color, edgeColor, width);
}

void ButtonMontageEnsure()
{
    EnsureButtonMontage();
}

void ButtonMontageFlushBatch()
{
    FlushMontageButtons();
}

void UIOverlayPrepPipeline()
{
    PrepUIOverlayPipeline();
}

void Win3DFlushBeforeOverlayDraw()
{
    // FUN_0045a9f0, in retail's call order.
    FlushImmedBatchers();
    ResetImmedBatchDirty();
    FlushMontageButtons();
    EnsureButtonMontage();
    PrepUIOverlayPipeline();
}
