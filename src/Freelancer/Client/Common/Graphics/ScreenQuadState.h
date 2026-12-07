// The screen-quad batcher: collects 2D quads per material key and flushes them to the render
// pipeline in batches.
//
// A std::map holds one batch container per material-list key, each with free, live and current
// node lists (nodes are pooled); a flush recycles the live nodes of the one container it is
// asked for. The flush locks vertex memory through IVertexBufferManager (an FVF pool, never a
// vertex buffer created mid-scene) and the index buffer as a scratch lock. The clip rectangle
// and scales come from the camera; the 3D math engine is used lazily for TransformXform.
//
// Retail: freelancer.exe, the screen-quad cluster (00402d30..004032a0).

#pragma once

// Retail state: DAT_00616474 is the material-list key (FUN_00402d30; a change nulls
// DAT_00616498); DAT_00616494 the lazy 3DMathEngine (FUN_005b73e0); DAT_00616478 the std::map of
// batch containers; DAT_00616498 the container of the current key (free@+0 / live@+0xc /
// current@+0x18), found or inserted by FUN_00402f40; the nodes are 0x28 bytes, pooled by
// FUN_00402ed0. A flush recycles live to free with FUN_00404d90 and FUN_00404580. The CPU
// record grows by count + 0x21 (FUN_004d5410 / FUN_004038f0). The camera supplies the clip
// rect and scales (vtable +0x14 / +0x20 / +0x2c / +0x30).

struct IRenderPipeline;
struct CSpaceCamera;

// 11 floats / 0x2C — FUN_004038f0 / FUN_00404ce0 / FUN_004d5410 record layout.
struct ScreenQuadRecord
{
    float x0;       // +0x00
    float y0;       // +0x04
    float x1;       // +0x08
    float y1;       // +0x0c
    float DepthA;   // +0x10  (1 - scale*near); HUD bars use 1.0
    float DepthB;   // +0x14
    float u0;       // +0x18
    float v0;       // +0x1c
    float u1;       // +0x20
    float v1;       // +0x24
    // +0x28 packed ARGB, a raw dword: retail only ever moves it with MOV (the vertex expand
    // FUN_004042c0 included). Not a float:
    // in an x87 build (/arch:IA32) a float passed by value goes through FLD/FSTP, which
    // quiets a signalling NaN, and an opaque colour (A = 0xFF) with R in 0x80..0xBF is one --
    // its R would gain 0x40 (grey 0xFF808080 -> 0xFFC08080).
    unsigned ColorBits;
};

// The pipeline render-state saver retail keeps on the stack (FUN_00403ea0, FUN_00404720,
// FUN_00563af0, ...); the destructor FUN_00405840 (inlined at most sites, and run by the EH
// unwind funclets) writes the saved value back.
struct ScreenQuadRenderStateSaver
{
    IRenderPipeline* Pipe;
    int State;
    int Saved;

    ScreenQuadRenderStateSaver(IRenderPipeline* inPipe, int inState, int value);
    ~ScreenQuadRenderStateSaver();

    ScreenQuadRenderStateSaver(ScreenQuadRenderStateSaver const&) = delete;
    ScreenQuadRenderStateSaver& operator=(ScreenQuadRenderStateSaver const&) = delete;
};

// FUN_00404670 — 1D interval clip against [Lo, Hi), interpolating a paired attr.
int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span);

// FUN_00402d30 — DAT_00616474 material-list key. On change only DAT_00616498 is nulled; the
// previous key's container stays in the map with its queued nodes.
void ScreenQuadSetMaterialKey(unsigned long key);

// FUN_00402d50 — clear the whole container map (every node destroyed) + restore the default
// key, nulling DAT_00616498 only when the key changes.
void ScreenQuadResetDrawBatchCache();

// DAT_006101d8 -- the default texture frame {no texture, u0 0, v0 0, u1 1.0f, v1 1.0f} (.data,
// never written): a new container's key (FUN_00402f40 / FUN_00403ea0) and the frame the core
// bars and the IME background hand to FUN_00402e30.
extern unsigned long const g_ScreenQuadDefaultFrame[5];

// FUN_004038f0 (cdecl) -- a light's flare at Position through Cam: 0 when it is not in front of
// the near plane (depth z * 0.999) or both horizontal radii (size * near * x-scale-over-near /
// -depth) are below 1, otherwise 1 after up to two viewport-clipped squares (bulb, then glow;
// each only above one pixel and with a colour that is not black) in the current container's
// current node with its UV rect. Colours are RGB in 0..1. Sole caller: FUN_004fdda0.
struct ICamera;
struct ColorRGB;
class Vector;
unsigned char ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                                     ColorRGB const* glowColor, float bulbSize, float glowSize);

