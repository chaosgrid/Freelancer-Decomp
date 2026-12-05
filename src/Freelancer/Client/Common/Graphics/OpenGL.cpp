// The OpenGL immediate-mode emulator (glBegin / glVertex / glEnd on the IRenderPipeline) with the
// glClear translation, the camera apply and the modelview bind, and at the end of the file the
// fuzzy-line drawers with their vector helpers and the clear to a byte colour. Declared in
// OpenGL.h.
//
// Retail: freelancer.exe, Client\cmn\OpenGL.cpp.

#include "OpenGL.h"

#include "Core/GameOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"    // WidescreenHUDShearModelview (port-only)
#include "Common/ClientMath.h"
#include "Interface/Win3D.h"

#include "Common/CmnMisc.h"
#include "Common/Csys.h"      // Acquire3DMathEngine (FUN_005b73e0)
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"      // Render::PipelineState
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    constexpr D3DRENDERSTATETYPE RS_Z_ENABLE = D3DRS_ZENABLE;
    constexpr D3DRENDERSTATETYPE RS_Z_WRITE_ENABLE = D3DRS_ZWRITEENABLE;
    constexpr D3DRENDERSTATETYPE RS_SRC_BLEND = D3DRS_SRCBLEND;
    constexpr D3DRENDERSTATETYPE RS_DEST_BLEND = D3DRS_DESTBLEND;
    constexpr D3DRENDERSTATETYPE RS_Z_FUNC = D3DRS_ZFUNC;
    constexpr D3DRENDERSTATETYPE RS_CULL_MODE = D3DRS_CULLMODE;
    constexpr D3DRENDERSTATETYPE RS_ALPHA_BLEND_ENABLE = D3DRS_ALPHABLENDENABLE;
    constexpr D3DRENDERSTATETYPE RS_CLIPPING = D3DRS_CLIPPING;
    constexpr D3DRENDERSTATETYPE RS_LIGHTING = D3DRS_LIGHTING;
    constexpr D3DRENDERSTATETYPE RS_COLOR_VERTEX = D3DRS_COLORVERTEX;
    constexpr D3DRENDERSTATETYPE RS_DIFFUSE_MATERIAL_SOURCE = D3DRS_DIFFUSEMATERIALSOURCE;

    // D3DTSS_*, the six the two tables below drive.
    enum Win3DStageState
    {
        TSS_COLOR_OP   = 1,
        TSS_COLOR_ARG1 = 2,
        TSS_COLOR_ARG2 = 3,
        TSS_ALPHA_OP   = 4,
        TSS_ALPHA_ARG1 = 5,
        TSS_ALPHA_ARG2 = 6
    };

    // .rdata 0x005c96c0 -- what a textured stage is set to: MODULATE of the texture against the
    // vertex diffuse, on both colour and alpha.
    const int g_StageTextured[6] = {D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE,
                                   D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE};

    // .rdata 0x005c96f8 -- and what an untextured stage is set to: DISABLE.
    const int g_StageDisabled[6] = {D3DTOP_DISABLE, D3DTA_TEXTURE, D3DTA_CURRENT,
                                   D3DTOP_DISABLE, D3DTA_TEXTURE, D3DTA_CURRENT};

    // XYZ | DIFFUSE | TEX1.
    const unsigned WIN3D_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

    // DAT_006168a4 / DAT_006168b0: retail keeps the capacities as globals, but every writer
    // stores 0x3000, so a constant is the same value.
    const int MAX_VERTICES = 0x3000;
    const int MAX_INDICES = 0x3000;

    // The quad path caps the index count it will triangulate.
    const unsigned MAX_QUAD_INDICES = 0xaaa;

    // The accumulator. Retail's vertex buffer is .data 0x006168b8 with a 0x18 stride, and the
    // index buffer is .data 0x0065e8b8, sixteen bits per entry.
    struct Win3DVertex
    {
        float         x;
        float         y;
        float         z;
        unsigned long diffuse;
        float         u;
        float         v;
    };
    static_assert(sizeof(Win3DVertex) == 0x18, "the FVF 0x142 vertex is 24 bytes");

    Win3DVertex   g_Vertices[MAX_VERTICES];
    unsigned short g_Indices[MAX_INDICES];

    // DAT_00616888 / DAT_006168a8 / DAT_006168b4 / DAT_006168ac.
    int           g_PrimitiveMode = -1;
    int           g_VertexCount = 0;
    int           g_IndexCount = 0;
    unsigned char g_BufferLocked = 0;

    // DAT_00616898 / DAT_0061689c / DAT_006168a0 -- the current vertex attributes. Only the
    // colour setters write the colour.
    unsigned long g_CurrentColour = 0;
    float         g_CurrentU = 0.0f;
    float         g_CurrentV = 0.0f;

    // DAT_006648d0 / DAT_006648d4 -- whether a texture is bound, and which.
    unsigned char g_TextureBound = 0;
    void*         g_BoundTexture = nullptr;

    // DAT_006648d8 -- the lighting flag glEnd installs while it draws.
    unsigned char g_Lighting = 0;

    // DAT_006648b8..DAT_006648cc -- the cached render state the setters below re-apply alongside
    // the one they change. Initial values from the static initializer LAB_00421160, the same ones
    // Win3DResetState restores.
    int           g_AlphaBlendEnable = 0;
    int           g_SrcBlend = 2;
    int           g_DestBlend = 2;
    unsigned char g_DepthTest = 1;
    int           g_DepthWrite = 1;
    int           g_DepthFunc = 4;

    // The pipeline-state id the projection setter asks about. Non-zero means the pipeline wants
    // one combined modelview rather than a separate world and view.
    const int PIPELINE_STATE_VIEWSPACE = Render::PIPELINE_STATE_VIEWSPACE_LIGHTS;

    // The only kind the ortho setter stores, so it doubles as "an ortho projection is
    // installed".
    const int PROJECTION_KIND_ORTHO = 2;

    const int PROJECTION_PARAM_COUNT = 6;

    // DAT_00610844 -- 1 in .data, so the cache is on out of the box.
    unsigned char g_ProjectionCacheEnabled = 1;

    // DAT_0066490c / DAT_00664910 / DAT_00664990 / DAT_0066498c.
    int   g_ProjectionKind = 0;
    float g_ProjectionParams[PROJECTION_PARAM_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int   g_ProjectionSetCount = 0;
    int   g_ProjectionSkipCount = 0;

    // The perspective setter's own cache kind, sharing the ortho cache but only ever comparing /
    // storing the first four slots.
    const int PROJECTION_KIND_PERSPECTIVE = 1;

    // DAT_00664928 / DAT_0066492c / DAT_00664948 -- Win3DPushProjection's shadow copy: the saved
    // cache kind (0 = "nothing saved" / "matrix path"), the saved cache params, and the raw
    // projection matrix saved when the cache is off.
    int   g_SavedProjectionKind = 0;
    float g_SavedProjectionParams[PROJECTION_PARAM_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float g_SavedProjectionMatrix[16] = {};

    // DAT_00664994..DAT_006649a0 -- the last viewport Win3DSetViewport installed, kept only for
    // Win3DGetViewport. The stored Y is the flipped origin, as retail.
    int g_ViewportLeft = 0;
    int g_ViewportFlippedTop = 0;
    int g_ViewportWidth = 0;
    int g_ViewportHeight = 0;

    const int WIN3D_QUERY_VIEWPORT = 0xba2;

    // No function in OpenGL.cpp tests the pipeline for null before calling through it.
    IRenderPipeline* GetPipeline()
    {
        return DALib::g_Pipeline;
    }

    void ApplyStageTable(IRenderPipeline* pipe, int stage, const int* table)
    {
        // Both retail loops walk a {state, value} table whose terminator is a zero STATE, and
        // both start from state 1 -- so the six entries are states 1..6 in order.
        for (int i = 0; i < 6; ++i)
            pipe->SetTextureStageState(stage, TSS_COLOR_OP + i, table[i]);
    }

    // FUN_00421290. Decides what the two texture stages should be doing, given whether a texture
    // is bound and whether the pipeline still recognises it.
    void ApplyTextureStages()
    {
        IRenderPipeline* const pipe = GetPipeline();

        if (g_TextureBound == 0)
        {
            pipe->SetTextureStageTexture(0, nullptr);
            ApplyStageTable(pipe, 0, g_StageDisabled);
            return;
        }

        // A handle the pipeline no longer knows leaves the stage disabled, which is what stops a
        // freed texture from being drawn with.
        const Genresult known = pipe->IsTexture(g_BoundTexture);
        if (known != GR_OK)
        {
            pipe->SetTextureStageTexture(0, nullptr);
            ApplyStageTable(pipe, 0, g_StageDisabled);
            // The stale handle is dropped (retail stores the table loop's zero terminator); the
            // bound flag stays set.
            g_BoundTexture = nullptr;
            return;
        }

        pipe->SetTextureStageTexture(0, g_BoundTexture);

        // Stage state 0xb (D3D8 D3DTSS_TEXCOORDINDEX) is set to 0 before the table runs.
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        ApplyStageTable(pipe, 0, g_StageTextured);

        // Stage ONE is always disabled, textured or not.
        ApplyStageTable(pipe, 1, g_StageDisabled);
    }

    // DAT_005c75d8.
    const float COLOUR_BYTE_SCALE = 255.0f;

    int ScaleClampToByte(float component)
    {
        // x87: the product stays double, ftol truncates, and the clamp comes afterwards, so it
        // catches what the conversion produced, not what it was given.
        const double scaled = (double)component * (double)COLOUR_BYTE_SCALE;
        int value = (int)scaled;
        if (value < 0)
            value = 0;
        else if (value > 0xff)
            value = 0xff;
        return value;
    }

    // DAT_006679d8 -- Win3DTransformByMatrix's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_TransformMathEngine = nullptr;

    // DAT_006679d8, acquired when still null -- the test-and-fill the fuzzy arc repeats inline
    // before calling the engine directly.
    CI3DMathEngine* TransformMathEngine()
    {
        if (g_TransformMathEngine == nullptr)
            g_TransformMathEngine = Acquire3DMathEngine();
        return g_TransformMathEngine;
    }
} // namespace

Transform g_Win3DModelview = {Matrix(1.0f, 0.0f, 0.0f,
                                     0.0f, 1.0f, 0.0f,
                                     0.0f, 0.0f, 1.0f),
                              {0.0f, 0.0f, 0.0f}};

void Win3DResetState()
{
    // FUN_004213d0 (cdecl; the caller's surface width and height are not read). The same stores
    // as the static initializer LAB_00421160.
    g_SrcBlend = 2;
    g_DestBlend = 2;
    g_PrimitiveMode = -1;
    g_VertexCount = 0;
    g_BufferLocked = 0;
    g_IndexCount = 0;
    TransformSetIdentity(g_Win3DModelview);
    g_AlphaBlendEnable = 0;
    g_DepthTest = 1;
    g_DepthWrite = 1;
    g_DepthFunc = 4;
    g_TextureBound = 0;
    g_BoundTexture = nullptr;
    g_Lighting = 0;
    g_ProjectionKind = 0;
    g_SavedProjectionKind = 0;
}

// -------------------------------------------------------------------- FUN_004215b0

void Win3DIdentityRotation3X3(Matrix* out)
{
    if (out == nullptr)
        return;
    MatrixSetIdentity(*out);
}

void ClearWin3DBuffers(unsigned int bits)
{
    // FUN_004215e0. No null test on the pipeline.
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    unsigned long clearFlags = (bits & WIN3D_CLEAR_COLOUR) != 0 ? D3DCLEAR_TARGET : 0u;
    if ((bits & WIN3D_CLEAR_DEPTH) != 0)
        clearFlags |= D3DCLEAR_ZBUFFER;

    // The depth range is reset to [0, 1] on every clear, before the clear itself.
    pipe->SetDepthRange(0.0f, 1.0f);
    // The pipeline is re-read for the second call, as retail.
    DALib::g_Pipeline->ClearBuffers(clearFlags, nullptr);
}

void Win3DBegin(int primitiveMode)
{
    // FUN_00421670.
    g_PrimitiveMode = primitiveMode;
    g_IndexCount = 0;

    // The vertex counter survives a begin while the buffer is locked, so a caller can build one
    // vertex pool and issue several index runs against it.
    if (g_BufferLocked == 0)
        g_VertexCount = 0;
}

void Win3DVertex3f(float x, float y, float z)
{
    // FUN_00421cc0.
    if (g_IndexCount >= MAX_INDICES || g_VertexCount >= MAX_VERTICES)
    {
        // The vertex is dropped; a function-static rate limiter (DAT_00616878 / DAT_0061687c)
        // warns at most once per second of client time. Only a strictly greater gap warns
        // (unordered skips).
        static float lastWarnTime = 0.0f;
        static float warnInterval = 1.0f;
        const double now = GetClientElapsedTime();
        if (now - static_cast<double>(lastWarnTime) > static_cast<double>(warnInterval))
        {
            lastWarnTime = static_cast<float>(now);
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
                  "E:\\FL\\Scratch\\Source\\Client\\cmn\\OpenGL.cpp", 0x59, "glVertex overflow");
        }
        return;
    }

    // The index is written first and points at the vertex about to be appended.
    g_Indices[g_IndexCount] = static_cast<unsigned short>(g_VertexCount);
    ++g_IndexCount;

    Win3DVertex& vertex = g_Vertices[g_VertexCount];
    ++g_VertexCount;

    vertex.x = x;
    vertex.y = y;
    vertex.z = z;
    vertex.diffuse = g_CurrentColour;
    vertex.u = g_CurrentU;
    vertex.v = g_CurrentV;
}

