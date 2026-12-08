// Declarations of the render pipeline: CDirectX9, the Direct3D 9 translation of retail's
// Direct3D 8 renderer, with its factory, state caches, buffers and adapter records.
//
// Same DACOM interfaces, IIDs and [RenderPipeline] section as rp8.dll; it registers as
// "g_DirectX9" (g_Rp9ComponentName). CDirectX9 mirrors the retail object member for member, but
// does not keep retail's 0x230C layout: fields that retail reaches by byte offset are named
// members here. Data that leaves the pipeline keeps its D3D8 shape (the 0x520 adapter record,
// the 10-dword mode blob, D3DLIGHT8 / D3DMATERIAL8, D3D8 render-state and stage numbering).
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp.

#pragma once

#include "SDK/D3D8Min.h"
#include "DACOM/DACOM.h"
#include "LuaProfile/LuaProfile.h"
#include "Render/IRenderPipeline.h"
#include "Rp9D3d8Types.h"

#include <stddef.h>

#include <map>
#include <vector>

static const unsigned long RP9_REGISTER_PRIORITY = 0x40000000;
// QueryDeviceAbility accepts 0..0x14. Indices 0..0x13 live here; 0x14 reads render-state entry
// 0, which is where RP8's 21st ability dword overlaps (see CDirectX9::QueryDeviceAbility).
static const unsigned int RP9_ABILITY_COUNT = 20;
// Pipeline-state ids 0..0xD (Render::PipelineState; RP8 object +0x354, 0xC bytes each). Id 6,
// BROKEN_MULTITEXTURE in the property map, carries the usable texture-stage count once the caps
// are known.
static const unsigned int RP9_PIPELINE_STATE_COUNT = 14;
// RP8's default INI section, shared.
static const char* const g_Rp9DefaultSection = g_Rp8DefaultSection;

// The 10-dword mode descriptor callers pass to select_mode / create_buffers (external shape).
struct Rp9Mode
{
    int ModeIndex; // +0x00 an adapter mode index; < 0 lets select_mode pick one
    int RefreshRate; // +0x04 refresh rate (the client always passes 60); select_mode / create_buffers do not read it
    int Width;
    int Height;
    int Format;
    int WantedZ;
    int WantedStencil;
    int Interval;
    int BufferCount;
    unsigned char SwapExtra;
    unsigned char Fullscreen;
};

static_assert(sizeof(Rp9Mode) == 0x28, "mode 10 dword");

// Profile property metadata and the value read at startup.
struct Rp9Property
{
    const char* Name;
    int ID;
    unsigned long DefaultValue;
    unsigned long Value;
    unsigned char Enabled;
};

typedef std::map<int, Rp9Property> Rp9PropertyMap;

// One pipeline-state slot {value, has-default, set-by-ini} (RP8: [this + 0x354 + Id*0xC]).
struct Rp9PipelineStateSlot
{
    unsigned long Value;
    unsigned long HasDefault;
    unsigned long Overridden;
};

// RP8 FRp8AdapterMode: one display-mode record of an adapter. Only the two pf indices are set.
struct Rp9AdapterMode
{
    unsigned long Field00;
    unsigned long Field04;
    unsigned long Field08;
    unsigned long Field0C;
    unsigned long PfIndex10;
    unsigned long PfIndex14;
    unsigned long Field18;
};

// RP8 FRp8Adapter: one 0x520-byte adapter record, copied out whole by get_device_info. The
// record keeps RP8's D3D8 shape; Identifier and Caps are filled from the D3D9 structures.
struct Rp9Adapter
{
    Rp9Identifier8 Identifier;        // +0x000 D3DADAPTER_IDENTIFIER8 shape
    D3DDISPLAYMODE DisplayMode;        // +0x42C GetAdapterDisplayMode (same layout in D3D8/9)
    Rp9Caps8 Caps;                    // +0x43C D3DCAPS8 shape
    unsigned long Field510;            // +0x510 right after the D3DCAPS8 (0xd4 bytes from +0x43c); never written, only
                                       // copied out by get_device_info
    unsigned long CanRenderWindowed;   // +0x514 Caps.Caps2 & D3DCAPS2_CANRENDERWINDOWED
    Rp9AdapterMode* Modes;            // +0x518 operator new(ModeCount * 0x1C)
    unsigned long ModeCount;           // +0x51C display-mode count (RP9 mode list)
};

