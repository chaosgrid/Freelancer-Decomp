// A growable XYZ|DIFFUSE|TEX1 (FVF 0x142, stride 0x18) vertex batch with 16-bit indices, used by
// the beam, particle and tunnel effects.
//
// Distinct from ScreenQuadState (the FlashLight/HUD path) and from OpenGL.h (the fixed 0x3000
// OpenGL emulator). Do not merge. The effect batch itself is a static of Effect.cpp.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include <stddef.h>

struct IRenderPipeline;
struct ICamera;

// One CPU vertex, stride 0x18, FVF XYZ|DIFFUSE|TEX1.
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

// A vertex and index batch. Effect.cpp uses the global g_EffectVertexBatch.
struct EffectVertexBatch
{
private:
    unsigned m_Type;                // +0x00  StaticInit writes 1
    EffectVertex* m_Vertices;      // +0x04
    int m_VertCount;                // +0x08
    unsigned m_Fvf;                 // +0x0C  XYZ|DIFFUSE|TEX1
    unsigned short* m_Indices;      // +0x10
    int m_IndexCount;               // +0x14
    IRenderPipeline* m_Pipeline;  // +0x18  (AddRef'd during flush)
    int m_Growth;                   // +0x1C  0x80
    unsigned m_VertCapacity;        // +0x20
    unsigned m_IndexCapacity;       // +0x24
    unsigned char m_CloseLoop;     // +0x28  the flush repeats vertex 0 at the end
    unsigned char m_StripMode;     // +0x29
    unsigned m_StripCounter;        // +0x2C
    unsigned char m_ColorR;         // +0x30  (written to vertex r)
    unsigned char m_ColorG;         // +0x31  (vertex g)
    unsigned char m_ColorB;         // +0x32  (vertex b)
    unsigned char m_ColorA;         // +0x33
    float m_U;                      // +0x34
    float m_V;                      // +0x38

    struct LayoutCheck;

    // The index-buffer growth body of EnsureIndices, which the reset and push paths repeat
    // inline. The allocation uses std::nothrow, and a null leaves the batch as it is. The old
    // buffer is freed even when null.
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

    // Set-up and exit-time release of g_EffectVertexBatch.
    static void StaticInit();
    static void StaticShutdown();

    // The texture-stage and render-state tables, the code_beam texture, the camera's view as
    // the modelview, DrawIndexedPrimitiveUp of g_EffectVertexBatch, restore.
    static void Flush(ICamera* cam);

    // The batch's destructor: release m_Pipeline and free both buffers. Callers: the texture
    // panels' exit cleanup (PanelVertexBatcher in TexturePanels.cpp, whose m_Vertices,
    // m_Indices and m_Pipeline are asserted to line up; g_PanelBatcherAtExit calls this on it)
    // and the chat background draw's unwinding (FChatBgBatch's destructor in
    // ChatTextInputDisplay.cpp). The effect batch's own StaticShutdown repeats the same body.
    void Destroy();

    // Grow m_Vertices when m_VertCapacity <= m_VertCount (step m_Growth, stride 0x18).
    void GrowVertices();

    // Zero m_VertCount/m_IndexCount/strip state; ensure index capacity >= 1.
    void Reset();

    // Append one vertex from current Color/UV; returns new index (count-1).
    int Append(float x, float y, float z);

    // Ensure m_IndexCapacity >= m_IndexCount + needed (growth m_Growth*3).
    void EnsureIndices(int needed);

    // Push one triangle (3 indices); grows as needed.
    void PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2);

    // Push quad as two triangles (i0,i1,i2) + (i0,i2,i3).
    void PushQuad(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);

    // Colour bytes = low byte of the truncated component * 255.0, alpha 0xff.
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

// The Effect.cpp frame batch for beams and cross-billboards.
extern EffectVertexBatch g_EffectVertexBatch;

// Once-flag for the exit-time release (StaticShutdown).
extern unsigned char g_EffectVertexBatchDtorOnce;

// Lazy CI3DMathEngine* cache for the effect and beam TransformXform calls.
struct CI3DMathEngine;
extern CI3DMathEngine* g_EffectMathEngine;
