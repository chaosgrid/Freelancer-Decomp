// IRenderPipeline and the interfaces under it (IRPDraw, IRPIndexBuffer, IRPVertexBuffer,
// IRPTexture, ...): the Direct3D renderer interface of the game, in its D3D8-numbered form.
//
// Implemented by rp8.dll; RP9.dll is the Direct3D 9 mirror (same IIDs, same default section) that
// translates the D3D8 values to Direct3D 9 calls (docs/re/rp9.md).
//
// Retail: rp8.dll, IRenderPipeline.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h" // Transform
#include "SDK/D3D8Min.h"

#include <cstddef>

// IRPTexture parameter types: the FileSystem interface is declared in readfile.h, the image
// info record is the DirectX 8.1 SDK's D3DXIMAGE_INFO (d3dx8tex.h).
struct IFileSystem;
struct _D3DXIMAGE_INFO;


// RP8-only names. IIDs are Iids::* (dacom_iids.h); IAggregateComponent is in dacom.h.

static const char g_Rp8ComponentName[] = "DirectX8";
static const char g_Rp8DefaultSection[] = "RenderPipeline";
// RP9.dll: the Direct3D 9 mirror of RP8 (same IIDs, same default section). See docs/re/rp9.md.
static const char g_Rp9ComponentName[] = "DirectX9";