static_assert(sizeof(Rp9Adapter) == 0x520, "get_device_info copies a 0x520-byte record");
static_assert(offsetof(Rp9Adapter, DisplayMode) == 0x42C, "adapter record display mode");
static_assert(offsetof(Rp9Adapter, Caps) == 0x43C, "adapter record caps");
static_assert(offsetof(Rp9Adapter, CanRenderWindowed) == 0x514, "adapter record windowed flag");

// A vertex-buffer node: create_vb's list buffers and the values of the VB pool map.
struct Rp9VB
{
    void ReleaseGPU();

    unsigned long Flags;
    unsigned long Fvf;
    unsigned long Count;
    unsigned long Used;
    unsigned long Locked;
    Rp9VB* Next;
    Rp9VB* Prev;
    unsigned long LockStartVertex; // +0x1C the last lock's start, in vertices
    IDirect3DVertexBuffer9* GPU;
};

struct Rp9IB
{
    HRESULT LockRange(unsigned int start, unsigned int count, void** outBits,
                      unsigned int* outStart, unsigned char sysLock);

    unsigned long Flags;
    IDirect3DIndexBuffer9* GPU;
    void* LockedBits;
    Rp9IB* Next;
    Rp9IB* Prev;
    unsigned long Cursor;
    unsigned long Capacity;
};

// The intrusive lists of create_vb / create_ib nodes (RP8 object +0x22E4 / +0x22F0).
struct Rp9VBList
{
    Rp9VB* First;
    Rp9VB* Last;
    unsigned long Count;
};

struct Rp9IBList
{
    Rp9IB* First;
    Rp9IB* Last;
    unsigned long Count;
};

// CDirectX9::m_SwapFlags: the [RenderPipeline] INI switches read by Startup.
enum Rp9SwapFlag
{
    SWAP_FLAG_LOCKABLE_BACKBUFFER = 0x1, // LOCKABLE_BACKBUFFER
    SWAP_FLAG_USE_SYSLOCK = 0x2,         // USE_SYSLOCK
    SWAP_FLAG_HANDLE_SWAP_LOSS = 0x4      // HANDLE_SWAPLOSS
};

// CDirectX9::m_DeviceReady.
enum Rp9DeviceReadyFlag
{
    DEVICE_READY_BUFFERS = 0x1,     // between create_buffers and destroy_buffers
    DEVICE_READY_GAMMA_ENABLE = 0x2  // IGammaControl enable
};

enum Rp9StreamDirtyFlag : unsigned char
{
    STREAM_DIRTY_VERTEX_SOURCE = 1,
    STREAM_DIRTY_INDICES = 2
};

struct Rp9StreamDirtyFlags
{
    unsigned char Dirty;
    unsigned char Reserved[3];
};

struct Rp9StreamCache
{
    void Reset();
    void SelectVertexStream(Rp9VB* buffer, unsigned long fvf);
    void SelectIndices(Rp9IB* buffer, unsigned int baseVertex);

    unsigned long Fvf;
    Rp9VB* VertexBuffer;
    Rp9IB* IndexBuffer;
    unsigned int BaseVertex;
    Rp9StreamDirtyFlags Flags; // selection touches Dirty; reset clears all four bytes
};

struct Rp9TextureStageState
{
    unsigned long Value;
    unsigned char Valid;
    unsigned char Reserved[3];
};

struct Rp9TextureBinding
{
    void* Handle;
    unsigned char Valid;
    unsigned char Reserved[3];
};

struct Rp9TransformCache
{
    void Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type);
    void StoreAffine(const Transform* xform);
    void LoadAffine(Transform* xform) const;
    void StoreTransposed(const float* matrix);
    void LoadTransposed(float* matrix) const;

    void SetMatrix(const D3DMATRIX& value) { m_Matrix = value; }
    void ClearCommitted() { m_Committed = 0; }
    unsigned char GetApplyMarker() const { return m_ApplyMarker; }
    void MarkApplied() { m_ApplyMarker = 1; }