void Win3DColor4f(float r, float g, float b, float a)
{
    // FUN_00421bd0. Retail scales by 255 and packs ARGB.
    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);
    const int alpha = ScaleClampToByte(a);

    g_CurrentColour = ((unsigned long)alpha << 24) |
                      ((unsigned long)red << 16) |
                      ((unsigned long)green << 8) |
                      (unsigned long)blue;
}

void Win3DColor3f(float r, float g, float b)
{
    // FUN_00421ad0.
    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);

    g_CurrentColour = 0xff000000ul |
                      ((unsigned long)red << 16) |
                      ((unsigned long)green << 8) |
                      (unsigned long)blue;
}

void Win3DSetPipelineClearColor(float r, float g, float b, float a)
{
    // FUN_004214d0.
    IRenderPipeline* const pipe = GetPipeline();

    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);
    const int alpha = ScaleClampToByte(a);

    const unsigned long packed = ((unsigned long)alpha << 24) |
                                  ((unsigned long)red << 16) |
                                  ((unsigned long)green << 8) |
                                  (unsigned long)blue;

    pipe->SetPipelineState(Render::PIPELINE_STATE_CLEAR_COLOR, (int)packed);
}

void Win3DColor3Ub(unsigned char r, unsigned char g, unsigned char b)
{
    // FUN_00421a70: alpha 0xff with the three components shifted in under it.
    g_CurrentColour = (((unsigned long)r | 0xffffff00) << 8 |
                       (unsigned long)g) << 8 |
                      (unsigned long)b;
}

