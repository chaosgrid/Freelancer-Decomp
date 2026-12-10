// IRenderPipeline and the interfaces under it (IRPDraw, IRPIndexBuffer, IRPVertexBuffer,
// IRPTexture, ...): the Direct3D renderer interface of the game, in its D3D8-numbered form.
//
// Implemented by rp8.dll; RP9.dll is the Direct3D 9 mirror (same IIDs, same default section) that
// translates the D3D8 values to Direct3D 9 calls (docs/re/rp9.md).
//
// Retail: rp8.dll, IRenderPipeline.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "SDK/D3D8Min.h"
#include "Render/RenderMode.h"

#include <cstddef>

// IRPTexture parameter types: the FileSystem interface is declared in ReadFile.h, the image
// info record is the DirectX 8.1 SDK's D3DXIMAGE_INFO (d3dx8tex.h).
struct IFileSystem;
struct _D3DXIMAGE_INFO;


// RP8-only names. IIDs are Iids::* (IIDs.h); IAggregateComponent is in DACOM.h.

static const char g_Rp8DefaultSection[] = "RenderPipeline";
// RP9.dll: the Direct3D 9 mirror of RP8 (same IIDs, same default section). See docs/re/rp9.md.
static const char g_Rp9ComponentName[] = "DirectX9";