private:
    D3DMATRIX m_Matrix;
    unsigned char m_Committed;
    unsigned char m_ApplyMarker; // combined apply sets this; device submission clears it
    unsigned char Reserved[2];
};

struct Rp9DeviceStateCaches
{
    static const unsigned int STAGE_COUNT = 8;
    static const unsigned int STATE_COUNT = 29;

    // Type is a D3D8 D3DTSS_* number (the cache is indexed in D3D8 numbering); sampler states
    // are read back with GetSamplerState.
    unsigned long ReadTextureStageState(IDirect3DDevice9* device, unsigned long stage,
                                        unsigned long type);

    Rp9TextureStageState TextureStates[STAGE_COUNT][STATE_COUNT];
    Rp9TextureBinding TextureBindings[STAGE_COUNT];
    Rp9TransformCache TextureTransforms[STAGE_COUNT];
};

struct Rp9PipelineTransforms
{
    Rp9TransformCache View;
    Rp9TransformCache World;
    Rp9TransformCache Projection;
};

// A format class owns an ordered array of candidate format IDs.
struct FormatClassNode
{
    unsigned int Key;
    unsigned int Count;
    unsigned int* Values;
};

// The StateCache.cpp light manager (RP8 object +0x21F4). The light records themselves live in
// StateCache globals (StateCache.cpp).
struct Rp9LightManager
{
    void Initialize();
    int FindOrCreate(unsigned long handle, const D3DLIGHT8* data);
    bool Remove(unsigned long handle);
    unsigned char GetEnable(unsigned long handle);
    bool Update(unsigned long handle);
    bool SetEnable(unsigned long handle, int enable);
    void Reset();
    HRESULT Flush(IDirect3DDevice9* device);

    long GetGeneration() const { return m_Generation; }

private:
    long m_EnabledCount; // lights whose LightEnable state on the device is on
    long m_Generation;   // flush counter
};

class CDirectX9;
class MgsdbDatabase;

struct Rp9RenderStateEntry
{
    unsigned long Cached;
    unsigned long Pending;
    unsigned long Generation;
    unsigned long Enabled;
};

// Indexed by D3D8 D3DRENDERSTATETYPE; Apply translates a state to its D3D9 call.
struct Rp9RenderStateCache
{
    static const unsigned int STATE_COUNT = 256;

    void Initialize();
    void ResetGeneration();
    unsigned long GetPending(unsigned int stateID) const;
    HRESULT Apply(IDirect3DDevice9* device, unsigned int stateID, unsigned long value);
    bool MarkDirty(unsigned int stateID, unsigned long value);
    void Flush(IDirect3DDevice9* device);

    Rp9RenderStateEntry const* GetEntries() const { return m_Entries; }
    // Clears the entry's enabled word.
    void DisableEntry(unsigned int stateID) { m_Entries[stateID].Enabled = 0; }
    void SetDepthBiasZBits(int value) { m_DepthBiasZBits = value; }

private:
    Rp9RenderStateEntry m_Entries[STATE_COUNT];
    unsigned long m_DirtyStates[STATE_COUNT];
    unsigned long m_DirtyCount;
    unsigned long m_Generation;
    // D3D9 only: depth bits of the auto depth-stencil surface, for the D3DRS_ZBIAS ->
    // D3DRS_DEPTHBIAS conversion (set by create_buffers before the defaults are applied).
    int m_DepthBiasZBits;
};

class CRp9Inner final : public IDAComponent
{
public:
    CRp9Inner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void SetOwner(CDirectX9* value) { m_Owner = value; }

private:
    unsigned long m_RefCount;
    CDirectX9* m_Owner;
};

class CRp9Factory final : public IComponentFactory
{
public:
    CRp9Factory();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

private:
    unsigned long m_RefCount;
    const char* m_Name;
};