// The C++ type is IRenderPipeline (DALib exports ?Pipeline@DALib@@3PAUIRenderPipeline@@A);
// its IID string is "1.11_IRenderPipeline8B" (Iids::g_RenderPipeline8B), queried at DALib
// 065c12e8. "8B" is the IID's version suffix, not part of the type name.
struct IRenderPipeline : IDAComponent
{
    // slot 3
    virtual Genresult DACOM_API Startup(const char* sectionName) = 0;
    // slot 4 FUN_06d07aa8
    virtual Genresult DACOM_API ShutdownPipeline() = 0;
    // slot 5 FUN_06d081c2
    virtual Genresult DACOM_API SetPipelineState(int id, int value) = 0;
    // slot 6 FUN_06d0823e
    virtual Genresult DACOM_API GetPipelineState(int id, int* out) = 0;
    // slot 7 FUN_06d082d1
    virtual Genresult DACOM_API GetDeviceInfo(void* out520) = 0;
    // slot 8 FUN_06d083d2
    virtual Genresult DACOM_API QueryDeviceAbility(unsigned int index, unsigned long* out) = 0;
    // slot 9 FUN_06d08461
    virtual Genresult DACOM_API GetDisplayModeCount(unsigned int* out) = 0;
    // slot 10 FUN_06d084f2
    virtual Genresult DACOM_API GetDisplayModeEnum(unsigned int index, void* out) = 0;
    // slot 11 FUN_06d0869d
    virtual Genresult DACOM_API SelectMode(int* mode, unsigned int* outIndex) = 0;
    // slot 12 FUN_06d08811
    virtual Genresult DACOM_API CreateBuffers(HWND hwnd, int* mode, int* outMode) = 0;
    // slot 13 LAB_06d098f3
    virtual Genresult DACOM_API GetModeBlob(unsigned long* outAdapter, void* outMode10Dwords) = 0;
    // slot 14 FUN_06d09982
    virtual Genresult DACOM_API DestroyGPUResources() = 0;
    // slot 15 FUN_06d09b4c RET 0xC
    virtual Genresult DACOM_API ClearBuffers(unsigned long flags, const void* rects) = 0;
    // slot 16 FUN_06d09d28
    virtual Genresult DACOM_API SwapBuffers() = 0;
    // slot 17 FUN_06d09f96 RET 0x8
    virtual Genresult DACOM_API LockBuffer(void* out) = 0;
    // slot 18 FUN_06d0a6c1
    virtual Genresult DACOM_API UnlockBuffer() = 0;
    // slot 19 FUN_06d0a7ec RET 0xC — this + Out + unread Unused (body never
    // touches the second stack dword; every retail caller still pushes it).
    virtual Genresult DACOM_API GetBufferInterface(void* out, void* unused) = 0;
    // slot 20 FUN_06d0a863
    virtual Genresult DACOM_API GetDeviceStats(void* out) = 0;
    // slot 21 FUN_06d0a8d0 RET 0x14
    virtual Genresult DACOM_API SetViewportRect(int x, int y, int w, int h) = 0;
    // slot 22 FUN_06d0aabc RET 0x14
    virtual Genresult DACOM_API GetViewportRect(int* outX, int* outY, int* outW, int* outH) = 0;
    // slot 23 FUN_06d0abb2
    virtual Genresult DACOM_API SetDepthRange(float minZ, float maxZ) = 0;
    // slot 24 FUN_06d0aca6
    virtual Genresult DACOM_API GetDepthRange(float* outMinZ, float* outMaxZ) = 0;
    // slot 25 FUN_06d0ad7d RET 0x18
    virtual Genresult DACOM_API SetWindow(HWND hwnd, int x, int y, int w, int h) = 0;
    // slot 26 FUN_06d0ae23
    virtual Genresult DACOM_API GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                          int* outH) = 0;
    // slot 27 FUN_06d0b09d
    virtual Genresult DACOM_API SetWorld(const Transform* m12) = 0;
    // slot 28 FUN_06d0b3dd RET 0x8
    virtual Genresult DACOM_API GetWorld(Transform* out12) = 0;
    // slot 29 FUN_06d0b607 RET 0x8
    virtual Genresult DACOM_API SetView(const Transform* m12) = 0;
    // slot 30 FUN_06d0b939 RET 0x8
    virtual Genresult DACOM_API GetView(Transform* out12) = 0;
    // slot 31 FUN_06d0bb58
    virtual Genresult DACOM_API SetModelview(const Transform* m12) = 0;
    // slot 32 FUN_06d0bf39 RET 0x8
    virtual Genresult DACOM_API GetModelview(Transform* out12) = 0;
    // slot 33 FUN_06d0c29e RET 0x8
    virtual Genresult DACOM_API SetProjection(const float* m16) = 0;
    // slot 34 FUN_06d0c438
    virtual Genresult DACOM_API GetProjection(float* out16) = 0;
    // slot 35 FUN_06d0c57c
    virtual Genresult DACOM_API SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                          float atZ, float upX, float upY, float upZ) = 0;
    // slot 36 FUN_06d0c9c2
    virtual Genresult DACOM_API SetOrtho(float left, float right, float bottom, float top,
                                         float nearPlane, float farPlane) = 0;
    // slot 37 FUN_06d0cb25
    virtual Genresult DACOM_API SetPerspective(float fovDeg, float aspect, float nearPlane,
                                             float farPlane) = 0;
    // slot 38 FUN_06d0ce57 RET 0xC
    virtual Genresult DACOM_API SetLight(void* handle, const D3DLIGHT8* light) = 0;
    // slot 39 FUN_06d0cf9c RET 0x8
    virtual Genresult DACOM_API DestroyLight(void* handle) = 0;
    // slot 40 FUN_06d0d044
    virtual Genresult DACOM_API GetLight(void* handle, D3DLIGHT8* outLight) = 0;
    // slot 41 FUN_06d0d0d7
    virtual Genresult DACOM_API SetLightEnable(void* handle, int enable) = 0;
    // slot 42 FUN_06d0d157
    virtual Genresult DACOM_API GetLightEnable(void* handle, int* outEnable) = 0;
    // slot 43 FUN_06d0d1dc
    virtual Genresult DACOM_API SetMaterial(const D3DMATERIAL8* material) = 0;
    // slot 44 FUN_06d0d310
    virtual Genresult DACOM_API GetMaterial(D3DMATERIAL8* material) = 0;
    // slot 45 FUN_06d0d628
    virtual Genresult DACOM_API CreateTexture(int width, int height, unsigned int* format,
                                              unsigned int levels, unsigned int flags,
                                              void** outHandle) = 0;
    // slot 46 FUN_06d0d997
    virtual Genresult DACOM_API DestroyTexture(void* handle) = 0;
    // slot 47 FUN_06d0dc51
    virtual Genresult DACOM_API IsTexture(void* handle) = 0;
    // slot 48 FUN_06d0dce3
    virtual Genresult DACOM_API LockTexture(void* handle, int level, unsigned long* out) = 0;
    // slot 49 FUN_06d0e1af
    virtual Genresult DACOM_API UnlockTexture(void* handle, int level) = 0;
    // slot 50 FUN_06d0e3d9 RET 0xC
    virtual Genresult DACOM_API GetTextureFormat(void* handle, int* outFormat) = 0;
    // slot 51 FUN_06d0e6d4 RET 0x14 -- four arguments, not three. 06d0e972/06d0e97a write the
    // width and the height, 06d0e9b1/06d0e9e4 write the level count (6 for a cube texture).
    virtual Genresult DACOM_API GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                              int* outLevels) = 0;
    // slot 52 FUN_06d0ea0b RET 0x10 — this + Handle + two unread stack dwords.
    virtual Genresult DACOM_API GetTextureInterface(void* handle, void* unusedA,
                                                    void* unusedB) = 0;
    // slot 53 FUN_06d0ea78
    virtual Genresult DACOM_API SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                                    unsigned int pitch, unsigned int* srcFormat,
                                                    const void* pixels, void* a, void* b) = 0;
    // slot 54 FUN_06d0f1bc. No retail ABI: retail is RET 0x34 (this + 12 dwords), but only the
    // two (Handle, Level) pairs are read; the two untouched 4-dword runs after each pair
    // (RECTs by value) go unused because FUN_06d2fd77 =
    // D3DXLoadSurfaceFromSurface(pDest, 0, 0, pSrc, 0, 0, D3DX_FILTER_POINT, 0) is always
    // called with null rects. No caller of this slot exists in any module, so the RECT
    // parameters are not declared. The first pair is the destination.
    // arity-ok: decl width 0x14 vs retail RET 0x34 is intentional (see above).
    virtual Genresult DACOM_API BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel) = 0;
    // slot 55 FUN_06d0f698 RET 0x10 — this + Handle + two unread stack dwords.
    virtual Genresult DACOM_API SetRenderTarget(void* handle, void* unusedA,
                                                void* unusedB) = 0;
    // slot 56 FUN_06d0f70f
    virtual Genresult DACOM_API GetRenderTarget(void* handle) = 0;
    // slot 57 FUN_06d0f786
    virtual Genresult DACOM_API BeginScene() = 0;
    // slot 58 FUN_06d0f8b5
    virtual Genresult DACOM_API EndScene() = 0;
    // slot 59 FUN_06d0f9e4
    virtual Genresult DACOM_API ResetRenderStatesToDefaults() = 0;
    // slot 60 FUN_06d0fa68
    virtual Genresult DACOM_API SetRenderState(D3DRENDERSTATETYPE state, int value) = 0;
    // slot 61 FUN_06d0fb44
    virtual Genresult DACOM_API GetRenderState(D3DRENDERSTATETYPE state, int* out) = 0;
    // slot 62 FUN_06d0fbcf
    virtual Genresult DACOM_API SetTextureStageState(int stage, int type, int value) = 0;
    // slot 63 FUN_06d0fcd5
    virtual Genresult DACOM_API GetTextureStageState(int stage, int type, int* out) = 0;
    // slot 64 FUN_06d0fdd2
    virtual Genresult DACOM_API SetTextureStageTransform(int stage, const float* matrix16) = 0;
    // slot 65 FUN_06d0ff7d
    virtual Genresult DACOM_API GetTextureStageTransform(int stage, float* outMatrix16) = 0;
    // slot 66 FUN_06d100d3
    virtual Genresult DACOM_API SetTextureStageTexture(int stage, void* handle) = 0;
    // slot 67 FUN_06d10247
    virtual Genresult DACOM_API GetTextureStageTexture(int stage, void** outHandle) = 0;
    // slot 68 FUN_06d10322
    virtual Genresult DACOM_API VerifyState() = 0;
    // slot 69 FUN_06d1067f RET 0x18
    virtual Genresult DACOM_API DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                              unsigned int count, void* unused) = 0;
    // slot 70 FUN_06d1097d RET 0x20: this plus seven arguments, the last unread by the callee
    // (as slot 72's). Freelancer.exe pushes all eight.
    virtual Genresult DACOM_API DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                       const void* verts, unsigned int vertCount,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    // slot 71 FUN_06d10c89 RET 0x18
    virtual Genresult DACOM_API DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                                unsigned int count, void* unused) = 0;
    // slot 72 FUN_06d10e4b RET 0x20: this plus seven arguments. The last is never read but
    // the callee pops it and every retail caller (shading.dll) pushes it.
    virtual Genresult DACOM_API DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                       unsigned int baseVertex, unsigned int numVerts,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    // slot 73 FUN_06d0ccb2
    virtual Genresult DACOM_API AddLight(void* handle) = 0;
    // slot 74 FUN_06d0cd32
    virtual Genresult DACOM_API RemoveLight(void* handle) = 0;
    // slot 75 FUN_06d0cddb. Handle is the light handle: it keys the same light tree
    // (DAT_06d728cc) that AddLight / RemoveLight / SetLightEnable / DestroyLight insert into
    // and erase from by the raw handle value (Ghidra's `uint` typing is an artifact).
    virtual Genresult DACOM_API UpdateLight(void* handle) = 0;
    // slot 76 FUN_06d0af55
    virtual Genresult DACOM_API SetWorldN(int worldIndex, const Transform* m12) = 0;
};