void Win3DColor3Ubv(const unsigned char* rgb)
{
    // FUN_00421aa0.
    g_CurrentColour = (((unsigned long)rgb[0] | 0xffffff00) << 8 |
                       (unsigned long)rgb[1]) << 8 |
                      (unsigned long)rgb[2];
}

void Win3DColor4Ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    // FUN_00421b70.
    g_CurrentColour = (static_cast<unsigned long>(a) << 24) |
                      (static_cast<unsigned long>(r) << 16) |
                      (static_cast<unsigned long>(g) << 8) |
                      static_cast<unsigned long>(b);
}

void Win3DColor4Ubv(const unsigned char* rgba)
{
    // FUN_00421ba0.
    g_CurrentColour = ((unsigned long)rgba[3] << 24) |
                      ((unsigned long)rgba[0] << 16) |
                      ((unsigned long)rgba[1] << 8) |
                      (unsigned long)rgba[2];
}

void Win3DTexCoord2f(float u, float v)
{
    // FUN_00421ca0.
    g_CurrentU = u;
    g_CurrentV = v;
}

void Win3DBindTexture(void* textureHandle)
{
    // FUN_004220a0.
    g_BoundTexture = textureHandle;
    g_TextureBound = 1;
}

void Win3DEnable(int capability)
{
    // FUN_00421dd0.
    IRenderPipeline* const pipe = GetPipeline();

    switch (capability)
    {
    case WIN3D_DEPTH_TEST:
        // All three depth states are written, the other two from the cache. (Retail then
        // branches on the flag it has just set, to the same path either way.)
        g_DepthTest = 1;
        pipe->SetRenderState(RS_Z_FUNC, g_DepthFunc);
        pipe->SetRenderState(RS_Z_ENABLE, 1);
        pipe->SetRenderState(RS_Z_WRITE_ENABLE, g_DepthWrite);
        return;

    case WIN3D_CULL_FACE:
        // D3DCULL_CW (2). glDisable writes 1 (NONE) into the same state.
        pipe->SetRenderState(RS_CULL_MODE, D3DCULL_CW);
        return;

    case WIN3D_LIGHTING_CAP:
        // No pipeline call -- the flag is only read by glEnd.
        g_Lighting = 1;
        return;

    case WIN3D_BLEND:
        g_AlphaBlendEnable = 1;
        pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, 1);
        return;

    case WIN3D_TEXTURE2D:
        // A flag only; the stage apply in glEnd acts on it.
        g_TextureBound = 1;
        return;

    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\OpenGL.cpp", 0x287, "glEnable - invalid");
        return;
    }
}

void Win3DDisable(int capability)
{
    // FUN_00421ed0, the mirror image.
    IRenderPipeline* const pipe = GetPipeline();

    switch (capability)
    {
    case WIN3D_DEPTH_TEST:
        g_DepthTest = 0;
        // The ZFUNC and ZWRITE writes still happen, from the cache -- disabling the test
        // does not disable the write.
        pipe->SetRenderState(RS_Z_FUNC, g_DepthFunc);
        pipe->SetRenderState(RS_Z_ENABLE, 0);
        pipe->SetRenderState(RS_Z_WRITE_ENABLE, g_DepthWrite);
        return;

    case WIN3D_CULL_FACE:
        pipe->SetRenderState(RS_CULL_MODE, D3DCULL_NONE);
        return;

    case WIN3D_LIGHTING_CAP:
        g_Lighting = 0;
        return;

    case WIN3D_FOG:
        // Seven fog states zeroed in this order. glEnable has no fog case.
        pipe->SetRenderState(D3DRS_FOGENABLE, 0);
        pipe->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        pipe->SetRenderState(D3DRS_FOGVERTEXMODE, 0);
        pipe->SetRenderState(D3DRS_FOGCOLOR, 0);
        pipe->SetRenderState(D3DRS_FOGSTART, 0);
        pipe->SetRenderState(D3DRS_FOGEND, 0);
        pipe->SetRenderState(D3DRS_FOGDENSITY, 0);
        return;

    case WIN3D_BLEND:
        g_AlphaBlendEnable = 0;
        pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, 0);
        return;

    case WIN3D_TEXTURE2D:
        g_TextureBound = 0;
        pipe->SetTextureStageTexture(0, nullptr);
        return;

    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\OpenGL.cpp", 0x2bf, "glDisable");
        return;
    }
}

void* Win3DSetTextureFilterLinear(void* passThrough)
{
    // FUN_004223d0. Stage 0's MAG/MIN filter, both to D3DTEXF_LINEAR (3).
    IRenderPipeline* const pipe = GetPipeline();
    const int TSS_MAG_FILTER = 0xd;
    const int TSS_MIN_FILTER = 0xe;
    const int TEXF_LINEAR = 3;
    pipe->SetTextureStageState(0, TSS_MAG_FILTER, TEXF_LINEAR);
    pipe->SetTextureStageState(0, TSS_MIN_FILTER, TEXF_LINEAR);
    return passThrough;
}

void Win3DSetTextureFilterPoint()
{
    // FUN_00422410. The mirror image, D3DTEXF_POINT (1).
    IRenderPipeline* const pipe = GetPipeline();
    const int TSS_MAG_FILTER = 0xd;
    const int TSS_MIN_FILTER = 0xe;
    const int TEXF_POINT = 1;
    pipe->SetTextureStageState(0, TSS_MAG_FILTER, TEXF_POINT);
    pipe->SetTextureStageState(0, TSS_MIN_FILTER, TEXF_POINT);
}