class CDirectX9 final : public IRenderPipeline,
                        public IVertexBufferManager,
                        public IRPDraw,
                        public IRPIndexBuffer,
                        public IRPVertexBuffer,
                        public IGammaControl,
                        public IRPTexture,
                        public IAggregateComponent
{
public:
    CDirectX9();
    ~CDirectX9();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API Startup(const char* sectionName) override;
    Genresult DACOM_API ShutdownPipeline() override;
    Genresult DACOM_API SetPipelineState(int id, int value) override;
    Genresult DACOM_API GetPipelineState(int id, int* out) override;
    Genresult DACOM_API GetDeviceInfo(void* adapterOut) override;
    Genresult DACOM_API QueryDeviceAbility(unsigned int index, unsigned long* out) override;
    Genresult DACOM_API GetDisplayModeCount(unsigned int* out) override;
    Genresult DACOM_API GetDisplayModeEnum(unsigned int index, void* out) override;
    Genresult DACOM_API SelectMode(int* mode, unsigned int* outIndex) override;
    Genresult DACOM_API CreateBuffers(HWND hwnd, int* mode, int* outMode) override;
    Genresult DACOM_API GetModeBlob(unsigned long* outAdapter, void* outMode10Dwords) override;
    Genresult DACOM_API DestroyGPUResources() override;
    Genresult DACOM_API ClearBuffers(unsigned long flags, const void* rects) override;
    Genresult DACOM_API SwapBuffers() override;
    Genresult DACOM_API LockBuffer(void* out) override;
    Genresult DACOM_API UnlockBuffer() override;
    Genresult DACOM_API GetBufferInterface(void* out, void* unused) override;
    Genresult DACOM_API GetDeviceStats(void* out) override;
    Genresult DACOM_API SetViewportRect(int x, int y, int w, int h) override;
    Genresult DACOM_API GetViewportRect(int* outX, int* outY, int* outW, int* outH) override;
    Genresult DACOM_API SetDepthRange(float minZ, float maxZ) override;
    Genresult DACOM_API GetDepthRange(float* outMinZ, float* outMaxZ) override;
    Genresult DACOM_API SetWindow(HWND hwnd, int x, int y, int w, int h) override;
    Genresult DACOM_API GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                  int* outH) override;
    Genresult DACOM_API SetWorld(const Transform* m12) override;
    Genresult DACOM_API GetWorld(Transform* out12) override;
    Genresult DACOM_API SetView(const Transform* m12) override;
    Genresult DACOM_API GetView(Transform* out12) override;
    Genresult DACOM_API SetModelview(const Transform* m12) override;
    Genresult DACOM_API GetModelview(Transform* out12) override;
    Genresult DACOM_API SetProjection(const float* m16) override;
    Genresult DACOM_API GetProjection(float* out16) override;
    Genresult DACOM_API SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                  float atZ, float upX, float upY, float upZ) override;
    Genresult DACOM_API SetOrtho(float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane) override;
    Genresult DACOM_API SetPerspective(float fovDeg, float aspect, float nearPlane,
                                       float farPlane) override;
    Genresult DACOM_API SetLight(void* handle, const D3DLIGHT8* light) override;
    Genresult DACOM_API DestroyLight(void* handle) override;
    Genresult DACOM_API GetLight(void* handle, D3DLIGHT8* outLight) override;
    Genresult DACOM_API SetLightEnable(void* handle, int enable) override;
    Genresult DACOM_API GetLightEnable(void* handle, int* outEnable) override;
    Genresult DACOM_API SetMaterial(const D3DMATERIAL8* material) override;
    Genresult DACOM_API GetMaterial(D3DMATERIAL8* material) override;
    Genresult DACOM_API CreateTexture(int width, int height, unsigned int* format,
                                      unsigned int levels, unsigned int flags,
                                      void** outHandle) override;
    Genresult DACOM_API DestroyTexture(void* handle) override;
    Genresult DACOM_API IsTexture(void* handle) override;
    Genresult DACOM_API LockTexture(void* handle, int level, unsigned long* out) override;
    Genresult DACOM_API UnlockTexture(void* handle, int level) override;
    Genresult DACOM_API GetTextureFormat(void* handle, int* outFormat) override;
    Genresult DACOM_API GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                      int* outLevels) override;
    Genresult DACOM_API GetTextureInterface(void* handle, void* unusedA, void* unusedB) override;
    Genresult DACOM_API SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                            unsigned int pitch, unsigned int* srcFormat,
                                            const void* pixels, void* a, void* b) override;
    Genresult DACOM_API BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel) override;
    Genresult DACOM_API SetRenderTarget(void* handle, void* unusedA, void* unusedB) override;
    Genresult DACOM_API GetRenderTarget(void* handle) override;
    Genresult DACOM_API BeginScene() override;
    Genresult DACOM_API EndScene() override;
    Genresult DACOM_API ResetRenderStatesToDefaults() override;
    Genresult DACOM_API SetRenderState(D3DRENDERSTATETYPE state, int value) override;
    Genresult DACOM_API GetRenderState(D3DRENDERSTATETYPE state, int* out) override;
    Genresult DACOM_API SetTextureStageState(int stage, int type, int value) override;
    Genresult DACOM_API GetTextureStageState(int stage, int type, int* out) override;
    Genresult DACOM_API SetTextureStageTransform(int stage, const float* matrix16) override;
    Genresult DACOM_API GetTextureStageTransform(int stage, float* outMatrix16) override;
    Genresult DACOM_API SetTextureStageTexture(int stage, void* handle) override;
    Genresult DACOM_API GetTextureStageTexture(int stage, void** outHandle) override;
    Genresult DACOM_API VerifyState() override;
    Genresult DACOM_API DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                      unsigned int count, void* unused) override;
    Genresult DACOM_API DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf, const void* verts,
                                               unsigned int vertCount, const void* indices,
                                               unsigned int indexCount, unsigned long unused) override;
    Genresult DACOM_API DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                        unsigned int count, void* unused) override;
    Genresult DACOM_API DrawIndexedPrimitiveVB(unsigned long prim, void* vb, unsigned int baseVertex,
                                               unsigned int numVerts, const void* indices,
                                               unsigned int indexCount, unsigned long unused) override;
    Genresult DACOM_API AddLight(void* handle) override;
    Genresult DACOM_API RemoveLight(void* handle) override;
    Genresult DACOM_API UpdateLight(void* handle) override;
    Genresult DACOM_API SetWorldN(int worldIndex, const Transform* m12) override;

    Genresult DACOM_API VBMgrInit(void* a, void* b, void* c, void* d) override;
    Genresult DACOM_API VBMgrReleaseAll() override;
    Genresult DACOM_API LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out) override;
    Genresult DACOM_API UnlockVertexMemory(VertexMemoryLock* out) override;
    Genresult DACOM_API UnsupportedManagerOperation() override;
    Genresult DACOM_API CopyVertexData(void* dest, unsigned int fvf,
                                      const RpVertexSrcDesc* source,
                                      unsigned int startVertex, unsigned int count) override;

    Genresult DACOM_API DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                             unsigned int numVertices, unsigned int startIndex,
                                             unsigned int count) override;

    Genresult DACOM_API CreateIB(unsigned int count, unsigned int** out,
                                 unsigned int flags) override;
    Genresult DACOM_API DestroyIB(void** handle) override;
    Genresult DACOM_API ResizeIB(void* handle, unsigned int count) override;
    Genresult DACOM_API CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData, unsigned int count) override;
    Genresult DACOM_API LockIB(void* handle, unsigned int* offset, void** out,
                               unsigned int count) override;
    Genresult DACOM_API UnlockIB(void* a) override;
    Genresult DACOM_API SelectIB(void* a, unsigned int baseVertexIndex,
                                 unsigned int unused3, unsigned int unused4) override;
    Genresult DACOM_API GetIBCapacity(void* a, unsigned int* outCapacity) override;
    Genresult DACOM_API IsIBValid(void* a) override;

    Genresult DACOM_API CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                 unsigned int flags) override;
    Genresult DACOM_API DestroyVB(void** a) override;
    Genresult DACOM_API ResizeVB(void* handle, unsigned int fvf, unsigned int count) override;
    Genresult DACOM_API CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* srcData, unsigned int startVertex, unsigned int count) override;
    Genresult DACOM_API LockVB(void* handle, unsigned int* offset, void** out,
                               unsigned int count) override;
    Genresult DACOM_API UnlockVB(void* a) override;
    Genresult DACOM_API UnsupportedVertexBufferOperation(void* handle) override;
    Genresult DACOM_API SelectVB(void* a) override;
    Genresult DACOM_API GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount) override;
    Genresult DACOM_API IsVBValid(void* a) override;

    Genresult DACOM_API SetGammaEnable(unsigned char enable) override;
    Genresult DACOM_API GetGammaEnable() override;
    Genresult DACOM_API SetGammaFunction(unsigned int channelMask, float gamma, float brightness,
                                         float contrast, float bias) override;
    Genresult DACOM_API SetGammaRamp(unsigned int channelMask, const unsigned short* rampData) override;
    Genresult DACOM_API GetGammaRamp(unsigned int channel, unsigned short* outRamp) override;

    Genresult DACOM_API PrintScreen(void* parentFileSystem, const char* fileName) override;
    Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                    void** outHandle) override;
    Genresult DACOM_API LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                        const void* srcData) override;
    Genresult DACOM_API GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                     const void* srcData) override;
    Genresult DACOM_API LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                    void** outHandle) override;

    Genresult DACOM_API Initialize() override;

    Genresult QueryLocal(const char* iid, void** out);
    void FlushDrawState(IDirect3DDevice9* device);
    Genresult ApplySectionName(const AggregatedComponentDesc* desc);
    // RP8 FUN_06d020ab (startup and create_buffers call it with the device caps, in D3D8 shape).
    // The flag part runs only after the MGSDB database loaded; the ability-map overrides run on
    // every path.
    void ApplyDeviceCaps(const Rp9Caps8* caps);
    void ApplyMgsdbFlags(MgsdbDatabase* db);
    void ApplyAbilityOverrides();
    unsigned long QueryVidMem();
    D3DFORMAT PickDepthFormat(D3DFORMAT adapterFormat, D3DFORMAT backBufferFormat, int* wantedZ,
                              int* wantedS);
    bool CheckTextureFormat(unsigned int format, unsigned long usage, D3DRESOURCETYPE rType);
    unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count);
    void EnumAdapters();
    // Shared lifetime checks retain the diagnostic and source line of each caller.
    Genresult NeedStartup(const char* message, int line);
    Genresult NeedBuffers(const char* message, int line);
    Genresult NeedDeviceLifetime(const char* message, int line);
    // RP8 FDirectX8::ObjectBase has no counterpart: its raw offsets are the named members below.
    // RP8 [this + 0x354 + Id*0xC]: the three dwords of pipeline-state Id; Id 0xE addresses
    // Ability_[0..2] as in RP8. False for any other id (RP9-GAP, see RP9.cpp).
    bool PipelineStateWords(int id, unsigned long** outValue, unsigned long** outHasDefault,
                            unsigned long** outOverridden);
    // RP8 ResolveIBHandle(IbThis, Handle): handle -1 is the inline scratch index buffer.
    Rp9IB* ResolveIBHandle(void* handle);
    // D3D9 helpers: the adapter identifier in D3D8 shape, and the adapter's display modes as
    // one list (D3D9 enumerates per format; see AdapterModeCount in RP9.cpp).
    void ReadAdapterIdentifier8(UINT adapter, Rp9Identifier8* out);
    UINT AdapterModeCount(UINT adapter);
    HRESULT EnumAdapterMode(UINT adapter, UINT index, D3DDISPLAYMODE* out);
    // FUN_06d0b607 / FUN_06d0bb58: MulTransform(diag(1,1,-1), M12).
    void MulZFlip12(Transform* out12, const Transform* in12);
    void ApplyIdentityTransforms();
    void ApplyDeviceViewport();
    void ApplyDefaultRenderStates();
    void ApplyDefaultTextureStages();
    void ApplyPostDeviceHelpers();
    void UnbindTextureHandle(void* handle);
    unsigned int PfIndex(unsigned int format);
    unsigned int PfToD3d(unsigned int format);
    static unsigned int FvfStride(unsigned int fvf);
    Rp9VB* FindOrInsertPoolVB(unsigned int fvf);
    void GrowPoolVB(Rp9VB* wrapper, unsigned int fvf, unsigned int count);
    void ReleasePoolVbs();
    unsigned long StageCount();
    int PipelineStateValue(int id);

    // Pixel-format-class catalog (retail FUN_06d04693/FUN_06d046e6/FUN_06d047df).
    FormatClassNode* FindFormatClass(unsigned int key);
    FormatClassNode* FindOrInsertFormatClass(unsigned int key);
    void ClearFormatCatalog();
    void ClearFormatClassCandidates(FormatClassNode* node);
    void AppendFormatCandidate(FormatClassNode* node, unsigned int value);
    unsigned int ResolvePixelFormatByComponents(unsigned int bpp, unsigned int rBits,
                                                unsigned int gBits, unsigned int bBits,
                                                unsigned int alphaBits);
    unsigned int FormatClassKeyFromPfID(unsigned int pfID);
    void PopulateFormatCatalog();

    // The aggregate wiring: without an outer the inner unknown is the outer; with one, the
    // outer receives the inner unknown.
    void InitAggregate(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Inner.SetOwner(this);
        m_Outer = outer;
        if (m_Outer == nullptr)
            m_Outer = &m_Inner;
        else
            *innerOut = &m_Inner;
    }

