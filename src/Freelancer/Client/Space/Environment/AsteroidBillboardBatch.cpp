// The asteroid-field billboards: the rock sprites a field draws beyond its real asteroid cubes,
// and the immediate-mode vertex batch they go through.
//
// The classes are declared in AsteroidBillboardBatch.h.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "AsteroidBillboardBatch.h"
#include "Port/BitCast.h"

#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Common/Graphics/PartCache.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Common/Graphics/ShapeDB.h"

#include "DALib/DALib.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include <math.h>
#include <string.h>
#include "Common/ColorRGB.h"
#include "CliAsteroidInternal.h"

namespace
{
    char const g_SpaceTerrainRenderCompCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp";

    // DAT_006140a8 / DAT_006140ac (.data, never written): the length of the side offset added
    // to Forward, and the wrap term of the light weight.
    float const LIGHT_SIDE_OFFSET = 1.0f;
    float const LIGHT_WRAP = 0.5f;

    // {state, value} tables, zero-terminated (FUN_0054f800 and its inlined copies), values read
    // out of the retail .rdata.
    // DAT_005e09f0 -- texture stage 0.
    unsigned const g_Stage0States[] = {D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                      D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                      D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE,
                                      0, 0};
    // DAT_005e0a28 -- texture stage 1.
    unsigned const g_Stage1States[] = {D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                      D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                      D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT,
                                      0, 0};
    // DAT_005e09c8.
    unsigned const g_RenderStatesMaterial[] = {D3DRS_COLORVERTEX, 1, D3DRS_DIFFUSEMATERIALSOURCE,
                                              D3DMCS_COLOR1, 0, 0};
    // DAT_005e0978.
    unsigned const g_RenderStatesOpaque[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                            D3DRS_ALPHABLENDENABLE, 0, 0, 0};
    // DAT_005e0998.
    unsigned const g_RenderStatesBlend[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                           D3DRS_ALPHABLENDENABLE, 1, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA,
                                           D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    // DAT_005e09e0.
    unsigned const g_RenderStatesMaterialOff[] = {D3DRS_COLORVERTEX, 0, 0, 0};
    // DAT_005e0958.
    unsigned const g_RenderStatesRestore[] = {D3DRS_LIGHTING, 1, D3DRS_SPECULARENABLE, 0,
                                             D3DRS_ALPHABLENDENABLE, 0, 0, 0};

    // The SetTextureStageState walk FUN_0054e900 inlines (stage 0 and stage 1).
    void ApplyTextureStageStates(IRenderPipeline* pipeline, int stage, unsigned const* table)
    {
        unsigned const* entry = table;
        while (entry[0] != 0)
        {
            pipeline->SetTextureStageState(stage, (int)entry[0],
                                           (int)entry[1]);
            entry += 2;
        }
    }

    // FUN_00411350: Out = -In.
    void Negate3(Vector* out, float const* in)
    {
        out->x = -in[0];
        out->y = -in[1];
        out->z = -in[2];
    }

    // FUN_00411d60: three products, each stored as a float.
    void Scale3(float* out, float const* v, float scalar)
    {
        float const z = scalar * v[2];
        float const y = scalar * v[1];
        float const x = scalar * v[0];
        out[0] = x;
        out[1] = y;
        out[2] = z;
    }

    // FUN_00423b30: Out = A + B.
    void Add3(Vector* out, float const* a, Vector const* b)
    {
        float const z = a[2] + b->z;
        float const y = a[1] + b->y;
        float const x = a[0] + b->x;
        out->x = x;
        out->y = y;
        out->z = z;
    }

    // The colour sum the original computes with Vector::operator+= (FUN_004d7270) on colours
    // it holds as Vectors; the port holds them as float[3] / ColorRGB.
    void AddInPlace3(float* color, float const* other)
    {
        color[0] = other[0] + color[0];
        color[1] = other[1] + color[1];
        color[2] = other[2] + color[2];
    }

    // FUN_0041a390: (x*x + y*y) + z*z, the reciprocal length kept unrounded, each product
    // stored as a float.
    void Normalise3(Vector* v)
    {
        double const len = sqrt(((double)v->x * v->x +
                                 (double)v->y * v->y) +
                                (double)v->z * v->z);
        double const inv = 1.0 / len;
        v->x = (float)(inv * v->x);
        v->y = (float)(inv * v->y);
        v->z = (float)(inv * v->z);
    }

    // FUN_004cbf40: (a.z*b.z + a.y*b.y) + a.x*b.x, returned unrounded.
    double Dot3(Vector const* a, float const* b)
    {
        double const sum = (double)a->z * b[2] + (double)a->y * b[1];
        return sum + (double)a->x * b[0];
    }

    // The reciprocal square root FUN_0054e900 inlines twice: magic 0x5f3759df minus the bits
    // shifted right (arithmetic), one Newton step y * (1.5 - y*y*LenSq*0.5) (DAT_005ca220 = 1.5,
    // DAT_005c75e0 = 0.5). The first site rounds the result to float before using it, the
    // second multiplies with the unrounded value -- hence the double, and a name distinct from
    // CmnMisc.h's FastInvSqrt, which rounds its result to float.
    double BillboardInvSqrt(float lenSq)
    {
        int bits = BitCast<int>(lenSq);
        int const guess = 0x5f3759df - (bits >> 1);
        float y = BitCast<float>(guess);
        double const step = 1.5 - static_cast<double>(y) * y * lenSq * 0.5;
        return step * y;
    }

    // FUN_0054e130's ambient/light weight: 0 below -Wrap, otherwise
    // (Dot + Wrap) / (Wrap + 1.0), stored as a float.
    float LightWeight(double dot)
    {
        if (dot < -(double)LIGHT_WRAP)
            return 0.0f;
        return (float)((dot + LIGHT_WRAP) / ((double)LIGHT_WRAP + 1.0f));
    }

    // One of FUN_0054e130's five directions: normalise(Forward + Side * LIGHT_SIDE_OFFSET), its
    // weight against the light direction, then Out += Ambient and Out += Weight * Color.
    void AccumulateDirection(float* out, float const* forward, float const* side,
                             float const* lightDir, float const* ambient, float const* color)
    {
        Vector offset;
        Scale3(&offset.x, side, LIGHT_SIDE_OFFSET);
        Vector dir;
        Add3(&dir, forward, &offset);
        Normalise3(&dir);
        float const weight = LightWeight(Dot3(&dir, lightDir));
        AddInPlace3(out, ambient);
        ColorRGB lit;
        Scale3(&lit.r, color, weight);
        AddInPlace3(out, &lit.r);
    }

    // FUN_00521fa0's body, which FUN_0054e130 inlines on four outputs: 1.0 when not below 1.0
    // (NaN included). The fifth goes through FUN_00521fa0 itself (CliAsteroidClampColorToOne).
    void ClampToOne3(float* v)
    {
        if (!(v[0] < 1.0f))
            v[0] = 1.0f;
        if (!(v[1] < 1.0f))
            v[1] = 1.0f;
        if (!(v[2] < 1.0f))
            v[2] = 1.0f;
    }

    // Colour pack of FUN_0054f9f0: ftol of each component * 255 (DAT_005c75d8), alpha shifted
    // up unmasked, the others masked.
    int Ftol255(float value)
    {
        // The product is truncated unrounded.
        return (int)((double)value * 255.0);
    }

    unsigned PackColor(float alpha, float const* rgb)
    {
        unsigned packed = (unsigned)Ftol255(alpha);
        packed = (packed << 8) | ((unsigned)Ftol255(rgb[0]) & 0xff);
        packed = (packed << 8) | ((unsigned)Ftol255(rgb[1]) & 0xff);
        packed = (packed << 8) | ((unsigned)Ftol255(rgb[2]) & 0xff);
        return packed;
    }

    // Position / normal / colour sizes FUN_0054f830 derives from an FVF.
    int FvfPositionBytes(unsigned fvf)
    {
        if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
            return 0x1c;
        if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
            return 0x10;
        if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
            return 0xc;
        return 0;
    }

    int FvfNormalBytes(unsigned fvf)
    {
        return (fvf & D3DFVF_NORMAL) != 0 ? 0xc : 0;
    }

    int FvfColorBytes(unsigned fvf)
    {
        int bytes = (fvf & D3DFVF_DIFFUSE) != 0 ? 4 : 0;
        if ((fvf & D3DFVF_SPECULAR) != 0)
            bytes += 4;
        return bytes;
    }

    // The "closing vertex" FUN_0054e900 inlines in both passes: with flag bit 1, the saved
    // first vertex written once more.
    void BatchCloseLoop(AsteroidBillboardBatch& batch)
    {
        if ((batch.m_Flags & BILLBOARD_FLAG_CLOSE_LOOP) == 0)
            return;
        float* const pos = reinterpret_cast<float*>(batch.m_PosCursor.m_Ptr);
        pos[0] = batch.m_Saved[0].pos.x;
        pos[1] = batch.m_Saved[0].pos.y;
        pos[2] = batch.m_Saved[0].pos.z;
        batch.m_PosCursor.Advance(0);
        *reinterpret_cast<unsigned*>(batch.m_ColorCursor.m_Ptr) = batch.m_Saved[0].color;
        batch.m_ColorCursor.Advance(0);
        float* const uv = reinterpret_cast<float*>(batch.m_UVCursor.m_Ptr);
        uv[0] = batch.m_Saved[0].u;
        uv[1] = batch.m_Saved[0].v;
        batch.m_UVCursor.Advance(0);
        ++batch.m_Count;
    }

    // The batch begin FUN_0054e900 inlines in both passes: flag bits 1 and 2 cleared, bit 0
    // set from bit 1 (the compiler's bitfield copy), the triangle-list primitive.
    void BatchBeginTriangles(AsteroidBillboardBatch& batch)
    {
        unsigned char flags = (unsigned char)(batch.m_Flags & ~(BILLBOARD_FLAG_CLOSE_LOOP | BILLBOARD_FLAG_QUADS));
        unsigned char const bit0 = (unsigned char)(((flags >> 1) ^ flags) & 1);
        flags = (unsigned char)(flags ^ bit0);
        batch.m_Prim = D3DPT_TRIANGLELIST;
        batch.m_Flags = flags;
    }

    // The batch draw FUN_0054e900 inlines in both passes: unlock, then with vertices written
    // the closing vertex and DrawPrimitiveVb.
    void BatchFlush(AsteroidBillboardBatch& batch)
    {
        batch.m_VBMgr->UnlockVertexMemory(&batch.m_Lock);
        if (batch.m_Count == 0)
            return;
        BatchCloseLoop(batch);
        batch.m_Pipeline->DrawPrimitiveVB(batch.m_Prim, batch.m_Lock.listing.vertexBuffer,
                                        (unsigned int)batch.m_Lock.listing.baseVertex,
                                        (unsigned int)batch.m_Count, nullptr);
    }

    // FUN_0054e900's two corner jump tables (0x0054f7e0 / 0x0054f7f0): Index 0..3 direct,
    // 4..7 minus 4, anything else case 0.
    float const* PickCorner(int index, float const* corner0, float const* corner1,
                            float const* corner2, float const* corner3)
    {
        if (index > 3)
        {
            index -= 4;
            if ((unsigned)index > 3)
                index = 0;
        }
        switch (index)
        {
        case 1:
            return corner1;
        case 2:
            return corner2;
        case 3:
            return corner3;
        default:
            return corner0;
        }
    }
}

// ------------------------------------------------------------------ BillboardVertexCursor

BillboardVertexCursor::BillboardVertexCursor(int inStride)
    : m_Ptr(nullptr)
    , m_Stride(inStride)
{
}

BillboardVertexCursor::~BillboardVertexCursor()
{
    m_Ptr = nullptr;
    m_Stride = 0;
}

void BillboardVertexCursor::Advance(int /*Unused*/)
{
    m_Ptr += m_Stride;
}

// ------------------------------------------------------------------ AsteroidBillboardBatch

static_assert(sizeof(BillboardVertexCursor) == 8, "cursor is {ptr, stride}");
static_assert(sizeof(AsteroidBillboardBatch) == 0x84, "DAT_006797d0 object is 0x84 bytes");
static_assert(offsetof(AsteroidBillboardBatch, m_Lock) == 0x14, "batch lock out +0x14");
static_assert(offsetof(AsteroidBillboardBatch, m_Saved) == 0x28, "batch saved vertices +0x28");
static_assert(offsetof(AsteroidBillboardBatch, m_Flags) == 0x58, "batch flags +0x58");
static_assert(offsetof(AsteroidBillboardBatch, m_Color) == 0x68, "batch colour +0x68");
static_assert(offsetof(AsteroidBillboardBatch, m_PosCursor) == 0x6c, "batch cursors +0x6c");

// LAB_0054dad0: FUN_0054daf0(0x142), atexit(LAB_0054db50).
AsteroidBillboardBatch g_AsteroidBillboardBatch(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);

AsteroidBillboardBatch::AsteroidBillboardBatch(unsigned inFvf)
    : m_Prim(D3DPT_FORCE_DWORD)
    , m_Count(0)
    , m_Fvf(inFvf)
    , m_Pipeline(nullptr)
    , m_VBMgr(nullptr)
    , m_LockedCount(0)
    , m_Flags(0)
    , m_QuadCounter(0)
    , m_U(0.0f)
    , m_V(0.0f)
    , m_Color(0xffffffff)
    , m_PosCursor(0xc)
    , m_ColorCursor(4)
    , m_UVCursor(8)
{
    // Retail does not write Lock and Saved; the static object starts zeroed.
    memset(&m_Lock, 0, sizeof(m_Lock));
    memset(m_Saved, 0, sizeof(m_Saved));
}

AsteroidBillboardBatch::~AsteroidBillboardBatch()
{
    // Called through the LAB_0054db50 once-guard DAT_006797c8.
    if (m_Pipeline != nullptr)
    {
        m_Pipeline->Release();
        m_Pipeline = nullptr;
    }
    if (m_VBMgr != nullptr)
    {
        m_VBMgr->Release();
        m_VBMgr = nullptr;
    }
}

void AsteroidBillboardBatch::SetInterfaces(IRenderPipeline* inPipeline,
                                            IVertexBufferManager* inVBMgr)
{
    if (m_Pipeline != nullptr)
    {
        m_Pipeline->Release();
        m_Pipeline = nullptr;
    }
    if (m_VBMgr != nullptr)
    {
        m_VBMgr->Release();
        m_VBMgr = nullptr;
    }
    if (inPipeline != nullptr)
    {
        m_Pipeline = inPipeline;
        inPipeline->AddRef();
    }
    if (inVBMgr != nullptr)
    {
        m_VBMgr = inVBMgr;
        inVBMgr->AddRef();
    }
}

void AsteroidBillboardBatch::Reset()
{
    m_LockedCount = 0;
    m_Count = 0;
    m_QuadCounter = 0;
    m_Flags = (unsigned char)(m_Flags & ~(BILLBOARD_FLAG_SAVE_FIRST | BILLBOARD_FLAG_CLOSE_LOOP | BILLBOARD_FLAG_QUADS));
    m_Color = 0xffffffff;
    m_V = 0.0f;
    m_U = 0.0f;
    m_Prim = D3DPT_FORCE_DWORD;
}

void AsteroidBillboardBatch::BindCursors(unsigned char* base, unsigned inFvf)
{
    unsigned const ownFvf = (unsigned)m_Lock.listing.fvf;
    int const vertexStride = FvfTexcoordBlockBytes(ownFvf) + FvfColorBytes(ownFvf) +
                             FvfNormalBytes(ownFvf) + FvfPositionBytes(ownFvf);

    m_PosCursor.m_Ptr = base;
    m_PosCursor.m_Stride = vertexStride;

    m_ColorCursor.m_Ptr = base + FvfNormalBytes(inFvf) + FvfPositionBytes(inFvf);
    m_ColorCursor.m_Stride = vertexStride;

    m_UVCursor.m_Ptr =
        base + FvfColorBytes(inFvf) + FvfNormalBytes(inFvf) + FvfPositionBytes(inFvf);
    m_UVCursor.m_Stride = vertexStride;
}

void AsteroidBillboardBatch::Vertex(float x, float y, float z)
{
    ++m_Count;
    float* const pos = reinterpret_cast<float*>(m_PosCursor.m_Ptr);
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    m_PosCursor.m_Ptr += m_PosCursor.m_Stride;
    *reinterpret_cast<unsigned*>(m_ColorCursor.m_Ptr) = m_Color;
    m_ColorCursor.m_Ptr += m_ColorCursor.m_Stride;
    float* const uv = reinterpret_cast<float*>(m_UVCursor.m_Ptr);
    uv[0] = m_U;
    uv[1] = m_V;
    m_UVCursor.m_Ptr += m_UVCursor.m_Stride;

    // Bit 0: keep this vertex as the loop's first.
    if ((m_Flags & BILLBOARD_FLAG_SAVE_FIRST) != 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~BILLBOARD_FLAG_SAVE_FIRST);
        m_Saved[0].color = m_Color;
        m_Saved[0].u = m_U;
        m_Saved[0].v = m_V;
        m_Saved[0].pos.x = x;
        m_Saved[0].pos.y = y;
        m_Saved[0].pos.z = z;
    }