// Its IID string is "1.11_IRenderPipeline8B" (Iids::g_RenderPipeline8B); "8B" is the IID's
// version suffix, not part of the type name. DALib exports the pipeline as DALib::Pipeline.
struct IRenderPipeline : IDAComponent
{
    virtual Genresult DACOM_API Startup(const char* sectionName) = 0;
    virtual Genresult DACOM_API ShutdownPipeline() = 0;
    virtual Genresult DACOM_API SetPipelineState(int id, int value) = 0;
    virtual Genresult DACOM_API GetPipelineState(int id, int* out) = 0;
    virtual Genresult DACOM_API GetDeviceInfo(void* adapterOut) = 0;
    virtual Genresult DACOM_API QueryDeviceAbility(unsigned int index, unsigned long* out) = 0;
    virtual Genresult DACOM_API GetDisplayModeCount(unsigned int* out) = 0;
    virtual Genresult DACOM_API GetDisplayModeEnum(unsigned int index, void* out) = 0;
    virtual Genresult DACOM_API SelectMode(const RenderMode* mode, unsigned int* outIndex) = 0;
    virtual Genresult DACOM_API CreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* outMode) = 0;
    virtual Genresult DACOM_API GetModeBlob(unsigned long* outAdapter, RenderMode* outMode) = 0;
    virtual Genresult DACOM_API DestroyGPUResources() = 0;
    virtual Genresult DACOM_API ClearBuffers(unsigned long flags, const void* rects) = 0;
    virtual Genresult DACOM_API SwapBuffers() = 0;
    virtual Genresult DACOM_API LockBuffer(void* out) = 0;
    virtual Genresult DACOM_API UnlockBuffer() = 0;
    // The second argument is never read; every caller still passes it.
    virtual Genresult DACOM_API GetBufferInterface(void* out, void* unused) = 0;
    virtual Genresult DACOM_API GetDeviceStats(void* out) = 0;
    virtual Genresult DACOM_API SetViewportRect(int x, int y, int w, int h) = 0;
    virtual Genresult DACOM_API GetViewportRect(int* outX, int* outY, int* outW, int* outH) = 0;
    virtual Genresult DACOM_API SetDepthRange(float minZ, float maxZ) = 0;
    virtual Genresult DACOM_API GetDepthRange(float* outMinZ, float* outMaxZ) = 0;
    virtual Genresult DACOM_API SetWindow(HWND hwnd, int x, int y, int w, int h) = 0;
    virtual Genresult DACOM_API GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                          int* outH) = 0;
    virtual Genresult DACOM_API SetWorld(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetWorld(Transform* out12) = 0;
    virtual Genresult DACOM_API SetView(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetView(Transform* out12) = 0;
    virtual Genresult DACOM_API SetModelview(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetModelview(Transform* out12) = 0;
    virtual Genresult DACOM_API SetProjection(const float* m16) = 0;
    virtual Genresult DACOM_API GetProjection(float* out16) = 0;
    virtual Genresult DACOM_API SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                          float atZ, float upX, float upY, float upZ) = 0;
    virtual Genresult DACOM_API SetOrtho(float left, float right, float bottom, float top,
                                         float nearPlane, float farPlane) = 0;
    virtual Genresult DACOM_API SetPerspective(float fovDeg, float aspect, float nearPlane,
                                             float farPlane) = 0;
    virtual Genresult DACOM_API SetLight(void* handle, const D3DLIGHT8* light) = 0;
    virtual Genresult DACOM_API DestroyLight(void* handle) = 0;
    virtual Genresult DACOM_API GetLight(void* handle, D3DLIGHT8* outLight) = 0;
    virtual Genresult DACOM_API SetLightEnable(void* handle, int enable) = 0;
    virtual Genresult DACOM_API GetLightEnable(void* handle, int* outEnable) = 0;
    virtual Genresult DACOM_API SetMaterial(const D3DMATERIAL8* material) = 0;
    virtual Genresult DACOM_API GetMaterial(D3DMATERIAL8* material) = 0;
    virtual Genresult DACOM_API CreateTexture(int width, int height, unsigned int* format,
                                              unsigned int levels, unsigned int flags,
                                              void** outHandle) = 0;
    virtual Genresult DACOM_API DestroyTexture(void* handle) = 0;
    virtual Genresult DACOM_API IsTexture(void* handle) = 0;
    virtual Genresult DACOM_API LockTexture(void* handle, int level, unsigned long* out) = 0;
    virtual Genresult DACOM_API UnlockTexture(void* handle, int level) = 0;
    virtual Genresult DACOM_API GetTextureFormat(void* handle, int* outFormat) = 0;
    // Writes the width, the height and the level count (6 for a cube texture).
    virtual Genresult DACOM_API GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                              int* outLevels) = 0;
    // The two arguments after the handle are never read.
    virtual Genresult DACOM_API GetTextureInterface(void* handle, void* unusedA,
                                                    void* unusedB) = 0;
    virtual Genresult DACOM_API SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                                    unsigned int pitch, unsigned int* srcFormat,
                                                    const void* pixels, void* a, void* b) = 0;
    // The original takes a RECT by value after each (handle, level) pair, but only the pairs
    // are read: the surface copy (D3DXLoadSurfaceFromSurface with D3DX_FILTER_POINT) always
    // runs with null rects. No caller exists in any module, so the RECT parameters are not
    // declared. The first pair is the destination.
    virtual Genresult DACOM_API BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel) = 0;
    // The two arguments after the handle are never read.
    virtual Genresult DACOM_API SetRenderTarget(void* handle, void* unusedA,
                                                void* unusedB) = 0;
    virtual Genresult DACOM_API GetRenderTarget(void* handle) = 0;
    virtual Genresult DACOM_API BeginScene() = 0;
    virtual Genresult DACOM_API EndScene() = 0;
    virtual Genresult DACOM_API ResetRenderStatesToDefaults() = 0;
    virtual Genresult DACOM_API SetRenderState(D3DRENDERSTATETYPE state, int value) = 0;
    virtual Genresult DACOM_API GetRenderState(D3DRENDERSTATETYPE state, int* out) = 0;
    virtual Genresult DACOM_API SetTextureStageState(int stage, int type, int value) = 0;
    virtual Genresult DACOM_API GetTextureStageState(int stage, int type, int* out) = 0;
    virtual Genresult DACOM_API SetTextureStageTransform(int stage, const float* matrix16) = 0;
    virtual Genresult DACOM_API GetTextureStageTransform(int stage, float* outMatrix16) = 0;
    virtual Genresult DACOM_API SetTextureStageTexture(int stage, void* handle) = 0;
    virtual Genresult DACOM_API GetTextureStageTexture(int stage, void** outHandle) = 0;
    virtual Genresult DACOM_API VerifyState() = 0;
    virtual Genresult DACOM_API DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                              unsigned int count, void* unused) = 0;
    // The last argument is never read (as DrawIndexedPrimitiveVB's); freelancer.exe passes it.
    virtual Genresult DACOM_API DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                       const void* verts, unsigned int vertCount,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    virtual Genresult DACOM_API DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                                unsigned int count, void* unused) = 0;
    // The last argument is never read, but every caller (shading.dll) passes it.
    virtual Genresult DACOM_API DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                       unsigned int baseVertex, unsigned int numVerts,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    virtual Genresult DACOM_API AddLight(void* handle) = 0;
    virtual Genresult DACOM_API RemoveLight(void* handle) = 0;
    // handle is the light handle: it keys the same light tree that AddLight / RemoveLight /
    // SetLightEnable / DestroyLight insert into and erase from by the raw handle value.
    virtual Genresult DACOM_API UpdateLight(void* handle) = 0;
    virtual Genresult DACOM_API SetWorldN(int worldIndex, const Transform* m12) = 0;
};