private:
    IProfileParser* m_Parser;
    // AGGDESC+0x10 (or "RenderPipeline") is strcpy'd here; startup(0) reads this.
    char m_SectionName[0x80];
    // The section startup last read DeviceId/DeviceType/DeviceTypeFallback from; a startup with
    // the same name skips that block. The ability map is read from this section too.
    char m_LastSection[0x80];
    unsigned long m_CreateFlags;
    // bit0 LOCKABLE_BACKBUFFER, bit1 USE_SYSLOCK, bit2 HANDLE_SWAPLOSS.
    unsigned long m_SwapFlags;
    IDirect3D9* m_D3D;
    IDirect3DDevice9* m_Device;
    IDirect3DSurface9* m_LockBufferSurf;
    Rp9StreamCache m_StreamCache;
    // RP8 +0x14C..+0x168 (ScratchIbFlags_, m_ScratchIB, Pad154_, IbUsed_, IbCapacity_ there): the
    // inline scratch index-buffer node; IRPIndexBuffer handle -1 names it.
    Rp9IB m_ScratchIB;
    unsigned long m_VidMem;
    // The VBMgr / create_vb(flags & 1) pool: map<FVF, vertex-buffer node>.
    std::map<unsigned long, Rp9VB> m_VBPool;
    // Bytes held by the pool's vertex buffers (stride * count per entry).
    unsigned long m_VBPoolBytes;
    // bit0: create_buffers .. destroy_buffers window. bit1: IGammaControl enable
    // (set_gamma_enable writes it, set_gamma_function / set_gamma_ramp pass it as D3DSGR_CALIBRATE).
    unsigned long m_DeviceReady;
    FormatClassNode* m_FormatCatalogBegin;
    FormatClassNode* m_FormatCatalogEnd;
    FormatClassNode* m_FormatCatalogCap;
    std::vector<Rp9Adapter> m_Adapters;
    unsigned long m_AdapterIndex;
    unsigned long m_DeviceType;
    char m_MgsdbPath[0x80];
    unsigned long m_DisplayPfIndex; // +0x230 display pfenum, the adapter format of format checks
    unsigned long m_BbPfIndex;
    // The mode the buffers were created with; format holds the colour bits, swapExtra whether the
    // swap effect is flip or copy.
    Rp9Mode m_Mode;
    HWND m_Hwnd;
    int m_WindowX;
    int m_WindowY;
    int m_WindowW;
    int m_WindowH;
    HWND m_WindowOverride;
    // Startup properties, ability overrides and default device states.
    Rp9PropertyMap m_PropertyMap;
    Rp9PropertyMap m_AbilityMap;
    Rp9PropertyMap m_RenderStateMap;
    Rp9PropertyMap m_StageStateMaps[8];
    // RP8 +0x354..+0x3FC (Pad354_, TextureAllow8Bit_..Field398_, Pad39C_, BltNotFlip_,
    // Field3F4_, Field3F8_ there).
    Rp9PipelineStateSlot m_PipelineStates[RP9_PIPELINE_STATE_COUNT];
    unsigned long m_Ability[RP9_ABILITY_COUNT];
    Rp9RenderStateCache m_RenderStates;
    Rp9DeviceStateCaches m_DeviceStates;
    Rp9LightManager m_LightManager;
    Rp9PipelineTransforms m_Transforms;
    D3DVIEWPORT9 m_ViewportCache;
    unsigned char m_DepthRangeValid;
    unsigned char m_ViewportRectValid;
    // RP8 +0x22E4 / +0x22F0 (kOffVbList / kOffIbList inside Pad22E2_ there).
    Rp9VBList m_VBList;
    Rp9IBList m_IBList;
    // D3D9 only. D3D8 keeps the BaseVertexIndex of SetIndices as device state; D3D9 takes it as
    // an argument of every DrawIndexedPrimitive. This is the value the last successful flush of
    // the index stream gave the D3D8 device (0 after create/reset, as D3D8's default).
    INT m_DeviceBaseVertex;
    IDAComponent* m_Outer;
    CRp9Inner m_Inner;
};