void Win3DSetDepthFunc(int compareFunc)
{
    // FUN_00422120
    g_DepthFunc = compareFunc;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_Z_FUNC, compareFunc);
    pipe->SetRenderState(RS_Z_ENABLE, g_DepthTest != 0 ? 1 : 0);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, g_DepthWrite);
}
void Win3DSetBlendFunc(int sourceFactor, int destFactor)
{
    // FUN_004220c0. Also re-applies the alpha-blend enable from the cache.
    g_SrcBlend = sourceFactor;
    g_DestBlend = destFactor;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_SRC_BLEND, sourceFactor);
    pipe->SetRenderState(RS_DEST_BLEND, g_DestBlend);
    pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, g_AlphaBlendEnable);
}

void Win3DSetDepthWrite(int enabled)
{
    // FUN_00422190
    g_DepthWrite = enabled;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_Z_FUNC, g_DepthFunc);
    pipe->SetRenderState(RS_Z_ENABLE, g_DepthTest != 0 ? 1 : 0);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, g_DepthWrite);
}

void Win3DSetViewport(ICamera* cam, const char* sourceFile, int sourceLine)
{
    // FUN_00422610. Nothing consumes the file and line.
    (void)sourceFile;
    (void)sourceLine;

    IRenderPipeline* const pipe = GetPipeline();

    // No camera: the whole surface, DAT_00610850 / DAT_00610854 (the size ApplyGameWindowLayout
    // recorded, not the requested display mode).
    int left = 0;
    int top = 0;
    int width = (int)g_RenderSurfaceWidth;
    int height = (int)g_RenderSurfaceHeight;

    if (cam != nullptr)
    {
        // Inclusive edges: the extents are the difference plus one, as CSpaceCamera::SetViewport.
        const int* const rect = cam->GetViewport();
        left = rect[0];
        top = rect[1];
        width = rect[2] - rect[0] + 1;
        height = rect[3] - rect[1] + 1;
    }

    // Retail stores a flipped origin and hands the pipeline its flip again, which cancels back
    // to Top; the port passes Top directly. The flipped value is still stored for
    // Win3DGetViewport.
    g_ViewportLeft = left;
    g_ViewportWidth = width;
    g_ViewportHeight = height;
    g_ViewportFlippedTop = (int)g_RenderSurfaceHeight - height - top;

    pipe->SetViewportRect(left, top, width, height);
}

void Win3DGetViewport(int query, int* out4)
{
    // FUN_00422390. The out array is written untested.
    if (query != WIN3D_QUERY_VIEWPORT)
        return;

    out4[0] = g_ViewportLeft;
    out4[1] = g_ViewportFlippedTop;
    out4[2] = g_ViewportWidth;
    out4[3] = g_ViewportHeight;
}

void Win3DSetViewportRect(int x, int y, int width, int height, const char* sourceFile,
                          int sourceLine)
{
    // FUN_00421620. The stores come first, then the pipeline with the flipped Y.
    (void)sourceFile;
    (void)sourceLine;
    g_ViewportLeft = x;
    g_ViewportFlippedTop = y;
    g_ViewportWidth = width;
    g_ViewportHeight = height;
    GetPipeline()->SetViewportRect(x, (int)g_RenderSurfaceHeight - y - height, width,
                                   height);
}

void Win3DSetOrtho2DForCamera(CSpaceCamera* cam)
{
    // FUN_004227d0
    const int* const rect = AsCamera(cam)->GetViewport();
    const float width = (float)(rect[2] - rect[0] + 1);
    const float height = (float)(rect[3] - rect[1] + 1);
    Win3DSetProjection(0.0f, width, height, 0.0f, -1.0f, 1.0f);
}

void Win3DSetProjection(float left, float right, float bottom, float top, float nearPlane,
                        float farPlane)
{
    // FUN_004221f0. The modelview reset comes FIRST, before any cache test.
    TransformSetIdentity(g_Win3DModelview);

    IRenderPipeline* const pipe = GetPipeline();
    // The out-parameter is seeded with 1, so a pipeline that does not answer takes the
    // combined-modelview path.
    int pipelineState = 1;
    pipe->GetPipelineState(PIPELINE_STATE_VIEWSPACE, &pipelineState);

    if (pipelineState != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
    }
    else
    {
        pipe->SetWorld(&g_Win3DModelview);
        pipe->SetView(&g_Win3DModelview);
    }

    if (g_ProjectionCacheEnabled != 0)
    {
        const float args[PROJECTION_PARAM_COUNT] = {left, right, bottom, top, nearPlane, farPlane};

        // A different projection KIND always counts as a change.
        bool changed = (g_ProjectionKind != PROJECTION_KIND_ORTHO);

        // The compare and the store share one loop, and the store is unconditional.
        for (int i = 0; i < PROJECTION_PARAM_COUNT; ++i)
        {
            if (!changed && g_ProjectionParams[i] != args[i])
                changed = true;
            g_ProjectionParams[i] = args[i];
        }

        if (!changed)
        {
            ++g_ProjectionSkipCount;
            return;
        }

        ++g_ProjectionSetCount;
        g_ProjectionKind = PROJECTION_KIND_ORTHO;
    }

    pipe->SetOrtho(left, right, bottom, top, nearPlane, farPlane);
}

void Win3DSetOrtho2D()
{
    // FUN_004225e0: the recorded surface size, y DOWN.
    Win3DSetProjection(0.0f, (float)(int)g_RenderSurfaceWidth,
                       (float)(int)g_RenderSurfaceHeight, 0.0f, -1.0f,
                       1.0f);
}

// -------------------------------------------------------------------- FUN_00422690

// Variables local to this file.
namespace
{
    // DAT_00664988 -- FUN_00422690's own lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_Win3DModelviewMath = nullptr;
} // namespace