    // Bit 2: quads. Vertices 0 and 2 of each four are saved; after the fourth
    // both are written again, turning the quad into two triangles.
    if ((m_Flags & BILLBOARD_FLAG_QUADS) == 0)
        return;
    if ((m_QuadCounter & 1) == 0)
    {
        BillboardSavedVertex& slot = m_Saved[m_QuadCounter >> 1];
        slot.color = m_Color;
        slot.u = m_U;
        slot.v = m_V;
        slot.pos.x = x;
        slot.pos.y = y;
        slot.pos.z = z;
    }
    ++m_QuadCounter;
    if (m_QuadCounter < 4)
        return;
    m_QuadCounter = 0;
    int index = 0;
    for (index = 0; index < 2; ++index)
    {
        float* const outPos = reinterpret_cast<float*>(m_PosCursor.m_Ptr);
        outPos[0] = m_Saved[index].pos.x;
        outPos[1] = m_Saved[index].pos.y;
        outPos[2] = m_Saved[index].pos.z;
        m_PosCursor.m_Ptr += m_PosCursor.m_Stride;
        *reinterpret_cast<unsigned*>(m_ColorCursor.m_Ptr) = m_Saved[index].color;
        m_ColorCursor.m_Ptr += m_ColorCursor.m_Stride;
        float* const outUV = reinterpret_cast<float*>(m_UVCursor.m_Ptr);
        outUV[0] = m_Saved[index].u;
        outUV[1] = m_Saved[index].v;
        m_UVCursor.m_Ptr += m_UVCursor.m_Stride;
    }
    m_Count += 2;
}