// Helpers of the RP9 sources (RP9.cpp, StateCache.cpp, Texture.cpp, VertexConvert.cpp,
// Buffers.cpp) that more than one of them uses.

extern const char g_SrcRpDx8[];

// ---- Direct3D 8 numbering kept by the caches (dx8/include/d3d8types.h) ----
//
// The render-state and texture-stage caches stay indexed in D3D8 numbers, so every Get*
// answers exactly what RP8 answers. Only the values sent to the device are translated.
// d3d8types.h cannot be included here, hence the named literals.

// D3DRENDERSTATETYPE values that Direct3D 9 dropped (d3d8types.h lines 324..388).
const unsigned int D3D8_RS_LINE_PATTERN = 10;               // D3DRS_LINEPATTERN
const unsigned int D3D8_RS_Z_VISIBLE = 30;                  // D3DRS_ZVISIBLE
const unsigned int D3D8_RS_EDGE_ANTIALIAS = 40;             // D3DRS_EDGEANTIALIAS
const unsigned int D3D8_RS_Z_BIAS = 47;                     // D3DRS_ZBIAS
const unsigned int D3D8_RS_SOFTWARE_VERTEX_PROCESSING = 153; // D3DRS_SOFTWAREVERTEXPROCESSING
const unsigned int D3D8_RS_PATCH_SEGMENTS = 164;            // D3DRS_PATCHSEGMENTS

