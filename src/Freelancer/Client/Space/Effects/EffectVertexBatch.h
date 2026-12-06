// A growable XYZ|DIFFUSE|TEX1 (FVF 0x142, stride 0x18) vertex batch with 16-bit indices, used by
// the beam, particle and tunnel effects.
//
// Distinct from ScreenQuadState (DAT_00616498 FlashLight/HUD path) and from OpenGL.h
// (fixed 0x3000 OpenGL emulator). Do not merge. Object layout at DAT_00674c7c (Effect.cpp
// static); retail functions FUN_0046eab0 / FUN_0046ecd0 / FUN_0046ebc0 / FUN_004fc9a0 /
// FUN_004fca50 / FUN_004fcb40.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include <stddef.h>

struct IRenderPipeline;
struct ICamera;

// One CPU vertex — matches retail stride 0x18 / FVF 0x142.
struct EffectVertex
{
    float x;              // +0x00
    float y;              // +0x04
    float z;              // +0x08
    unsigned char b;      // +0x0C  D3DCOLOR byte order B,G,R,A
    unsigned char g;      // +0x0D
    unsigned char r;      // +0x0E
    unsigned char a;      // +0x0F
    float u;              // +0x10
    float v;              // +0x14
};

static_assert(sizeof(EffectVertex) == 0x18, "Effect vertex stride 0x18");

// Retail object starting at DAT_00674c7c. Methods take this; Effect.cpp uses the
// global g_EffectVertexBatch.
struct EffectVertexBatch
{
private:
    unsigned m_Type;                // +0x00  LAB_004f9360 writes 1
    EffectVertex* m_Vertices;      // +0x04  DAT_00674c80
    int m_VertCount;                // +0x08  DAT_00674c84
    unsigned m_Fvf;                 // +0x0C  DAT_00674c88 = 0x142
    unsigned short* m_Indices;      // +0x10  DAT_00674c8c
    int m_IndexCount;               // +0x14  DAT_00674c90
    IRenderPipeline* m_Pipeline;  // +0x18  DAT_00674c94 (AddRef'd during flush)
    int m_Growth;                   // +0x1C  DAT_00674c98 = 0x80
    unsigned m_VertCapacity;        // +0x20  DAT_00674c9c
    unsigned m_IndexCapacity;       // +0x24  DAT_00674ca0
    unsigned char m_CloseLoop;     // +0x28  DAT_00674ca4  the flush repeats vertex 0 at the end
    unsigned char m_StripMode;     // +0x29  DAT_00674ca5
    unsigned m_StripCounter;        // +0x2C  DAT_00674ca8
    unsigned char m_ColorR;         // +0x30  DAT_00674cac  (written to vert +0xE)
    unsigned char m_ColorG;         // +0x31  DAT_00674cad  (vert +0xD)
    unsigned char m_ColorB;         // +0x32  DAT_00674cae  (vert +0xC)
    unsigned char m_ColorA;         // +0x33  DAT_00674caf
    float m_U;                      // +0x34  DAT_00674cb0
    float m_V;                      // +0x38  DAT_00674cb4

    struct LayoutCheck;

    // The index-buffer growth body of FUN_004fcb40, which the reset and push paths repeat
    // inline. VC6's operator new returns null rather than throwing, and a null leaves the batch
    // as it is (std::nothrow here). The old buffer is freed even when null.
    void GrowIndexBuffer(unsigned extraWords);

public:
    void SetType(unsigned type) { m_Type = type; }
    void SetCloseLoop(unsigned char closeLoop) { m_CloseLoop = closeLoop; }
    void SetStripMode(unsigned char stripMode) { m_StripMode = stripMode; }
    void SetU(float u) { m_U = u; }
    void SetV(float v) { m_V = v; }

    // One index appended without a capacity check (the caller has made room).
    void PushIndex(unsigned short index)
    {
        m_Indices[m_IndexCount] = index;
        m_IndexCount = m_IndexCount + 1;
    }