// The source-vertex descriptor IVertexBufferManager::CopyVertexData takes as its third
// argument: a flags word, five streams and the source FVF with its vertex count. The client
// builders (the asteroid field and the part cache, both with Flags 2 and Count in each stream)
// write every dword of it; RP8's converters read Flags, SrcFvf and each stream's Base / Stride
// / IndexArray (the generic fallbacks also a texcoord stream's ByteSize), never a stream's
// Count or the trailing SrcCount.
struct RpVertexStream
{
    const unsigned char* Base;
    unsigned int ByteSize;           // bytes of the element (0xc position, 4 colour, ...)
    unsigned int Stride;             // bytes between two vertices of this stream
    const unsigned long* IndexArray; // one DWORD per vertex when Flags & 4 (indexed)
    unsigned int Count;              // vertices in the stream
};

enum RpVertexSrcFlags
{
    RP_VERTEX_SRC_INTERLEAVED = 2, // RpVertexSrcDesc::Flags: interleaved source
    RP_VERTEX_SRC_INDEXED = 4      // RpVertexSrcDesc::Flags: indexed (family B)
};

struct RpVertexSrcDesc
{
    unsigned int Flags;              // +0x00  RpVertexSrcFlags
    RpVertexStream Position;        // +0x04
    RpVertexStream Normal;          // +0x18
    RpVertexStream Diffuse;         // +0x2c
    RpVertexStream Tex[2];          // +0x40 / +0x54  texcoord sets 0 and 1
    unsigned int SrcFvf;             // +0x68
    unsigned int SrcCount;           // +0x6c
};

static_assert(sizeof(RpVertexSrcDesc) == 0x70, "FRpVertexSrcDesc is 0x70 bytes");
static_assert(offsetof(RpVertexSrcDesc, Normal) == 0x18, "FRpVertexSrcDesc +0x18 normal");
static_assert(offsetof(RpVertexSrcDesc, Diffuse) == 0x2c, "FRpVertexSrcDesc +0x2c diffuse");
static_assert(offsetof(RpVertexSrcDesc, Tex) == 0x40, "FRpVertexSrcDesc +0x40 texcoords");
static_assert(offsetof(RpVertexSrcDesc, SrcFvf) == 0x68, "FRpVertexSrcDesc +0x68 source FVF");

// Borrowed vertex-buffer handle and draw offset.
struct VBListing
{
    void* VertexBuffer;
    unsigned long Fvf;
    unsigned long BaseVertex;
};

// RP8 writes the listing and locked memory; materials borrow the listing prefix.
struct VertexMemoryLock
{
    VBListing Listing;
    void* Vertices;
};

struct IVertexBufferManager : IDAComponent
{
    // Four arguments, none read; returns 0.
    virtual Genresult DACOM_API VBMgrInit(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API VBMgrReleaseAll() = 0;
    virtual Genresult DACOM_API LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out) = 0;
    virtual Genresult DACOM_API UnlockVertexMemory(VertexMemoryLock* out) = 0;
    // Returns 0xFFFFFFF9 (unsupported).
    virtual Genresult DACOM_API UnsupportedManagerOperation() = 0;
    virtual Genresult DACOM_API CopyVertexData(void* dest, unsigned int fvf,
                                              const RpVertexSrcDesc* source,
                                              unsigned int startVertex, unsigned int count) = 0;
};

struct IRPDraw : IDAComponent
{
    virtual Genresult DACOM_API DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                     unsigned int numVertices,
                                                     unsigned int startIndex,
                                                     unsigned int count) = 0;
};

// Flags of IRPVertexBuffer::CreateVB / IRPIndexBuffer::CreateIB.
enum RpBufferCreateFlags
{
    RP_BUFFER_DYNAMIC = 1,            // D3DUSAGE_DYNAMIC (CreateVB: the per-FVF pooled buffer)
    RP_BUFFER_SOFTWARE_PROCESSING = 2  // D3DUSAGE_SOFTWAREPROCESSING
};

struct IRPIndexBuffer : IDAComponent
{
    // The body reads only the first two arguments; flags mirrors CreateVB's and is ignored on
    // the index path.
    virtual Genresult DACOM_API CreateIB(unsigned int count, unsigned int** out,
                                         unsigned int flags) = 0;
    // The argument is a pointer to the caller's handle: the body compares *handle against -1
    // and writes 0 back through it.
    virtual Genresult DACOM_API DestroyIB(void** handle) = 0;
    virtual Genresult DACOM_API ResizeIB(void* handle, unsigned int count) = 0;
    virtual Genresult DACOM_API CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData, unsigned int count) = 0;
    // A handle of -1 selects the pipeline's own scratch index buffer, created in
    // CreateBuffers.
    virtual Genresult DACOM_API LockIB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    virtual Genresult DACOM_API UnlockIB(void* handle) = 0;
    // Selects the index buffer and caches baseVertexIndex: D3D8 SetIndices(pIndexData,
    // BaseVertexIndex). Arguments 3 and 4 are never read; Deformable2 passes zeros for them.
    virtual Genresult DACOM_API SelectIB(void* handle, unsigned int baseVertexIndex,
                                         unsigned int unused3, unsigned int unused4) = 0;
    // outCapacity receives the buffer's capacity; returns GR_OK, or 0x80004005 when it cannot.
    virtual Genresult DACOM_API GetIBCapacity(void* handle, unsigned int* outCapacity) = 0;
    virtual Genresult DACOM_API IsIBValid(void* handle) = 0;
};