// ------------------------------------------------------------------ free functions

void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table)
{
    unsigned const* entry = table;
    while (entry[0] != 0)
    {
        pipeline->SetRenderState((D3DRENDERSTATETYPE)entry[0], (int)entry[1]);
        entry += 2;
    }
}

void AsteroidBillboardBlock::ComputeLighting(Vector const* pos, Vector const* forward,
                                              float const* up, Vector const* right, float* outCenter,
                                              float* outCorner0, float* outCorner1,
                                              float* outCorner2, float* outCorner3)
{
    CEngineLight* slots[16];
    int const lightCount = SpaceCollectNearbyLights(slots, 0x10, &pos->x, 100.0f, 0);

    // D3DRS_AMBIENT bytes as floats into OutCorner0.
    unsigned char ambient[3];
    EngineLightGetAmbientRGBBytes(ambient);
    outCorner0[0] = static_cast<float>(ambient[0]);
    outCorner0[1] = static_cast<float>(ambient[1]);
    outCorner0[2] = static_cast<float>(ambient[2]);

    // ambient_intensity * 1/255 (DAT_005c7f68).
    float const ambientScale = m_AmbientIntensity * 0.003921568859368563f;
    outCorner0[0] = ambientScale * outCorner0[0];
    outCorner0[1] = ambientScale * outCorner0[1];
    outCorner0[2] = ambientScale * outCorner0[2];

    // Times the tinted ambient (+0x58), then times color_shift (+0x64), each through a
    // temporary (FUN_00422b80).
    float const ax = outCorner0[0] * m_TintedAmbient0;
    float const ay = outCorner0[1] * m_TintedAmbient1;
    float const az = outCorner0[2] * m_TintedAmbient2;
    outCorner0[0] = ax;
    outCorner0[1] = ay;
    outCorner0[2] = az;
    float const sx = outCorner0[0] * m_ColorShift0;
    float const sy = outCorner0[1] * m_ColorShift1;
    float const sz = outCorner0[2] * m_ColorShift2;
    outCorner0[0] = sx;
    outCorner0[1] = sy;
    outCorner0[2] = sz;

    int axis = 0;
    for (axis = 0; axis < 3; ++axis)
    {
        outCorner3[axis] = outCorner0[axis];
        outCorner2[axis] = outCorner0[axis];
        outCorner1[axis] = outCorner0[axis];
        outCenter[axis] = outCorner0[axis];
    }

    // Deviation: retail's direction and colour locals are not initialised, so a light that
    // CEngineLight::Sample rejects (not enabled) leaves the previous light's values -- or stack
    // garbage for the first one -- in them. They start at zero here.
    Vector lightDir = {0.0f, 0.0f, 0.0f};
    ColorRGB lightColor = {0.0f, 0.0f, 0.0f};
    float const zero[3] = {0.0f, 0.0f, 0.0f};
    int lit = 0;
    int slotIndex = 0;
    for (slotIndex = 0; slotIndex < lightCount; ++slotIndex)
    {
        if (lit >= m_MaxLights)
            break;
        CEngineLight* const light = slots[slotIndex];
        // Only directional lights (+0xb0 == 3).
        if (light->m_Type != LIGHT_DIRECTIONAL)
            continue;

        ColorRGB lightAmbient = {0.0f, 0.0f, 0.0f};
        light->Sample(&pos->x, &lightDir.x, &lightAmbient.r, &lightColor.r);

        // The colour times the tinted diffuse (+0x4c).
        float const cx = lightColor.r * m_TintedDiffuse0;
        float const cy = lightColor.g * m_TintedDiffuse1;
        float const cz = lightColor.b * m_TintedDiffuse2;
        lightColor.r = cx;
        lightColor.g = cy;
        lightColor.b = cz;

        AccumulateDirection(outCorner0, &forward->x, &right->x, &lightDir.x, &lightAmbient.r, &lightColor.r);
        Vector negRight;
        Negate3(&negRight, &right->x);
        AccumulateDirection(outCorner1, &forward->x, &negRight.x, &lightDir.x, &lightAmbient.r, &lightColor.r);
        AccumulateDirection(outCorner2, &forward->x, up, &lightDir.x, &lightAmbient.r, &lightColor.r);
        Vector negUp;
        Negate3(&negUp, up);
        AccumulateDirection(outCorner3, &forward->x, &negUp.x, &lightDir.x, &lightAmbient.r, &lightColor.r);
        // Forward + 0 -> the centre (retail writes the last add inline).
        AccumulateDirection(outCenter, &forward->x, zero, &lightDir.x, &lightAmbient.r, &lightColor.r);

        ++lit;
    }

    ClampToOne3(outCorner0);
    ClampToOne3(outCorner1);
    ClampToOne3(outCorner2);
    ClampToOne3(outCorner3);
    CliAsteroidClampColorToOne(outCenter);
}