// The source-vertex descriptor IVertexBufferManager::CopyVertexData (slot 8) takes as its third
// argument: retail rp8.dll FUN_06d1f040's param_3. 0x70 bytes -- a flags word, five 0x14-byte
// streams and the source FVF with its vertex count. The client builders write every dword of it
// (freelancer.exe FUN_0051feb0 for the asteroid field, FUN_00406510 for the part cache, both
// with Flags 2 and Count in each stream); RP8's converters read Flags, srcFvf and each stream's
// Base / Stride / indexArray (the generic fallbacks also a texcoord stream's byteSize), never a
// stream's Count or the trailing srcCount.
struct RpVertexStream
{
    const unsigned char* base;       // +0x00
    unsigned int byteSize;           // +0x04  bytes of the element (0xc position, 4 colour, ...)
    unsigned int stride;             // +0x08  bytes between two vertices of this stream
    const unsigned long* indexArray; // +0x0c  one DWORD per vertex when Flags & 4 (indexed)
    unsigned int count;              // +0x10  vertices in the stream
};

enum RpVertexSrcFlags
{
    RP_VERTEX_SRC_INTERLEAVED = 2, // RpVertexSrcDesc::Flags: interleaved source
    RP_VERTEX_SRC_INDEXED = 4      // RpVertexSrcDesc::Flags: indexed (family B)
};