struct IRPVertexBuffer : IDAComponent
{
    virtual Genresult DACOM_API CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                         unsigned int flags) = 0;
    // As DestroyIB: a pointer to the caller's handle, zeroed.
    virtual Genresult DACOM_API DestroyVB(void** handle) = 0;
    virtual Genresult DACOM_API ResizeVB(void* handle, unsigned int fvf, unsigned int count) = 0;
    virtual Genresult DACOM_API CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* srcData, unsigned int startVertex, unsigned int count) = 0;
    virtual Genresult DACOM_API LockVB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    virtual Genresult DACOM_API UnlockVB(void* handle) = 0;
    // One argument, unread; returns 0xFFFFFFF9 ("unsupported"). Nothing in the tree calls it.
    virtual Genresult DACOM_API UnsupportedVertexBufferOperation(void* handle) = 0;
    virtual Genresult DACOM_API SelectVB(void* handle) = 0;
    virtual Genresult DACOM_API GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount) = 0;
    virtual Genresult DACOM_API IsVBValid(void* handle) = 0;
};

// rp8.dll has two IGammaControl implementations with the same methods. The only freelancer.exe
// caller calls SetGammaEnable with one byte and SetGammaFunction with (7, gamma, 0, 1.0f, 0).
// IGammaControl channel selector.
enum RpGammaChannel
{
    RP_GAMMA_RED = 1,
    RP_GAMMA_GREEN = 2,
    RP_GAMMA_BLUE = 4
};

struct IGammaControl : IDAComponent
{
    // A channel bitmask (bit0 red, bit1 green, bit2 blue) and four floats driving
    // value = clamp(brightness + pow(contrast*x + bias, 1/gamma), 0, 1) for x = i/255,
    // i in [0,256).
    virtual Genresult DACOM_API SetGammaFunction(unsigned int channelMask, float gamma,
                                                 float brightness, float contrast,
                                                 float bias) = 0;
    // channelMask selects exactly one channel (1/2/4); rampData points at that channel's 256
    // WORD source values.
    virtual Genresult DACOM_API SetGammaRamp(unsigned int channelMask,
                                             const unsigned short* rampData) = 0;
    // channel selects exactly one channel (1/2/4); outRamp receives that channel's 256 WORD
    // values.
    virtual Genresult DACOM_API GetGammaRamp(unsigned int channel, unsigned short* outRamp) = 0;
    // One byte argument (only bit0 is read).
    virtual Genresult DACOM_API SetGammaEnable(unsigned char enable) = 0;
    // No arguments: the state is the return code (GR_OK enabled, GR_GENERIC not enabled,
    // 0xFFFFFFFD unsupported).
    virtual Genresult DACOM_API GetGammaEnable() = 0;
};

struct IRPTexture : IDAComponent
{
    // A non-null parentFileSystem gives the FDUMP warning "IFilesystem parent not yet
    // supported" and GR_INVALID_PARMS; a null fileName gives "filename not specified" and
    // GR_INVALID_PARMS. fileName is a char path. freelancer.exe calls it as (0, path).
    virtual Genresult DACOM_API PrintScreen(void* parentFileSystem, const char* fileName) = 0;
    // Opens fileName through fileSystem, maps it and decodes the view with
    // D3DXCreateTextureFromFileInMemory; *outHandle receives the texture handle.
    virtual Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                            void** outHandle) = 0;
    // level is the mip level of a 2D handle or the cube face of a cube handle; srcSize/srcData
    // are an encoded image in memory, loaded into that subsurface with
    // D3DXLoadSurfaceFromFileInMemory.
    virtual Genresult DACOM_API LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                                const void* srcData) = 0;
    // D3DXGetImageInfoFromFileInMemory(srcData, srcSize, info). Shading's DDS mip loader calls
    // it and then compares info.ImageFileFormat with D3DXIFF_DDS.
    virtual Genresult DACOM_API GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                             const void* srcData) = 0;
    // LoadTexture for a cube map (DEVICE_ABILITY_TEXTURE_CUBEMAPS,
    // D3DXCreateCubeTextureFromFileInMemory). Shading calls it as
    // (fileSystem, "CUBE", outHandle).
    virtual Genresult DACOM_API LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                            void** outHandle) = 0;
};