void AsteroidBillboardBlock::EmitRock(AsteroidBillboardRock* rock, Vector const* right, float const* up,
                                       ColorRGB const* cornerColor, float const* centerColor)
{
    float const size = rock->halfSize + rock->halfSize;
    Vector rightScaled;
    rightScaled.x = right->x * size;
    rightScaled.y = right->y * size;
    rightScaled.z = right->z * size;
    Vector upScaled;
    upScaled.x = up[0] * size;
    upScaled.y = up[1] * size;
    upScaled.z = up[2] * size;

    AsteroidBillboardBatch& batch = g_AsteroidBillboardBatch;

    batch.m_Color = PackColor(rock->alpha, &cornerColor->r);

    // The base UV pair from FlipU + 2 * FlipV.
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    int const corner = (int)rock->flipU + (int)rock->flipV * 2;
    if (corner == 0)
    {
        v0 = 0.0f;
        u1 = 1.0f;
        u0 = 0.0f;
        v1 = 0.0f;
    }
    else if (corner == 1)
    {
        u0 = 1.0f;
        v0 = 0.0f;
        u1 = 1.0f;
        v1 = 1.0f;
    }
    else
    {
        // Anything other than 0..2 shares corner 0's U0 / V1 tail.
        u1 = 0.0f;
        v0 = 1.0f;
        if (corner == 2)
        {
            u0 = 1.0f;
            v1 = 1.0f;
        }
        else
        {
            u0 = 0.0f;
            v1 = 0.0f;
        }
    }

    // A spans the base, B reaches the apex.
    Vector a;
    Vector b;
    if (rock->swapAxes != 0)
    {
        a.x = rightScaled.x;
        a.y = rightScaled.y;
        a.z = rightScaled.z;
        b.x = upScaled.x;
        b.y = upScaled.y;
        b.z = upScaled.z;
    }
    else
    {
        a.x = upScaled.x;
        a.y = upScaled.y;
        a.z = upScaled.z;
        b.x = rightScaled.x;
        b.y = rightScaled.y;
        b.z = rightScaled.z;
    }
    // B times -1.0 (DAT_005c7500).
    if (rock->negateApex != 0)
    {
        b.x = b.x * -1.0f;
        b.y = b.y * -1.0f;
        b.z = b.z * -1.0f;
    }

    float const baseLow[3] = {rock->pos.x - a.x, rock->pos.y - a.y, rock->pos.z - a.z};
    float const baseHigh[3] = {a.x + rock->pos.x, a.y + rock->pos.y, a.z + rock->pos.z};
    float const apex[3] = {b.x + rock->pos.x, b.y + rock->pos.y, b.z + rock->pos.z};

    batch.m_U = u0;
    batch.m_V = v0;
    batch.Vertex(baseLow[0], baseLow[1], baseLow[2]);
    batch.m_U = u1;
    batch.m_V = v1;
    batch.Vertex(baseHigh[0], baseHigh[1], baseHigh[2]);

    // The apex in the centre colour.
    batch.m_Color = PackColor(rock->alpha, centerColor);
    batch.m_U = 0.5f;
    batch.m_V = 0.5f;
    batch.Vertex(apex[0], apex[1], apex[2]);
}