struct RpVertexSrcDesc
{
    unsigned int flags;              // +0x00  RpVertexSrcFlags
    RpVertexStream position;        // +0x04
    RpVertexStream normal;          // +0x18
    RpVertexStream diffuse;         // +0x2c
    RpVertexStream tex[2];          // +0x40 / +0x54  texcoord sets 0 and 1
    unsigned int srcFvf;             // +0x68
    unsigned int srcCount;           // +0x6c
};

static_assert(sizeof(RpVertexStream) == 0x14, "FRpVertexStream is 0x14 bytes");
static_assert(sizeof(RpVertexSrcDesc) == 0x70, "FRpVertexSrcDesc is 0x70 bytes");
static_assert(offsetof(RpVertexSrcDesc, normal) == 0x18, "FRpVertexSrcDesc +0x18 normal");
static_assert(offsetof(RpVertexSrcDesc, diffuse) == 0x2c, "FRpVertexSrcDesc +0x2c diffuse");
static_assert(offsetof(RpVertexSrcDesc, tex) == 0x40, "FRpVertexSrcDesc +0x40 texcoords");
static_assert(offsetof(RpVertexSrcDesc, srcFvf) == 0x68, "FRpVertexSrcDesc +0x68 source FVF");

// Borrowed vertex-buffer handle and draw offset.
struct VBListing
{
    void* vertexBuffer;
    unsigned long fvf;
    unsigned long baseVertex;
};

// RP8 writes the listing and locked memory; materials borrow the listing prefix.
struct VertexMemoryLock
{
    VBListing listing;
    void* vertices;
};
static_assert(sizeof(VBListing) == 0xC, "vertex listing three words");
static_assert(offsetof(VertexMemoryLock, vertices) == 0xC, "vertex memory after listing");
static_assert(sizeof(VertexMemoryLock) == 0x10, "vertex memory lock four words");

struct IVertexBufferManager : IDAComponent
{
    // slot 3 FUN_06d11354 RET 0x14: four dwords, none read (`return 0`); declared to width.
    virtual Genresult DACOM_API VBMgrInit(void* a, void* b, void* c, void* d) = 0;
    // slot 4 FUN_06d1135d
    virtual Genresult DACOM_API VBMgrReleaseAll() = 0;
    // slot 5 FUN_06d114ea RET 0x10
    virtual Genresult DACOM_API LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out) = 0;
    // slot 6 FUN_06d11877 RET 0x8
    virtual Genresult DACOM_API UnlockVertexMemory(VertexMemoryLock* out) = 0;
    // slot 7 FUN_06d118bc return 0xFFFFFFF9
    virtual Genresult DACOM_API UnsupportedManagerOperation() = 0;
    // slot 8 FUN_06d114c5 RET 0x18
    virtual Genresult DACOM_API CopyVertexData(void* dest, unsigned int fvf,
                                              const RpVertexSrcDesc* source,
                                              unsigned int startVertex, unsigned int count) = 0;
};