// D3D8 TSS number -> D3D9 sampler state; false when the state stays a texture-stage state.
bool Rp9SamplerStateFromTss(unsigned long d3D8Type, D3DSAMPLERSTATETYPE* out);

// IDirect3DDevice8::SetTextureStageState with a D3D8 type number.
// RP9-GAP: D3D8's D3DTEXF_FLATCUBIC (4) / D3DTEXF_GAUSSIANCUBIC (5) filter values are passed
// through unchanged; D3D9 has no such filters (4/5 are not D3DTEXF values there).
HRESULT Rp9SetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                         DWORD value);

// Retail calls FDUMP unconditionally (no null test).
void Rp9Fdump(int flags, int line, const char* kind, const char* message,
              const char* file = g_SrcRpDx8);

// Every failed D3D call in rp_dx8.cpp/dx8_*.h: FUN_06d168f0 (sprintf) of the literal
// "<name>: %s" with FUN_06d2b964(hr) into a 0x2000-byte stack buffer, then
// FDUMP(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", <file>, <line>, buffer).
void FdumpHr(const char* format, HRESULT hr, int line, const char* file = g_SrcRpDx8);

// dx8_index_buffer.h line 49 (two sites).
void FdumpIBCreate(HRESULT hr, unsigned int bytes);

// The same release block, inlined for index buffers in destroy_buffers, destroy_ib and
// resize_ib.
void ReleaseIBGPU(Rp9IB* wrapper);