void AsteroidBillboardBlock::Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl,
                                   int excludeType)
{
    ICamera* const cam = AsCamera(camera);

    const Vector* const camPosSource = cam->GetPosition();
    Vector camPos = {camPosSource->x, camPosSource->y, camPosSource->z};

    // Forward = -(orientation column 2).
    const Matrix* const orient = cam->GetOrientation();
    Vector forward;
    forward.x = -orient->e[0][2];
    forward.y = -orient->e[1][2];
    forward.z = -orient->e[2][2];

    // The centre of the rock sphere, m_SphereAhead ahead of the camera.
    Vector farCenter;
    farCenter.x = static_cast<float>(static_cast<double>(forward.x) * m_SphereAhead + camPos.x);
    farCenter.y = static_cast<float>(static_cast<double>(forward.y) * m_SphereAhead + camPos.y);
    farCenter.z = static_cast<float>(static_cast<double>(forward.z) * m_SphereAhead + camPos.z);

    // Right = normalise(Forward x Up).
    float* const up = this->m_Up;
    double const crossX =
        static_cast<double>(forward.y) * up[2] - static_cast<double>(forward.z) * up[1];
    double const crossY =
        static_cast<double>(forward.z) * up[0] - static_cast<double>(forward.x) * up[2];
    float const crossZ = static_cast<float>(static_cast<double>(forward.x) * up[1] -
                                            static_cast<double>(forward.y) * up[0]);
    float const rightLenSq = static_cast<float>(
        (crossX * crossX + static_cast<double>(crossZ) * crossZ) + crossY * crossY);
    float const rightInv = static_cast<float>(BillboardInvSqrt(rightLenSq));
    Vector right;
    right.x = static_cast<float>(crossX * rightInv);
    right.y = static_cast<float>(crossY * rightInv);
    right.z = crossZ * rightInv;

    // Up = normalise(Right x Forward), written back into the block.
    up[0] = static_cast<float>(static_cast<double>(right.y) * forward.z -
                               static_cast<double>(right.z) * forward.y);
    up[1] = static_cast<float>(static_cast<double>(right.z) * forward.x -
                               static_cast<double>(forward.z) * right.x);
    up[2] = static_cast<float>(static_cast<double>(forward.y) * right.x -
                               static_cast<double>(right.y) * forward.x);
    float const upLenSq = static_cast<float>(
        (static_cast<double>(up[0]) * up[0] + static_cast<double>(up[1]) * up[1]) +
        static_cast<double>(up[2]) * up[2]);
    double const upInv = BillboardInvSqrt(upLenSq);
    up[0] = static_cast<float>(upInv * up[0]);
    up[1] = static_cast<float>(upInv * up[1]);
    up[2] = static_cast<float>(upInv * up[2]);

    // The five colours: lit, or the plain tinted diffuse (+0x4c).
    float centerColor[3];
    float corner0[3];
    float corner1[3];
    float corner2[3];
    float corner3[3];
    if (GetGameOption(GAME_OPT_LIGHTING) != 0)
    {
        ComputeLighting(&camPos, &forward, this->m_Up, &right, centerColor, corner0,
                        corner1, corner2, corner3);
    }
    else
    {
        float const diffuse[3] = {m_TintedDiffuse0, m_TintedDiffuse1, m_TintedDiffuse2};
        int axis = 0;
        for (axis = 0; axis < 3; ++axis)
        {
            corner3[axis] = diffuse[axis];
            corner2[axis] = diffuse[axis];
            corner1[axis] = diffuse[axis];
            corner0[axis] = diffuse[axis];
            centerColor[axis] = diffuse[axis];
        }
    }

    // No shape: nothing drawn and no state touched.
    if (m_Shape == nullptr)
        return;

    // All doubles. The camera byte +0xbc re-scatters every rock.
    double const radiusSq = static_cast<double>(m_SphereRadius) * m_SphereRadius;
    unsigned char const scatterAll = camera->m_Cut;
    double const fadeSq = static_cast<double>(m_SphereFadeWidth) * m_SphereFadeWidth;
    double const invFadeSq = 1.0 / fadeSq;
    double const innerSq = radiusSq - fadeSq;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetModelview(cam->GetViewTransform());
    // CULLMODE none, ALPHAREF saved and set to 0x80.
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    int oldAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &oldAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, 0x80);
    // The shape's frame-0 texture on stage 0, TEXCOORDINDEX 0.
    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyTextureStageStates(pipe, 0, g_Stage0States);
    ApplyTextureStageStates(pipe, 1, g_Stage1States);
    BillboardApplyRenderStates(pipe, g_RenderStatesMaterial);
    BillboardApplyRenderStates(pipe, g_RenderStatesOpaque);

    // Retail inlines SetInterfaces and Reset here; three vertices per rock.
    AsteroidBillboardBatch& batch = g_AsteroidBillboardBatch;
    batch.SetInterfaces(DALib::g_Pipeline, DALib::g_VertexBuffer);

    int deferred = 0;
    int const vertexTotal = m_RockCount * 3;
    batch.Reset();
    if (vertexTotal != 0)
    {
        BatchBeginTriangles(batch);
        bool const locked = batch.m_VBMgr->LockVertexMemory(
                                 batch.m_Fvf, (unsigned int)vertexTotal, &batch.m_Lock) == 0;
        if (locked)
        {
            batch.m_LockedCount = vertexTotal;
            batch.BindCursors((unsigned char*)batch.m_Lock.vertices,
                              (unsigned)batch.m_Lock.listing.fvf);

            // Place, fade and draw the opaque rocks.
            int rockIndex = 0;
            for (rockIndex = 0; rockIndex < m_RockCount; ++rockIndex)
            {
                AsteroidBillboardRock* const rock = &m_Rocks[rockIndex];
                Vector const& rockPos = rock->pos;
                double distSq = 0.0;

                if (scatterAll != 0)
                {
                    // Anywhere inside the sphere.
                    Vector const offset = RandomInsideSphere(m_SphereRadius);
                    rock->pos.x = static_cast<float>(static_cast<double>(farCenter.x) + offset.x);
                    rock->pos.y = static_cast<float>(static_cast<double>(farCenter.y) + offset.y);
                    rock->pos.z = static_cast<float>(static_cast<double>(farCenter.z) + offset.z);

                    // Outside the zone (immersion exactly 0) -> hidden.
                    if (m_ZoneRef != nullptr && m_ZoneRef->GetImmersion(rockPos) == 0.0f)
                    {
                        rock->visible = 0;
                        continue;
                    }
                    rock->visible = 1;
                    if (excl != nullptr)
                    {
                        float exclusionDepth = -1.0f;
                        if (excl->IsExcluded(rockPos,
                                              (Exclusion::ExcludeObjectType)excludeType,
                                              &exclusionDepth))
                        {
                            rock->visible = 0;
                            continue;
                        }
                        if (exclusionDepth > 0.0f)
                        {
                            if (rock->phase > exclusionDepth)
                                rock->visible = 0;
                        }
                        else
                        {
                            if (rock->phase > m_DensityScale)
                                rock->visible = 0;
                        }
                    }

                    double const dx = static_cast<double>(rock->pos.x) - farCenter.x;
                    double const dy = static_cast<double>(rock->pos.y) - farCenter.y;
                    double const dz = static_cast<double>(rock->pos.z) - farCenter.z;
                    distSq = (dx * dx + dz * dz) + dy * dy;
                }
                else
                {
                    // Within RadiusSq + 10 (DAT_005c9ce8) the rock stays.
                    double const dx = static_cast<double>(rock->pos.x) - farCenter.x;
                    double const dy = static_cast<double>(rock->pos.y) - farCenter.y;
                    double const dz = static_cast<double>(rock->pos.z) - farCenter.z;
                    distSq = (dx * dx + dz * dz) + dy * dy;
                    if (distSq > radiusSq + 10.0)
                    {
                        // Respawned on the sphere's surface, invisible (alpha 0) for this frame.
                        rock->visible = 1;
                        Vector const dir = RandomOnUnitSphere();
                        float const radius = m_SphereRadius;
                        float const offsetZ = static_cast<float>(static_cast<double>(radius) * dir.z);
                        rock->pos.x = static_cast<float>(static_cast<double>(radius) * dir.x + farCenter.x);
                        rock->pos.y = static_cast<float>(static_cast<double>(radius) * dir.y + farCenter.y);
                        rock->pos.z = static_cast<float>(static_cast<double>(offsetZ) + farCenter.z);
                        rock->alpha = 0.0f;

                        if (m_ZoneRef != nullptr && m_ZoneRef->GetImmersion(rockPos) == 0.0f)
                        {
                            rock->visible = 0;
                            continue;
                        }
                        // Without an exclusion manager nothing more this frame.
                        if (excl == nullptr)
                            continue;
                        float exclusionDepth = -1.0f;
                        if (excl->IsExcluded(rockPos,
                                              (Exclusion::ExcludeObjectType)excludeType,
                                              &exclusionDepth))
                        {
                            rock->visible = 0;
                            continue;
                        }
                        if (exclusionDepth > 0.0f)
                        {
                            if (rock->phase > exclusionDepth)
                                rock->visible = 0;
                        }
                        else
                        {
                            if (rock->phase > m_DensityScale)
                                rock->visible = 0;
                        }
                        continue;
                    }
                }

                if (rock->visible == 0)
                    continue;

                // Depth along Forward; the unrounded value is compared, the float kept.
                double const depthD =
                    (static_cast<double>(rock->pos.x - camPos.x) * forward.x +
                     static_cast<double>(rock->pos.z - camPos.z) * forward.z) +
                    static_cast<double>(rock->pos.y - camPos.y) * forward.y;
                float const depth = static_cast<float>(depthD);

                if (depthD > m_SphereAhead)
                {
                    // Beyond the sphere centre the fade band narrows with depth.
                    double t = 1.0 - (static_cast<double>(m_SphereRadius) -
                                      (static_cast<double>(depth) - m_SphereAhead)) /
                                         m_SphereRadius;
                    if (t > 1.0)
                        t = 1.0;
                    double const band =
                        ((1.0 - m_FadeDistPercent) * t * 0.5 + m_FadeDistPercent) *
                        m_SphereRadius;
                    double const bandSq = band * band;
                    if (!(distSq > radiusSq - bandSq))
                        rock->alpha = 1.0f;
                    else
                        rock->alpha = static_cast<float>((radiusSq - distSq) / bandSq);
                }
                else
                {
                    if (!(distSq > innerSq))
                        rock->alpha = 1.0f;
                    else
                        rock->alpha = static_cast<float>((radiusSq - distSq) * invFadeSq);
                }

                if (rock->alpha < 0.02f) // DAT_005d1fe4
                    continue;
                // The near fade planes (FUN_0054feb0's m_NearFadeEnd/m_NearFadeStart).
                if (depth < m_NearFadeEnd)
                {
                    if (depth < m_NearFadeStart)
                        rock->alpha = 0.0f;
                    else
                        rock->alpha = static_cast<float>(
                            (static_cast<double>(depth) - m_NearFadeStart) /
                            (static_cast<double>(m_NearFadeEnd) - m_NearFadeStart) * rock->alpha);
                }
                // Translucent rocks wait for the blended pass.
                if (rock->alpha < 1.0f)
                {
                    ++deferred;
                    continue;
                }

                // Retail quirk, kept: the corner colour uses rock 0's FlipU (+0x15 off the array
                // pointer, not the element) and this rock's FlipV.
                int const index =
                    (int)m_Rocks[0].flipU + (int)rock->flipV * 2;
                float const* const pick = PickCorner(index, corner0, corner1, corner2, corner3);
                ColorRGB cornerColor = {pick[0], pick[1], pick[2]};
                EmitRock(rock, &right, this->m_Up, &cornerColor, centerColor);
            }

            BatchFlush(batch);

            // The blended pass.
            if (deferred > 0)
            {
                pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
                pipe->SetRenderState(D3DRS_ALPHAREF, 5);
                BillboardApplyRenderStates(pipe, g_RenderStatesBlend);
                batch.Reset();
                int const blendTotal = deferred * 3;
                if (blendTotal != 0)
                {
                    BatchBeginTriangles(batch);
                    bool const blendLocked =
                        batch.m_VBMgr->LockVertexMemory(batch.m_Fvf,
                                                      (unsigned int)blendTotal,
                                                      &batch.m_Lock) == 0;
                    if (blendLocked)
                    {
                        batch.m_LockedCount = blendTotal;
                        batch.BindCursors((unsigned char*)batch.m_Lock.vertices,
                                          (unsigned)batch.m_Lock.listing.fvf);

                        int drawn = 0;
                        for (rockIndex = 0; rockIndex < m_RockCount; ++rockIndex)
                        {
                            AsteroidBillboardRock* const rock = &m_Rocks[rockIndex];
                            if (rock->visible == 0)
                                continue;
                            if (!(rock->alpha < 1.0f))
                                continue;
                            if (!(rock->alpha > 0.02f))
                                continue;
                            ++drawn;
                            if (drawn > deferred)
                            {
                                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                                      g_SpaceTerrainRenderCompCpp, 0x410,
                                      "asteroid billboard render count mistake");
                                continue;
                            }
                            int const index = (int)m_Rocks[0].flipU +
                                              (int)rock->flipV * 2;
                            float const* const pick =
                                PickCorner(index, corner0, corner1, corner2, corner3);
                            ColorRGB cornerColor = {pick[0], pick[1], pick[2]};
                            EmitRock(rock, &right, this->m_Up, &cornerColor, centerColor);
                        }

                        BatchFlush(batch);
                    }
                }
            }
        }
    }

    batch.SetInterfaces(nullptr, nullptr);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    pipe->SetRenderState(D3DRS_ALPHAREF, oldAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    BillboardApplyRenderStates(pipe, g_RenderStatesMaterialOff);
    BillboardApplyRenderStates(pipe, g_RenderStatesRestore);
}