    // The vertex and index counts and the strip state zeroed; the buffers stay.
    void ClearCounts();

    // The colour bytes of the beam builders: low byte of the truncated Scale * component * 255.0
    // for red, green and blue (no clamp), alpha 0xff. Defined in BeamEffect.cpp.
    void SetColorScaled(float scale, float r, float g, float b);

    // The set-up of the chat background's stack batch: the triangle-list type 1, empty buffers,
    // DALib::g_Pipeline AddRef'd, growth 0x80, UV 0 and the chat background colour. Defined in
    // ChatTextInputDisplay.cpp.
    void InitChatBackground();

    // Draws the vertices unindexed with the batch's primitive type; a closed batch first repeats
    // its first vertex at the end. Nothing without vertices.
    void DrawPrimitive();

    // LAB_004f9360 + atexit LAB_004f93f0: set-up and release of g_EffectVertexBatch.
    static void StaticInit();
    static void StaticShutdown();

    // FUN_004f9de0 — RS/TSS tables (DAT_005d9a04/9a3c/99dc/99f4), FUN_00425640 texture, the
    // camera's view as the modelview, DrawIndexedPrimitiveUp of g_EffectVertexBatch, restore.
    static void Flush(ICamera* cam);

    // FUN_0046e9c0 — the batch's destructor: release Pipeline (+0x18) and free both buffers.
    // Retail callers: the texture panels' atexit LAB_0050a020 (DAT_00675018 -- the port's
    // PanelVertexBatcher in TexturePanels.cpp, whose +0x04/+0x10/+0x18 are asserted to line up;
    // g_PanelBatcherAtExit calls this on it) and the unwind funclet of the chat background draw
    // FUN_0045e470 (ChatTextInputDisplay.cpp FChatBgBatch's destructor). The effect batch's own atexit
    // LAB_004f93f0 inlines the same body.
    void Destroy();

    // FUN_0046ecd0 — grow Vertices when m_VertCapacity <= VertCount (step Growth, stride 0x18).
    void GrowVertices();

    // FUN_0046ebc0 — zero VertCount/IndexCount/strip state; ensure index capacity >= 1.
    void Reset();

    // FUN_0046eab0 — append one vertex from current Color/UV; returns new index (count-1).
    int Append(float x, float y, float z);

    // FUN_004fcb40 — ensure m_IndexCapacity >= IndexCount + Needed (growth Growth*3).
    void EnsureIndices(int needed);

    // FUN_004fc9a0 — push one triangle (3 indices); grows as needed.
    void PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2);

    // FUN_004fca50 — push quad as two triangles (I0,I1,I2) + (I0,I2,I3).
    void PushQuad(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);

    // FUN_004fc950 — colour bytes = low byte of ftol(component * 255.0), alpha 0xff.
    void SetColor(float r, float g, float b);
};

static_assert(sizeof(EffectVertexBatch) == 0x3C, "batch object 0x3C");

// The texture panels' batch is destroyed with Destroy, which touches only these three members.
struct EffectVertexBatch::LayoutCheck
{
    static_assert(offsetof(EffectVertexBatch, m_Vertices) == 0x04, "Destroy frees +0x04");
    static_assert(offsetof(EffectVertexBatch, m_Indices) == 0x10, "Destroy frees +0x10");
    static_assert(offsetof(EffectVertexBatch, m_Pipeline) == 0x18, "Destroy releases +0x18");
};

// DAT_00674c7c — Effect.cpp frame batch for beams / cross-billboards.
extern EffectVertexBatch g_EffectVertexBatch;

// DAT_00674c78 — once-flag for atexit dtor LAB_004f93f0.
extern unsigned char g_EffectVertexBatchDtorOnce;

// DAT_00674f50 — lazy CI3DMathEngine* cache for Effect/Beam TransformXform (+0x28).
struct CI3DMathEngine;
extern CI3DMathEngine* g_EffectMathEngine;