struct IRPDraw : IDAComponent
{
    // slot 3 FUN_06d111e1 RET 0x18
    virtual Genresult DACOM_API DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                     unsigned int numVertices,
                                                     unsigned int startIndex,
                                                     unsigned int count) = 0;
};

// Flags of IRPVertexBuffer::CreateVB / IRPIndexBuffer::CreateIB (rp8.dll FUN_06d118c8,
// FUN_06d12d4e).
enum RpBufferCreateFlags
{
    RP_BUFFER_DYNAMIC = 1,            // D3DUSAGE_DYNAMIC (CreateVB: the per-FVF pooled buffer)
    RP_BUFFER_SOFTWARE_PROCESSING = 2  // D3DUSAGE_SOFTWAREPROCESSING
};

struct IRPIndexBuffer : IDAComponent
{
    // slot 3 FUN_06d12d4e RET 0x10: three dwords. The body reads only the first two; the
    // trailing one mirrors CreateVB's Flags and is ignored on the index path.
    virtual Genresult DACOM_API CreateIB(unsigned int count, unsigned int** out,
                                         unsigned int flags) = 0;
    // slot 4 FUN_06d13002. The argument is a pointer to the caller's handle: the body compares
    // [Handle] against -1 and writes 0 back through it.
    virtual Genresult DACOM_API DestroyIB(void** handle) = 0;
    // slot 5 FUN_06d131b2
    virtual Genresult DACOM_API ResizeIB(void* handle, unsigned int count) = 0;
    // slot 6 FUN_06d13847 RET 0x14
    virtual Genresult DACOM_API CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData, unsigned int count) = 0;
    // slot 7 FUN_06d134ec — Handle==-1 resolves to ADDRESS this+0x140 (inline scratch
    // FRp8Ib at object+0x14C created in create_buffers), not a dereference of *(this+0x140).
    virtual Genresult DACOM_API LockIB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    // slot 8 FUN_06d13794
    virtual Genresult DACOM_API UnlockIB(void* handle) = 0;
    // slot 9 FUN_06d13bce RET 0x14, select_ib() by its FDUMP text. Reads the handle and a
    // scalar it caches at this+0x12C (+8 buffer, +0xC this value, bit 1 of +0x10 dirty):
    // D3D8 SetIndices(pIndexData, BaseVertexIndex). Arguments 3 and 4 are never read;
    // Deformable2 pushes zeros for them.
    virtual Genresult DACOM_API SelectIB(void* handle, unsigned int baseVertexIndex,
                                         unsigned int unused3, unsigned int unused4) = 0;
    // slot 10 FUN_06d13d23 RET 0xC: the second dword is an out-param ([buffer+0x18]);
    // returns GR_OK, or 0x80004005 when it cannot.
    virtual Genresult DACOM_API GetIBCapacity(void* handle, unsigned int* outCapacity) = 0;
    // slot 11 FUN_06d13b69
    virtual Genresult DACOM_API IsIBValid(void* handle) = 0;
};

struct IRPVertexBuffer : IDAComponent
{
    // slot 3 FUN_06d118c8 RET 0x14
    virtual Genresult DACOM_API CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                         unsigned int flags) = 0;
    // slot 4 FUN_06d11db3 -- as DestroyIB: a pointer to the caller's handle, zeroed.
    virtual Genresult DACOM_API DestroyVB(void** handle) = 0;
    // slot 5 FUN_06d11f78
    virtual Genresult DACOM_API ResizeVB(void* handle, unsigned int fvf, unsigned int count) = 0;
    // slot 6 FUN_06d1228c RET 0x18
    virtual Genresult DACOM_API CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* srcData, unsigned int startVertex, unsigned int count) = 0;
    // slot 7 FUN_06d126bb RET 0x14
    virtual Genresult DACOM_API LockVB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    // slot 8 FUN_06d12a8b
    virtual Genresult DACOM_API UnlockVB(void* handle) = 0;
    // slot 9 FUN_06d12b30 RET 0x8 -- one explicit dword, unread; the body is
    // `return 0xFFFFFFF9` ("unsupported"). Nothing in the tree calls it.
    virtual Genresult DACOM_API UnsupportedVertexBufferOperation(void* handle) = 0;
    // slot 10 FUN_06d12b9d RET 0x8
    virtual Genresult DACOM_API SelectVB(void* handle) = 0;
    // slot 11 FUN_06d12cdc RET 0x10
    virtual Genresult DACOM_API GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount) = 0;
    // slot 12 FUN_06d12b3c
    virtual Genresult DACOM_API IsVBValid(void* handle) = 0;
};