// Helpers local to this file.
namespace
{
    // Retail rand() returns 0..0x7fff; DAT_005caeec is 1/32768. 1 only when strictly above 0.5.
    unsigned char BillboardRandomBool()
    {
        double const unit = (double)rand() * 3.0517578125e-05;
        return unit > 0.5 ? 1 : 0;
    }
    constexpr float BILLBOARD_MARGIN_SCALE = 1.25f; // DAT_005c9804
} // namespace

// FUN_00550000 -- the two quality scalars, then EnsureRocks, which rebuilds the rock
// array at the new m_QualityA / m_QualityB. Called from the [AsteroidBillboards] header (before
// ParseINI, m_Parsed still 0, so the rebuild only frees) and from the detail slider
// (FCliAsteroid::ApplyDetail).
void AsteroidBillboardBlock::SetQuality(float detail)
{
    // 0.25 at DAT_005c94f8.
    m_QualityA = (1.0f - detail) * 0.25f + detail;
    // d*d stays unrounded; 0.75 at DAT_005c8930.
    double const detailSq = (double)detail * detail;
    m_QualityB = (float)((1.0 - detailSq) * 0.75 + detailSq);
    EnsureRocks();
}

// FUN_0054feb0 -- m_NearFadeEnd = max(A, B), m_NearFadeStart = min(A, B). Both callers (the field-ini load
// and FCliAsteroid::ApplyDetail) pass A = m_FillDist*m_FillDetailScale, B = m_CubeSize*1.25 + A.
void AsteroidBillboardBlock::SetFadePlanes(float a, float b)
{
    if (a < b)
    {
        m_NearFadeStart = a;
        m_NearFadeEnd = b;
    }
    else
    {
        m_NearFadeEnd = a;
        m_NearFadeStart = b;
    }
}