void Win3DBindModelview(ICamera* objectOrNull, Transform const* xform)
{
    // FUN_00422690. ObjectOrNull is a camera-shaped object: its vt+0x40 is the view transform
    // getter.

    Transform local;
    Transform const* src = xform;
    // Port-only: without a camera the matrix is the modelview as it stands (the Win3D camera
    // is the identity), so a shifted HUD window's shear goes onto it here (retail passes Xform
    // through unchanged).
    Transform sheared;
    if (objectOrNull == nullptr &&
        WidescreenHUDShearModelview(xform, &sheared))
        src = &sheared;
    if (objectOrNull != nullptr)
    {
        // Local = MulTransform(view, Xform).
        Transform const* const view =
            (objectOrNull)->GetViewTransform();
        if (g_Win3DModelviewMath == nullptr)
            g_Win3DModelviewMath = Acquire3DMathEngine();
        g_Win3DModelviewMath->MulTransform(local, *view, *xform);
        src = &local;
    }

    // Into DAT_006648dc.
    g_Win3DModelview = *src;

    // GetPipelineState(7), out preset 1.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;
    pipe->GetPipelineState(PIPELINE_STATE_VIEWSPACE, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    if (objectOrNull != nullptr)
    {
        // SetView with a second view-transform call.
        Transform const* const view =
            (objectOrNull)->GetViewTransform();
        pipe->SetView(view);
    }
    else
    {
        // Identity rotation, zero translation.
        Transform ident;
        TransformSetIdentity(ident);
        pipe->SetView(&ident);
    }
    // SetWorld with the caller's Xform, not the product.
    pipe->SetWorld(objectOrNull == nullptr ? src : xform);
}

void Win3DSetPerspective(float fovDeg, float aspect, float nearPlane, float farPlane)
{
    // FUN_00422820. No modelview reset here, unlike the ortho setter.
    IRenderPipeline* const pipe = GetPipeline();

    if (g_ProjectionCacheEnabled != 0)
    {
        const float args[4] = {fovDeg, aspect, nearPlane, farPlane};

        bool changed = (g_ProjectionKind != PROJECTION_KIND_PERSPECTIVE);
        for (int i = 0; i < 4; ++i)
        {
            if (!changed && g_ProjectionParams[i] != args[i])
                changed = true;
            g_ProjectionParams[i] = args[i];
        }

        if (!changed)
        {
            ++g_ProjectionSkipCount;
            return;
        }

        ++g_ProjectionSetCount;
        g_ProjectionKind = PROJECTION_KIND_PERSPECTIVE;
    }

    pipe->SetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

void Win3DApplyCameraPerspective(ICamera* camera)
{
    // FUN_00422910: the four getters in retail's call order.
    const float farPlane = camera->GetZFar();
    const float nearPlane = camera->GetZNear();
    const float aspect = camera->GetAspect();
    const float fovDeg = camera->GetFovYDeg();
    Win3DSetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

void Win3DApplyCamera(ICamera* camera)
{
    // FUN_00422950. No null checks: retail dereferences the camera and the pipeline
    // unconditionally. SetWorld gets the camera's own view pointer.
    float const zFar = camera->GetZFar();
    float const zNear = camera->GetZNear();
    float const aspect = camera->GetAspect();
    float const fovY = camera->GetFovYDeg();
    Win3DSetPerspective(fovY, aspect, zNear, zFar);

    const Transform* const view12 = camera->GetViewTransform();
    g_Win3DModelview = *view12;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;                           // the out value is seeded with 1
    pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    float identity[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                          0.0f, 0.0f, 0.0f};
    pipe->SetView(reinterpret_cast<const Transform*>(identity));
    pipe->SetWorld(view12);
}

void Win3DPushProjection()
{
    // FUN_00422a70. With the cache on, the cache's kind and params; with it off, the pipeline's
    // 4x4 projection matrix.
    if (g_ProjectionCacheEnabled != 0)
    {
        g_SavedProjectionKind = g_ProjectionKind;
        for (int i = 0; i < PROJECTION_PARAM_COUNT; ++i)
            g_SavedProjectionParams[i] = g_ProjectionParams[i];
        return;
    }

    GetPipeline()->GetProjection(g_SavedProjectionMatrix);
}

void Win3DPopProjection()
{
    // FUN_00422ab0
    if (g_ProjectionCacheEnabled == 0)
    {
        GetPipeline()->SetProjection(g_SavedProjectionMatrix);
        return;
    }

    if (g_SavedProjectionKind == PROJECTION_KIND_PERSPECTIVE)
    {
        Win3DSetPerspective(g_SavedProjectionParams[0], g_SavedProjectionParams[1],
                            g_SavedProjectionParams[2], g_SavedProjectionParams[3]);
    }
    else if (g_SavedProjectionKind == PROJECTION_KIND_ORTHO)
    {
        Win3DSetProjection(g_SavedProjectionParams[0], g_SavedProjectionParams[1],
                           g_SavedProjectionParams[2], g_SavedProjectionParams[3],
                           g_SavedProjectionParams[4], g_SavedProjectionParams[5]);
    }

    g_SavedProjectionKind = 0;
}

// FUN_004214a0
void Win3DOnPresentFrame()
{
    g_ProjectionSetCount = 0;
    g_ProjectionSkipCount = 0;
    g_ProjectionCacheEnabled =
        (unsigned char)(GetGameOption(GAME_OPT_LIKE_PETAL) == 0 ? 1 : 0);
}

void Win3DEnd()
{
    // FUN_00421690.
    IRenderPipeline* const pipe = GetPipeline();

    // Clipping goes on first and stays on.
    pipe->SetRenderState(RS_CLIPPING, 1);

    ApplyTextureStages();

    if (g_VertexCount > 0)
    {
        // The vertex colour drives the diffuse material (.rdata 0x005c9698).
        pipe->SetRenderState(RS_COLOR_VERTEX, 1);
        pipe->SetRenderState(RS_DIFFUSE_MATERIAL_SOURCE, D3DMCS_COLOR1);

        int savedLighting = 0;
        pipe->GetRenderState(RS_LIGHTING, &savedLighting);
        pipe->SetRenderState(RS_LIGHTING, g_Lighting);

        pipe->SetModelview(&g_Win3DModelview);

        const unsigned vertexCount = (unsigned)g_VertexCount;

        switch (g_PrimitiveMode)
        {
        case WIN3D_POINTS:
            pipe->DrawPrimitive(D3DPT_POINTLIST, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_LINES:
            // The locked path draws through the index buffer, since a locked pool's vertices
            // are not in draw order.
            if (g_BufferLocked == 0)
                pipe->DrawPrimitive(D3DPT_LINELIST, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            else
                pipe->DrawIndexedPrimitiveUp(2, WIN3D_FVF, g_Vertices, vertexCount, g_Indices,
                                             (unsigned)g_IndexCount, 0);
            break;

        case WIN3D_LINE_STRIP:
            pipe->DrawPrimitive(D3DPT_LINESTRIP, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_TRIANGLES:
            if (g_BufferLocked == 0)
                pipe->DrawPrimitive(D3DPT_TRIANGLELIST, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            else
                pipe->DrawIndexedPrimitiveUp(4, WIN3D_FVF, g_Vertices, vertexCount, g_Indices,
                                             (unsigned)g_IndexCount, 0);
            break;

        case WIN3D_TRIANGLE_STRIP:
            pipe->DrawPrimitive(D3DPT_TRIANGLESTRIP, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_TRIANGLE_FAN:
        case WIN3D_POLYGON:
            // A polygon and a fan are the same draw; retail shares the case outright.
            pipe->DrawPrimitive(D3DPT_TRIANGLEFAN, WIN3D_FVF, g_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_LINE_LOOP:
        {
            // A strip over everything, then one indexed line from the last vertex to the first.
            pipe->DrawPrimitive(D3DPT_LINESTRIP, WIN3D_FVF, g_Vertices, vertexCount, nullptr);

            const unsigned short closing[2] = {
                (unsigned short)(g_VertexCount - 1), 0};
            pipe->DrawIndexedPrimitiveUp(2, WIN3D_FVF, g_Vertices, vertexCount, closing, 2, 0);
            break;
        }

        case WIN3D_QUADS:
        {
            // Each quad becomes (0,1,2) and (0,2,3); the run is capped.
            unsigned usable = (unsigned)g_IndexCount;
            if (usable > MAX_QUAD_INDICES)
                usable = MAX_QUAD_INDICES;

            static unsigned short quadIndices[(MAX_QUAD_INDICES / 4) * 6];
            unsigned out = 0;
            for (unsigned i = 3; i < usable; i += 4)
            {
                const unsigned short a = g_Indices[i - 3];
                const unsigned short b = g_Indices[i - 2];
                const unsigned short c = g_Indices[i - 1];
                const unsigned short d = g_Indices[i];

                quadIndices[out + 0] = a;
                quadIndices[out + 1] = b;
                quadIndices[out + 2] = c;
                quadIndices[out + 3] = a;
                quadIndices[out + 4] = c;
                quadIndices[out + 5] = d;
                out += 6;
            }

            pipe->DrawIndexedPrimitiveUp(4, WIN3D_FVF, g_Vertices, vertexCount, quadIndices, out, 0);
            break;
        }

        default:
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: glEnd invalid vertex mode (0x%X)\n",
                  "E:\\FL\\Scratch\\Source\\Client\\cmn\\OpenGL.cpp", 0x1d2, g_PrimitiveMode);
            break;
        }

        pipe->SetRenderState(RS_COLOR_VERTEX, 0);
        pipe->SetRenderState(RS_LIGHTING, savedLighting);
    }

    // Everything is reset whether or not anything was drawn.
    g_PrimitiveMode = -1;
    g_VertexCount = 0;
    g_IndexCount = 0;
    g_BufferLocked = 0;
    g_TextureBound = 0;
    g_BoundTexture = nullptr;

    pipe->SetTextureStageTexture(0, nullptr);
}

// Constants local to this file.
namespace
{
    // Retail's two 256-entry stack tables, indexed 1..Cols.
    const int MAX_SPHERE_COLS = 256;
} // namespace

void Win3DBuildSpherePoints(float* outPoints, float radius, int cols, int rows)
{
    // FUN_00422fe0 (cdecl).
    float cosTable[MAX_SPHERE_COLS + 1];
    float sinTable[MAX_SPHERE_COLS + 1];

    // pi as a float and 2 pi widened from float, each step rounded to float.
    const float phiStep =
        static_cast<float>(static_cast<double>(3.1415927f) / static_cast<double>(rows - 1));
    const float thetaStep =
        static_cast<float>(static_cast<double>(6.2831855f) / static_cast<double>(cols));

    // x87: theta stays double for the whole loop; cos / sin of the unrounded angle are rounded
    // to float.
    double theta = 0.0;
    for (int index = 1; index <= cols; ++index)
    {
        cosTable[index] = static_cast<float>(cos(theta));
        sinTable[index] = static_cast<float>(sin(theta));
        theta += static_cast<double>(thetaStep);
    }

    // Phi the same way, one ring per row; Y and sin(phi) * Radius are rounded once per ring.
    if (rows <= 0)
        return;

    double phi = 0.0;
    float* out = outPoints;
    int rowsLeft = rows;
    do
    {
        const float y = static_cast<float>(cos(phi) * static_cast<double>(radius));
        const float sinPhiRadius = static_cast<float>(sin(phi) * static_cast<double>(radius));
        for (int index = 1; index <= cols; ++index)
        {
            out[1] = y;
            out[0] = static_cast<float>(static_cast<double>(sinPhiRadius) *
                                        static_cast<double>(cosTable[index]));
            out[2] = static_cast<float>(static_cast<double>(sinPhiRadius) *
                                        static_cast<double>(sinTable[index]));
            out += 3;
        }
        --rowsLeft;
        phi += static_cast<double>(phiStep);
    } while (rowsLeft != 0);
}

void Win3DDrawSphereGrid(const float* points, int cols, int rows)
{
    // FUN_004230c0 (cdecl). Untextured.
    Win3DDisable(WIN3D_TEXTURE2D);

    // Skip the first ring (the pole row) and draw every ring up to but not including the last as
    // a closed loop.
    const float* row = points + (size_t)cols * 3;
    if (rows - 1 > 1)
    {
        int ringsLeft = rows - 2;
        do
        {
            Win3DBegin(WIN3D_LINE_LOOP);
            for (int col = 0; col < cols; ++col)
            {
                Win3DVertex3f(row[0], row[1], row[2]);
                row += 3;
            }
            Win3DEnd();
            --ringsLeft;
        } while (ringsLeft != 0);
    }

    // Every longitude line: all Rows points of one column, as a line strip.
    if (cols <= 0)
        return;

    const float* colStart = points;
    int colsLeft = cols;
    do
    {
        Win3DBegin(WIN3D_LINE_STRIP);
        const float* v = colStart;
        for (int rowIndex = 0; rowIndex < rows; ++rowIndex)
        {
            Win3DVertex3f(v[0], v[1], v[2]);
            v += (size_t)cols * 3;
        }
        Win3DEnd();
        colStart += 3;
        --colsLeft;
    } while (colsLeft != 0);
}

void Win3DDrawWireSphere(ICamera* camera, Transform const* xform, float radius, int cols, int rows)
{
    // FUN_00423180. DAT_006649c8 is a function static with an empty destructor; 0x3000 bytes,
    // 0x400 points.
    static float points[0xc00];
    Win3DBuildSpherePoints(points, radius, cols, rows);
    Win3DBindModelview(camera, xform);
    Win3DDrawSphereGrid(points, cols, rows);
}

void Win3DVec3Add(Vector* out, Vector const* a, Vector const* b)
{
    // FUN_00423b30
    out->x = a->x + b->x;
    out->y = a->y + b->y;
    out->z = a->z + b->z;
}

void Win3DVec3Sub(Vector* out, Vector const* a, Vector const* b)
{
    // FUN_00423b60.
    out->x = a->x - b->x;
    out->y = a->y - b->y;
    out->z = a->z - b->z;
}

// Helpers local to this file.
namespace
{
    // DAT_005c9804 (1.25f) and DAT_005c9800 (1.2f): how far past the segment's half-length the
    // straight and the curved drawer stretch each quad.
    constexpr float FUZZY_LINE_QUAD_SCALE = 1.25f;
    constexpr float FUZZY_ARC_QUAD_SCALE = 1.2f;

    // FUN_00410190 (thiscall on the vector): sqrt((x*x + y*y) + z*z), unrounded.
    double FuzzyVecLength(Vector const* v)
    {
        return sqrt((double)v->x * v->x + (double)v->y * v->y +
                    (double)v->z * v->z);
    }

    // The drawers' inline length, `(y*y + z*z) + x*x` (or z first -- the same sum), unrounded.
    double FuzzyInlineLength(Vector const* v)
    {
        return sqrt((double)v->y * v->y + (double)v->z * v->z +
                    (double)v->x * v->x);
    }

    // The cross product both drawers build inline: Out = D x E, each component rounded to float.
    void FuzzyCross(Vector* out, Vector const* d, Vector const* e)
    {
        out->x = (float)((double)e->z * d->y -
                                    (double)e->y * d->z);
        out->y = (float)((double)d->z * e->x -
                                    (double)e->z * d->x);
        out->z = (float)((double)e->y * d->x -
                                    (double)d->y * e->x);
    }

    // Common's RandomVector(Radius) added to P.
    void FuzzyJitter(Vector* out, Vector const* p, float radius)
    {
        Vector const offset = RandomVector(radius);
        Vector const offsetXyz = {offset.x, offset.y, offset.z};
        Win3DVec3Add(out, p, &offsetXyz);
    }

    // Scale V in place by Wanted / |V|, each product rounded to float.
    void FuzzyRescale(Vector* v, float wanted)
    {
        double const scale = (double)wanted / FuzzyVecLength(v);
        v->x = (float)(v->x * scale);
        v->y = (float)(v->y * scale);
        v->z = (float)(v->z * scale);
    }

    // One camera-facing quad: (0,0) Mid + Along, (1,0) Mid + Side, (1,1) Mid - Along,
    // (0,1) Mid - Side.
    void FuzzyEmitQuad(unsigned long handle, Vector const* mid, Vector const* along,
                       Vector const* side)
    {
        Vector corner;
        Win3DBindTexture(reinterpret_cast<void*>(handle));
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(0.0f, 0.0f);
        Win3DVec3Add(&corner, mid, along);
        Win3DVertex3f(corner.x, corner.y, corner.z);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVec3Add(&corner, mid, side);
        Win3DVertex3f(corner.x, corner.y, corner.z);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVec3Sub(&corner, mid, along);
        Win3DVertex3f(corner.x, corner.y, corner.z);
        Win3DTexCoord2f(0.0f, 1.0f);
        Win3DVec3Sub(&corner, mid, side);
        Win3DVertex3f(corner.x, corner.y, corner.z);
        Win3DEnd();
    }
} // namespace

void Win3DDrawFuzzyLine(Win3DFuzzyLine const* line)
{
    // FUN_00423be0.
    if (line->curved != 0)
    {
        Win3DDrawFuzzyArc(line);
        return;
    }

    // The length is kept as a float, but divided unrounded for the segment count.
    Vector dir;
    Win3DVec3Sub(&dir, &line->end, &line->start);
    double const lengthExt = FuzzyInlineLength(&dir);
    float const length = (float)lengthExt;
    int const count = (int)(floor(lengthExt / line->width) + 1.0);

    float const step = (float)((double)length / count);
    Vector unit = {dir.x, dir.y, dir.z};
    FuzzyRescale(&unit, step);

    // The colour, on both paths.
    Win3DColor3f(line->color.r, line->color.g, line->color.b);

    float const jitter = line->jitterScale * line->width;
    if (line->texture == nullptr)
    {
        // Start, the Count - 1 jittered interior points and End as one line strip. x87: the x
        // product stays double into its sum; y and z are rounded to float first.
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DDisable(WIN3D_BLEND);
        Win3DBegin(WIN3D_LINE_STRIP);
        Win3DVertex3f(line->start.x, line->start.y, line->start.z);
        for (int index = 1; index < count; ++index)
        {
            double const scale = (double)index;
            float const stepY = (float)(unit.y * scale);
            float const stepZ = (float)(unit.z * scale);
            Vector const onLine = {
                (float)(unit.x * scale + line->start.x),
                stepY + line->start.y,
                stepZ + line->start.z};
            Vector point;
            FuzzyJitter(&point, &onLine, jitter);
            Win3DVertex3f(point.x, point.y, point.z);
        }
        Win3DVertex3f(line->end.x, line->end.y, line->end.z);
        Win3DEnd();
        return;
    }

    // Frame 0 of the texture, additive blend.
    Vector cur = {line->start.x, line->start.y, line->start.z};
    unsigned long frame[5];
    DALib::g_TextureLib->GetTextureFrame(line->texture, 0, frame);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    for (int index = 1; index <= count; ++index)
    {
        // The last point is End itself, the others Start + Unit * i jittered.
        Vector next;
        if (index == count)
        {
            next = line->end;
        }
        else
        {
            Vector offset;
            Vector onLine;
            ScaleVec3(&offset.x, &unit.x, (float)index);
            Win3DVec3Add(&onLine, &line->start, &offset);
            FuzzyJitter(&next, &onLine, jitter);
        }

        // The side direction (Next - Cur) x (Eye - Cur).
        Vector toEye;
        Vector segment;
        Vector side;
        Win3DVec3Sub(&toEye, &line->eyePos, &cur);
        Win3DVec3Sub(&segment, &next, &cur);
        FuzzyCross(&side, &segment, &toEye);

        // The midpoint, and the side rescaled to half of |Mid - Cur| (0.5 as a double).
        Vector half;
        Vector halfScaled;
        Vector mid;
        Vector fromCur;
        Win3DVec3Sub(&half, &next, &cur);
        ScaleVec3(&halfScaled.x, &half.x, 0.5f);
        Win3DVec3Add(&mid, &cur, &halfScaled);
        Win3DVec3Sub(&fromCur, &mid, &cur);
        FuzzyRescale(&side, (float)(FuzzyInlineLength(&fromCur) * 0.5));

        // Along = (Cur - Mid) * 1.25, Side * 1.25 * sideScale.
        Vector back;
        Win3DVec3Sub(&back, &cur, &mid);
        Vector const along = {back.x * FUZZY_LINE_QUAD_SCALE, back.y * FUZZY_LINE_QUAD_SCALE,
                              back.z * FUZZY_LINE_QUAD_SCALE};
        float const sideWide[3] = {side.x * FUZZY_LINE_QUAD_SCALE, side.y * FUZZY_LINE_QUAD_SCALE,
                                   side.z * FUZZY_LINE_QUAD_SCALE};
        Vector const sideQuad = {sideWide[0] * line->sideScale, sideWide[1] * line->sideScale,
                                 sideWide[2] * line->sideScale};

        FuzzyEmitQuad(frame[0], &mid, &along, &sideQuad);

        cur = next;
    }
}

void Win3DDrawFuzzyArc(Win3DFuzzyLine const* line)
{
    // FUN_004231f0.
    Vector fromCentre;
    Vector toEnd;
    Win3DVec3Sub(&fromCentre, &line->start, &line->control);
    Win3DVec3Sub(&toEnd, &line->end, &line->control);

    // Either radius below 0.001 (compared with the unrounded root) draws nothing.
    double const radiusExt = FuzzyInlineLength(&fromCentre);
    float const radius = (float)radiusExt;
    if (radiusExt < 0.001)
        return;
    if (FuzzyInlineLength(&toEnd) < 0.001)
        return;

    // ToEnd rescaled to the start radius.
    float const jitter = line->jitterScale * line->width;
    FuzzyRescale(&toEnd, radius);

    // The swept angle. The cosine is compared unrounded with -1.0f and then, rounded, with 1.0f;
    // NaN passes both.
    float const radiusSq = radius * radius;
    double const cosineExt = ((double)toEnd.z * fromCentre.z +
                              (double)toEnd.y * fromCentre.y +
                              (double)toEnd.x * fromCentre.x) /
                             radiusSq;
    float cosine = (float)cosineExt;
    if (cosineExt < -1.0)
        cosine = -1.0f;
    else if (cosine > 1.0f)
        cosine = 1.0f;
    float const angle = (float)acos((double)cosine);

    // The angle one chord of Width subtends, acos(1 - W^2 / (2 R^2)), clamped on the float.
    double const width = line->width;
    float chordCosine = (float)(
        1.0 - width * width / ((double)radiusSq + radiusSq));
    if (chordCosine < -1.0f)
        chordCosine = -1.0f;
    else if (chordCosine > 1.0f)
        chordCosine = 1.0f;

    int const count = (int)(
        floor((double)angle / acos((double)chordCosine)) + 1.0);
    float const step = (float)((double)angle / count);

    Vector axis;
    FuzzyCross(&axis, &fromCentre, &toEnd);

    Vector const source = {fromCentre.x, fromCentre.y, fromCentre.z};

    if (line->texture == nullptr)
    {
        // Start, the Count - 1 rotated and jittered interior points, and Control + ToEnd as a
        // line strip.
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DDisable(WIN3D_BLEND);
        Win3DColor3f(line->color.r, line->color.g, line->color.b);
        Win3DBegin(WIN3D_LINE_STRIP);
        Win3DVertex3f(line->start.x, line->start.y, line->start.z);
        for (int index = 1; index < count; ++index)
        {
            // x87: the half angle stays double; the axis length is the inline
            // (x*x + z*z) + y*y root.
            double const halfAngle = (double)index * step * 0.5f;
            double const axisLength = sqrt((double)axis.x * axis.x +
                                           (double)axis.z * axis.z +
                                           (double)axis.y * axis.y);
            Quaternion rotation;
            rotation.w = (float)cos(halfAngle);
            Vector vec;
            ScaleVec3(&vec.x, &axis.x, (float)(sin(halfAngle) / axisLength));
            rotation.x = vec.x;
            rotation.y = vec.y;
            rotation.z = vec.z;

            // Through DAT_006679d8 directly.
            Matrix mat;
            TransformMathEngine()->QuaternionToMatrix(mat, rotation);
            Vector rotated;
            TransformMathEngine()->TransformMatrix(rotated, mat, source);

            Vector const onArc = {rotated.x + line->control.x, rotated.y + line->control.y,
                                  rotated.z + line->control.z};
            Vector point;
            FuzzyJitter(&point, &onArc, jitter);
            Win3DVertex3f(point.x, point.y, point.z);
        }
        Win3DVertex3f(toEnd.x + line->control.x, toEnd.y + line->control.y,
                      toEnd.z + line->control.z);
        Win3DEnd();
        return;
    }

    // Frame 0 of the texture, additive blend. No colour is set on this path.
    Vector cur = {line->start.x, line->start.y, line->start.z};
    unsigned long frame[5];
    DALib::g_TextureLib->GetTextureFrame(line->texture, 0, frame);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    for (int index = 1; index <= count; ++index)
    {
        Vector next;
        if (index == count)
        {
            Win3DVec3Add(&next, &line->control, &toEnd);
        }
        else
        {
            // x87: the sine is of the unrounded half angle, the cosine of the rounded float.
            double const halfAngleExt = (double)index * step * 0.5f;
            float const halfAngle = (float)halfAngleExt;
            float const sine = (float)sin(halfAngleExt);
            Quaternion rotation;
            rotation.w = (float)cos((double)halfAngle);
            Vector vec;
            ScaleVec3(&vec.x, &axis.x, (float)(sine / FuzzyVecLength(&axis)));
            rotation.x = vec.x;
            rotation.y = vec.y;
            rotation.z = vec.z;

            Matrix mat;
            TransformMathEngine()->QuaternionToMatrix(mat, rotation);
            Vector rotated;
            Win3DTransformByMatrix(rotated, mat, source);
            Vector const rotatedXyz = {rotated.x, rotated.y, rotated.z};
            Vector onArc;
            Win3DVec3Add(&onArc, &line->control, &rotatedXyz);
            FuzzyJitter(&next, &onArc, jitter);
        }

        Vector toEye;
        Vector segment;
        Vector side;
        Win3DVec3Sub(&toEye, &line->eyePos, &cur);
        Win3DVec3Sub(&segment, &next, &cur);
        FuzzyCross(&side, &segment, &toEye);

        // The side rescaled to |Mid - Cur| (no halving here, unlike the straight drawer).
        Vector half;
        Vector halfScaled;
        Vector mid;
        Vector fromCur;
        Win3DVec3Sub(&half, &next, &cur);
        ScaleVec3(&halfScaled.x, &half.x, 0.5f);
        Win3DVec3Add(&mid, &halfScaled, &cur);
        Win3DVec3Sub(&fromCur, &mid, &cur);
        FuzzyRescale(&side, (float)FuzzyInlineLength(&fromCur));

        // Along = (Cur - Mid) * 1.2, Side * 1.2 (no sideScale).
        Vector back;
        Win3DVec3Sub(&back, &cur, &mid);
        Vector const along = {back.x * FUZZY_ARC_QUAD_SCALE, back.y * FUZZY_ARC_QUAD_SCALE,
                              back.z * FUZZY_ARC_QUAD_SCALE};
        Vector const sideQuad = {side.x * FUZZY_ARC_QUAD_SCALE, side.y * FUZZY_ARC_QUAD_SCALE,
                                 side.z * FUZZY_ARC_QUAD_SCALE};

        FuzzyEmitQuad(frame[0], &mid, &along, &sideQuad);

        cur = next;
    }
}

void Win3DTransformByMatrix(Vector& out, Matrix const& mat, Vector const& source)
{
    // FUN_00423b90
    if (g_TransformMathEngine == nullptr)
        g_TransformMathEngine = Acquire3DMathEngine();
    Vector result;
    g_TransformMathEngine->TransformMatrix(result, mat, source);
    out = result;
}

// FUN_00564f90 lies outside this file's address range (0x004213d0..0x00423be0), next to the
// Pages / image functions at 0x00565010..; its retail source file is not known.
void ClearWin3DBuffersToColor(unsigned char const* rgba)
{
    // FUN_00564f90. Each byte times the double 1/255, rounded to float.
    double const scale = 1.0 / 255.0;
    Win3DSetPipelineClearColor((float)(rgba[0] * scale), (float)(rgba[1] * scale),
                               (float)(rgba[2] * scale), (float)(rgba[3] * scale));
    ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
}