// Slot order from rp8.dll's IGammaControl vtables (.rdata:06d5e200 and 06d5e540, identical
// from slot 3 on). The only exe caller FUN_00424510 calls slot 6 with one byte and slot 3 with
// (7, gamma, 0, 1.0f, 0).
// IGammaControl channel selector (rp8.dll FUN_06d153e6, FUN_06d1560c, FUN_06d15757).
enum RpGammaChannel
{
    RP_GAMMA_RED = 1,
    RP_GAMMA_GREEN = 2,
    RP_GAMMA_BLUE = 4
};

struct IGammaControl : IDAComponent
{
    // slot 3 FUN_06d153e6, RET 0x18: a channel bitmask (bit0 red, bit1 green, bit2 blue) and
    // four floats driving value = clamp(Brightness + pow(Contrast*x + Bias, 1/Gamma), 0, 1)
    // for x = i/255, i in [0,256).
    virtual Genresult DACOM_API SetGammaFunction(unsigned int channelMask, float gamma,
                                                 float brightness, float contrast,
                                                 float bias) = 0;
    // slot 4 FUN_06d1560c. ChannelMask selects exactly one channel (1/2/4); RampData points at
    // that channel's 256 WORD source values.
    virtual Genresult DACOM_API SetGammaRamp(unsigned int channelMask,
                                             const unsigned short* rampData) = 0;
    // slot 5 FUN_06d15757. Channel selects exactly one channel (1/2/4); OutRamp receives that
    // channel's 256 WORD values.
    virtual Genresult DACOM_API GetGammaRamp(unsigned int channel, unsigned short* outRamp) = 0;
    // slot 6 FUN_06d1535d. One byte argument (only bit0 is read).
    virtual Genresult DACOM_API SetGammaEnable(unsigned char enable) = 0;
    // slot 7 FUN_06d153a4. No arguments: the state is the return code (GR_OK enabled,
    // GR_GENERIC not enabled, 0xFFFFFFFD unsupported).
    virtual Genresult DACOM_API GetGammaEnable() = 0;
};

struct IRPTexture : IDAComponent
{
    // slot 3 FUN_06d13d70 (RET 0xc: this + 2 args). ParentFileSystem != 0 -> FDUMP warning
    // "IFilesystem parent not yet supported" and GR_INVALID_PARMS (06d13de8); FileName == 0 ->
    // "filename not specified" and GR_INVALID_PARMS (06d13e47). FileName is a char path
    // (strrchr '.' at 06d13ebb). Freelancer.exe FUN_00425170 calls it as (0, path) (00425254).
    virtual Genresult DACOM_API PrintScreen(void* parentFileSystem, const char* fileName) = 0;
    // slot 4 FUN_06d148d4 RET 0x10: opens FileName through FileSystem (+0x7C with a
    // "FileSystem" descriptor), maps it (+0x3C/+0x40) and decodes the view with
    // D3DXCreateTextureFromFileInMemory; *OutHandle receives the texture handle.
    virtual Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                            void** outHandle) = 0;
    // slot 5 FUN_06d1455e RET 0x14: Level is the mip level of a 2D handle or the cube face of a
    // cube handle (get_subsurface); SrcSize/SrcData are an encoded image in memory, loaded into
    // that subsurface with D3DXLoadSurfaceFromFileInMemory (06d147f6 pushes param_5 as pSrcData
    // and param_4 as SrcDataSize).
    virtual Genresult DACOM_API LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                                const void* srcData) = 0;
    // slot 6 FUN_06d152e4 RET 0x10: D3DXGetImageInfoFromFileInMemory(SrcData, SrcSize, Info).
    // Shading's load_dds_mips (06ebfe74) calls it and then compares Info.ImageFileFormat with 4
    // (D3DXIFF_DDS).
    virtual Genresult DACOM_API GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                             const void* srcData) = 0;
    // slot 7 FUN_06d14dd7 RET 0x10: load_texture for a cube map (TEXTURE_CUBEMAPS ability,
    // D3DXCreateCubeTextureFromFileInMemory). Shading 06ec0399 calls it as
    // (FileSystem, "CUBE", OutHandle).
    virtual Genresult DACOM_API LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                            void** outHandle) = 0;
};