// FUN_0054fee0(&m_DiffuseColor0, &m_AmbientColor0) on the billboard block.
void AsteroidBillboardBlock::ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient)
{
    m_TintedDiffuse0 = ClampTintUpper(m_ColorShift0 * diffuse->r);
    m_TintedDiffuse1 = ClampTintUpper(m_ColorShift1 * diffuse->g);
    m_TintedDiffuse2 = ClampTintUpper(m_ColorShift2 * diffuse->b);
    m_TintedAmbient0 = ClampTintUpper(ambient->r);
    m_TintedAmbient1 = ClampTintUpper(ambient->g);
    m_TintedAmbient2 = ClampTintUpper(ambient->b);
}

// FUN_0054dbe0 -- [AsteroidBillboards] values into the +0x19C block; `shape` is found in the
// field's ShapeDB passed as the second argument (retail inlines the find).
void AsteroidBillboardBlock::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_FadeDistPercent = 0.3f;
    m_Parsed = 1;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            char const* name = reader.GetValueString();
            TexShape const* shape = shapes->Find(name);
            this->m_Shape = shape;
        }
        else if (reader.IsValue("count"))
        {
            m_Count = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("size"))
        {
            float a = reader.GetValueFloat(0);
            float b = reader.GetValueFloat(1);
            if (b < a)
            {
                float t = a;
                a = b;
                b = t;
            }
            m_SizeMin = a;
            m_SizeMax = b;
        }
        else if (reader.IsValue("start_dist"))
        {
            m_StartDist = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("fade_dist_percent"))
        {
            float v = reader.GetValueFloat(0);
            if (v > 1.0f)
                v = 1.0f;
            else if (v < 0.0f)
                v = 0.0f;
            m_FadeDistPercent = v;
        }
        else if (reader.IsValue("ambient_intensity"))
        {
            m_AmbientIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift0 = reader.GetValueFloat(0);
            m_ColorShift1 = reader.GetValueFloat(1);
            m_ColorShift2 = reader.GetValueFloat(2);
        }
    } while (reader.ReadValue());
}