// The blend of a screen-quad batch (FUN_004042c0).
enum ScreenQuadBlend : int
{
    SCREEN_QUAD_BLEND_OPAQUE = 0,
    SCREEN_QUAD_BLEND_ONE_ONE = 1,
    SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA = 2,
};

// FUN_00402e30 (cdecl, returns the current node) -- the 5-dword texture frame (handle, then the
// u0 / v0 / u1 / v1 rect, as ITextureLibrary2 slot 22 fills it) copied into the container's key
// (+0x1c..+0x2c); the current node kept when its texture (+0x20) matches, otherwise with bFind
// the first live node that matches, otherwise a new node (FUN_00402ed0) appended to the live
// list with the texture, BlendMode and empty buffers. The records go in through
// ScreenQuadAppendRecord (retail's inline append into the returned node).
void ScreenQuadBeginBatchFrame(unsigned long const* frame, ScreenQuadBlend blendMode, bool find);

// The record append retail inlines into the callers of FUN_00402e30 (NumberString paint
// LAB_004137a0, FUN_004034a0): past the capacity a new block of count + 1 + 0x20 records --
// into the node FUN_00402e30 returned, i.e. the container's current node.
void ScreenQuadAppendRecord(ScreenQuadRecord const& record);

// FUN_004034a0 (cdecl) -- one icon square of Size (world units) around Position through Cam
// (FUN_00403350), in the current node with the container's UV rect: with |Angle| <= 1e-5 an
// axis-aligned record clipped to the viewport (FUN_00404670 on both axes), otherwise four
// rotated vertices, dropped whole when any falls outside the viewport. Argb is a D3DCOLOR. The
// sixth argument is never read. Sole caller: FUN_00559900 (Cam = &DAT_0067dbf8).
struct ICamera;
void ScreenQuadEnqueueIcon(ICamera* cam, float const* position, unsigned long argb, float size,
                           float angle, int unused);

// FUN_00403350 (cdecl) -- Position through the camera's view transform (slot 16, the
// TransformXform of DAT_00616494); culled (0) unless it lies in front of the near plane.
// OutInvDepth = -1 / z; the half extents are Size * near * x-/y-scale-over-near * InvDepth / 2
// (the vertical one made positive), culled again when the horizontal one is below 1; the centre
// is the viewport's (slot 5) plus the scaled camera-space x / y. Sole caller: FUN_004034a0.
unsigned char ScreenQuadProjectObjectExtent(ICamera* cam, float const* position, float size,
                                            float* outScreenX, float* outScreenY,
                                            float* outHalfW, float* outHalfH,
                                            float* outInvDepth);

// DAT_0061648c -- the "current list" key: -1, seeded by the static initializer LAB_00402c00
// (the PE image holds 0). FUN_00403ea0 compares its key argument against it; FUN_00404720 and
// callers whose own key global is -1 (DAT_00674980 core bars, DAT_00674f3c effects) end up on
// the list of the current material key.
extern unsigned long g_ScreenQuadCurrentListKey;

// FUN_00403ea0 (cdecl: pipeline, list key). Render states forced for 2D screen quads (three
// saved-and-restored states, then the DAT_005c7520 / 005c7540 / 005c7568 / 005c75a0 tables),
// then the nodes of ONE container drawn through FUN_004042c0 and moved to its free list: the
// current container (created on demand) when Key is g_ScreenQuadCurrentListKey, otherwise the
// map entry for Key when there is one. Then the material key goes back to the default.
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key);

// DAT_006101ec -- .data byte 1, never written: FUN_00404720 forces point filtering when set.
extern unsigned char g_BigImageTilePointFilter;

// FUN_00404720 (cdecl) -- the BigImageDrawTileFn callback the exe hands to ximage's BigImage
// (BigImageDesc::DrawTile, XImage.h): projection pushed and made 2D, the 2D screen-
// quad render states (five saved-and-restored, stage 0 filters saved and forced to point while
// DAT_006101ec is set), the tile queued on the "image" material list (blend 2) with the frame
// {TextureHandle, UvQuad[0], UvQuad[7], UvQuad[6], UvQuad[1]}, clipped to the surface, and when
// anything is left flushed at once through FUN_00403ea0. Nothing is null-checked.
void __cdecl ScreenQuadDrawBigImageTile(void* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad);