// FUN_0054de10 (thiscall on the billboard block) -- rebuild the rock array.
void AsteroidBillboardBlock::EnsureRocks()
{
    // The pointer is not cleared, as retail (it is overwritten below, or left alone when
    // m_Parsed is clear).
    if (m_Rocks != nullptr)
        operator delete(m_Rocks);

    if (m_Parsed == 0)
        return;

    m_RockCount = (int)((double)m_Count * m_QualityA);
    if (m_RockCount <= 0)
    {
        // An error, not a return -- the allocation still happens.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp", 0x297,
              "Billboard rock count is not > 0  If we have no rocks to draw, this instance "
              "should not exist");
    }

    // 1.0 at DAT_005c89b8 is a double.
    m_Rocks = static_cast<AsteroidBillboardRock*>(
        operator new((unsigned)m_RockCount << 5));
    float const range = m_SizeMax - m_SizeMin;
    float const invCount = (float)(1.0 / (double)m_RockCount);

    int index = 0;
    for (index = 0; index < m_RockCount; ++index)
    {
        AsteroidBillboardRock* const rock = &m_Rocks[index];
        rock->pos = {0.0f, 0.0f, 0.0f};
        // One unrounded chain, rounded to float once.
        rock->halfSize = (float)(
            ((double)rand() * range * 3.0517578125e-05 + m_SizeMin) * 0.5);
        rock->alpha = 1.0f;
        rock->visible = 1;
        // Four rand() draws, in field order.
        rock->flipU = BillboardRandomBool();
        rock->flipV = BillboardRandomBool();
        rock->swapAxes = BillboardRandomBool();
        rock->negateApex = BillboardRandomBool();
        rock->phase = (float)((double)index * invCount);
    }

    // Only for start_dist > 0 (NaN skips). T = tan(35 degrees, DAT_005e0b00).
    if (m_StartDist > 0.0f)
    {
        double const a = (double)m_QualityB * m_StartDist;
        double const t = tan(0.6108652353286743);
        double const r = a * t / (1.0 - t);
        m_SphereRadius = (float)r;
        m_SphereAhead = (float)(r + a);
        m_SphereFadeWidth = (float)(r * m_FadeDistPercent);
    }

    // A shape whose frame-0 handle IsTexture rejects (non-zero) is dropped.
    if (m_Shape != nullptr)
    {
        void* const handle = m_Shape->GetGPUHandle(0);
        if (DALib::g_Pipeline->IsTexture(handle) != 0)
            m_Shape = nullptr;
    }
}

// FUN_0054e040 -- zone-proximity gate for the billboard draw. The block is never tested.
bool AsteroidBillboardBlock::NearCamera(Vector const& camPos)
{
    Universe::IZone* zone = m_ZoneRef;
    if (zone == nullptr)
        return true;

    // Stored as a float.
    float const margin = (m_SphereAhead + m_SphereRadius) * BILLBOARD_MARGIN_SCALE;

    Vector const& zonePos = zone->GetPos();
    Vector dir;
    dir.x = camPos.x - zonePos.x;
    dir.y = camPos.y - zonePos.y;
    dir.z = camPos.z - zonePos.z;

    // Reach and the squared distance are compared unrounded; the float copy of the
    // distance feeds the sqrt below.
    double const reach = (double)zone->GetRadius() + margin;
    double const distSq = ((double)dir.x * dir.x + (double)dir.z * dir.z) +
                          (double)dir.y * dir.y;
    float const distSqF = (float)distSq;
    if (distSq > reach * reach)
        return false;

    // No zero test.
    float const dist = (float)sqrt((double)distSqF);
    double const inv = 1.0f / (double)dist;
    dir.x = (float)(dir.x * inv);
    dir.y = (float)(dir.y * inv);
    dir.z = (float)(dir.z * inv);

    // NaN -> false.
    return ((double)dist - zone->GetRadiusAlong(dir)) <= margin;
}
