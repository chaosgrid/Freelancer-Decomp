// The render pipeline's state caches: the light manager with its light records, index pool
// and dirty list, the render-state cache, the transform cache, the device-state caches and
// the stream cache. The classes are declared in RP9Internal.h.
//
// Retail: rp8.dll, Src\RenderPipeline\StateCache.cpp.

#include "RP9Internal.h"
#include "Port/BitCast.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

// Helpers local to this file.
namespace
{
    // __FILE__ string pushed by the retail FDUMP sites (read from rp8.dll .data).
    const char g_SrcStateCache[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\StateCache.cpp";

    // IDirect3DDevice8::GetTextureStageState with a D3D8 type number.
    HRESULT Rp9GetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                             DWORD* out)
    {
        D3DSAMPLERSTATETYPE sampler;
        if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
            return device->GetSamplerState(stage, sampler, out);
        return device->GetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), out);
    }

    // IDirect3DDevice8::SetRenderState with a D3D8 state number. States D3D9 kept are sent as
    // they are (same numbers, same value encodings, D3DORDER_* = D3DDEGREE_*); the six D3D9
    // dropped are translated here.
    HRESULT Rp9SendRenderState(IDirect3DDevice9* device, unsigned int d3D8State, unsigned long value,
                               int depthBiasZBits)
    {
        switch (d3D8State)
        {
        case D3D8_RS_LINE_PATTERN:
        case D3D8_RS_Z_VISIBLE:
            // RP9-GAP: no D3D9 counterpart (D3D9 removed line patterns; ZVISIBLE was already
            // unsupported by D3D8 drivers). The value lives in the cache only and counts as set.
            return D3D_OK;
        case D3D8_RS_EDGE_ANTIALIAS:
            // D3D9 renamed D3DRS_EDGEANTIALIAS to D3DRS_ANTIALIASEDLINEENABLE (both: antialias
            // lines, BOOL).
            return device->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, value);
        case D3D8_RS_Z_BIAS:
        {
            // RP9-GAP (the one approximation): D3D8 ZBIAS is an integer 0..16 whose unit is
            // driver-defined; D3D9 DEPTHBIAS is a float added to the [0,1] depth. One ZBIAS
            // step is taken as one step of the depth buffer, 2^-ZBits (16-bit Z: 1/65536,
            // 24-bit Z: 1/16777216), negated because a larger ZBIAS pulls geometry towards the
            // viewer while a positive DEPTHBIAS pushes it away. ZBits is the auto depth format's
            // depth width (create_buffers' mode blob dword 5).
            const float bias = (float)(-(double)(LONG)(value) * ldexp(1.0, -depthBiasZBits));
            return device->SetRenderState(D3DRS_DEPTHBIAS, BitCast<DWORD>(bias));
        }
        case D3D8_RS_SOFTWARE_VERTEX_PROCESSING:
            // D3D9 moved the switch out of the render states. Like D3D8 it is only meaningful
            // on a D3DCREATE_MIXED_VERTEXPROCESSING device, which RP9 creates exactly when RP8
            // does (MIXED_VERTEXPROCESSING in the INI).
            // RP9-GAP: on a non-mixed device the D3D9 runtime may return a different HRESULT
            // than D3D8's SetRenderState did; a failure only leaves the cache's device copy
            // unchanged, as in RP8.
            return device->SetSoftwareVertexProcessing(value != 0 ? TRUE : FALSE);
        case D3D8_RS_PATCH_SEGMENTS:
        {
            // D3D9 replaced D3DRS_PATCHSEGMENTS (float segments per N-patch edge) with
            // SetNPatchMode(float).
            return device->SetNPatchMode(BitCast<float>(value));
        }
        default:
            return device->SetRenderState((D3DRENDERSTATETYPE)(d3D8State), value);
        }
    }

    // ---- StateCache.cpp light state (FUN_06d2be34..FUN_06d2d032) ----
    //
    // One record per light handle (the map value at node+0x10, 0x10 bytes). Its destructor
    // (inlined, also in the map's erase) returns the D3D index to the pool.
    struct Rp9LightRecord
    {
        unsigned char enabled;     // +0 LightEnable state last committed to the device
        unsigned char wantEnabled; // +1 state asked for by set_light_enable
        unsigned char dataDirty;   // +2 Data must be resent with SetLight at the next flush
        long generation;            // +4 manager generation the record was queued in
        int d3DIndex;               // +8 D3D light index from the pool, -1 = none
        const D3DLIGHT8* data;      // +C light data (add_light passes the handle itself)
        ~Rp9LightRecord();
    };

    static_assert(sizeof(Rp9LightRecord) == 0x10, "light record 0x10");

    // The three globals in static-initializer order (table 06d64004/06d64008/06d6400c), so they
    // are destroyed in reverse, as retail's atexit entries run: the map first (its records
    // hand their indices back to the still-live pool), then the dirty list, then the pool.
    // FUN_06d2bc44: DAT_06d728e0 = vector<int>(0x40, 0), the free-index pool.
    std::vector<int> g_LightIndexPool(0x40, 0);
    // DAT_06d72908: pool entries handed out. DAT_06d7290c: next never-used D3D index.
    unsigned int g_LightIndexUsed = 0;
    unsigned int g_LightIndexNext = 0;
    // FUN_06d2bd86: DAT_06d728f0 = empty vector of records queued for the next flush.
    std::vector<Rp9LightRecord*> g_DirtyLights;
    // FUN_06d2c01a: DAT_06d728cc = map<handle, record> (keys compared unsigned).
    std::map<unsigned long, Rp9LightRecord> g_LightRecords;

    // FUN_06d2c553: take an index from the pool, growing it by 0x10 (with a warning) when full.
    int LightIndexAlloc()
    {
        const unsigned int size = (unsigned int)(g_LightIndexPool.size());
        if (g_LightIndexUsed >= size)
        {
            const unsigned int newSize = size + 0x10;
            g_LightIndexPool.resize(newSize, 0);
            char text[0x2000];
            _snprintf(text, sizeof(text), " exceeded 64 allocated lights. now at: %d",
                      (int)(newSize));
            text[sizeof(text) - 1] = '\0';
            Rp9Fdump(FDUMP_WARNING, 0x7c, "WARNING", text, g_SrcStateCache);
        }
        if (g_LightIndexUsed >= g_LightIndexNext)
        {
            g_LightIndexPool[g_LightIndexUsed] = (int)(g_LightIndexNext);
            ++g_LightIndexNext;
        }
        const int index = g_LightIndexPool[g_LightIndexUsed];
        ++g_LightIndexUsed;
        return index;
    }

    // FUN_06d2c7a2.
    void LightIndexFree(int index)
    {
        --g_LightIndexUsed;
        g_LightIndexPool[g_LightIndexUsed] = index;
    }

    Rp9LightRecord::~Rp9LightRecord()
    {
        if (d3DIndex != -1)
            LightIndexFree(d3DIndex);
    }

    // map::find on DAT_06d728cc (FUN_06d2e9f0); the callers turn end into a null record.
    Rp9LightRecord* LightFind(unsigned long handle)
    {
        std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.find(handle);
        if (it == g_LightRecords.end())
            return nullptr;
        return &it->second;
    }

    // FUN_06d2be34 (cdecl): queue a record for the next flush once per generation, and only when
    // its enable state changes or it is on with data to resend.
    void LightQueueDirty(Rp9LightManager* manager, Rp9LightRecord* record)
    {
        if (record->generation == manager->m_Generation)
            return;
        if (record->enabled == record->wantEnabled)
        {
            if (record->wantEnabled == 0)
                return;
            if (record->dataDirty == 0)
                return;
        }
        const size_t count = g_DirtyLights.size();
        g_DirtyLights.resize(count + 1, nullptr);
        g_DirtyLights[count] = record;
        record->generation = manager->m_Generation;
    }
} // namespace

// RP8: FRp8LightManager::Initialize
void Rp9LightManager::Initialize()
{
    m_Generation = 0;
    m_EnabledCount = 0;
    g_DirtyLights.reserve(0x40);
}

// RP8: FRp8LightManager::FindOrCreate
int Rp9LightManager::FindOrCreate(unsigned long handle, const D3DLIGHT8* data)
{
    Rp9LightRecord record;
    record.enabled = 0;
    record.wantEnabled = 0;
    record.dataDirty = 0;
    record.generation = -1;
    record.d3DIndex = -1;
    record.data = data;
    std::pair<std::map<unsigned long, Rp9LightRecord>::iterator, bool> result =
        g_LightRecords.insert(std::pair<unsigned long, Rp9LightRecord>(handle, record));
    if (result.second)
    {
        result.first->second.d3DIndex = LightIndexAlloc();
        if (data != nullptr)
            result.first->second.dataDirty = 1;
    }
    return result.first->second.d3DIndex;
}

// RP8: FRp8LightManager::Remove
bool Rp9LightManager::Remove(unsigned long handle)
{
    std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.find(handle);
    if (it == g_LightRecords.end())
        return false;
    Rp9LightRecord* record = &it->second;
    const int count = (int)(g_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        if (g_DirtyLights[index] != record)
            continue;

        if (record->enabled != 0)
            --m_EnabledCount;
        g_DirtyLights[index] = nullptr;
        break;
    }
    g_LightRecords.erase(it);
    return true;
}

// RP8: FRp8LightManager::GetEnable
unsigned char Rp9LightManager::GetEnable(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, 0x14b, "NOTICE", "light not found", g_SrcStateCache);
        return 0;
    }
    return record->wantEnabled;
}

// RP8: FRp8LightManager::Update
bool Rp9LightManager::Update(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, 0x157, "NOTICE", "light not found", g_SrcStateCache);
        return false;
    }
    record->dataDirty = 1;
    LightQueueDirty(this, record);
    return true;
}

// RP8: FRp8LightManager::SetEnable
bool Rp9LightManager::SetEnable(unsigned long handle, int enable)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        if (enable == 0)
            return true;
        FindOrCreate(handle, nullptr);
        record = LightFind(handle);
    }
    record->wantEnabled = enable != 0 ? 1 : 0;
    LightQueueDirty(this, record);
    return true;
}

// RP8: FRp8LightManager::Reset
void Rp9LightManager::Reset()
{
    g_DirtyLights.clear();
    m_Generation = 0;
    m_EnabledCount = 0;
    for (std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.begin();
         it != g_LightRecords.end(); ++it)
    {
        Rp9LightRecord* record = &it->second;
        if (record->data != nullptr)
            record->dataDirty = 1;
        if (record->wantEnabled != 0)
        {
            record->enabled = 0;
            LightQueueDirty(this, record);
        }
    }
}

// RP8: FRp8LightManager::Flush
HRESULT Rp9LightManager::Flush(IDirect3DDevice9* device)
{
    HRESULT result = 0;
    const int count = (int)(g_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        Rp9LightRecord* record = g_DirtyLights[index];
        if (record == nullptr)
            continue;
        const unsigned char wasEnabled = record->enabled;
        HRESULT hr = 0;
        if (record->dataDirty != 0 && record->wantEnabled != 0)
        {
            record->dataDirty = 0;
            hr = device->SetLight((DWORD)record->d3DIndex, record->data);
        }
        if (record->wantEnabled != record->enabled && hr >= 0)
        {
            hr = device->LightEnable((DWORD)record->d3DIndex,
                                     (BOOL)record->wantEnabled);
            if (hr >= 0)
                record->enabled = record->wantEnabled;
        }
        result = hr;
        if (result < 0)
            break;
        if (wasEnabled == record->enabled)
            continue;

        if (record->enabled != 0)
            ++m_EnabledCount;
        else
            --m_EnabledCount;
    }
    g_DirtyLights.clear();
    ++m_Generation;
    return result;
}

// Requested states are deferred until Flush; failed device writes leave Cached unchanged.
// RP8: FRp8RenderStateCache::Initialize
void Rp9RenderStateCache::Initialize()
{
    for (unsigned int index = 0; index < STATE_COUNT; ++index)
    {
        Rp9RenderStateEntry& entry = m_Entries[index];
        entry.cached = 0;
        entry.pending = 0;
        entry.generation = 0xFFFFFFFF;
        entry.enabled = 1;
    }
    m_Generation = 0;
}

// RP8: FRp8RenderStateCache::ResetGeneration
void Rp9RenderStateCache::ResetGeneration()
{
    m_DirtyCount = 0;
    ++m_Generation;
}

// Returns the requested value even when a later device write fails.
// RP8: FRp8RenderStateCache::GetPending
unsigned long Rp9RenderStateCache::GetPending(unsigned int stateID) const
{
    return m_Entries[stateID].pending;
}

// RP8: FRp8RenderStateCache::Apply. StateId is a D3D8 number; the device receives its D3D9
// translation (Rp9SendRenderState), the cache keeps the D3D8 value.
HRESULT Rp9RenderStateCache::Apply(IDirect3DDevice9* device, unsigned int stateID,
                                    unsigned long value)
{
    const HRESULT hr = Rp9SendRenderState(device, stateID, value, m_DepthBiasZBits);
    if (SUCCEEDED(hr))
    {
        m_Entries[stateID].pending = value;
        m_Entries[stateID].cached = value;
    }
    return hr;
}

static bool g_RsQueueOverflowReported = false;

// Disabled states ignore requests; the result indicates membership in this generation.
// RP8: FRp8RenderStateCache::MarkDirty
bool Rp9RenderStateCache::MarkDirty(unsigned int stateID, unsigned long value)
{
    Rp9RenderStateEntry& entry = m_Entries[stateID];
    if (entry.enabled == 0)
        return entry.generation == m_Generation;

    if (entry.generation != m_Generation && entry.cached != value)
    {
        if (m_DirtyCount < STATE_COUNT)
        {
            m_DirtyStates[m_DirtyCount] = stateID;
            ++m_DirtyCount;
            entry.generation = m_Generation;
        }
        else if (!g_RsQueueOverflowReported)
        {
            g_RsQueueOverflowReported = true;
            Rp9Fdump(FDUMP_ERROR, 0x41, "ERROR",
                     "critical error: too many renderstate requests", g_SrcStateCache);
        }
    }
    entry.pending = value;
    return entry.generation == m_Generation;
}

// RP8: FRp8RenderStateCache::Flush
void Rp9RenderStateCache::Flush(IDirect3DDevice9* device)
{
    for (unsigned long index = 0; index < m_DirtyCount; ++index)
    {
        const unsigned long stateID = m_DirtyStates[index];
        const Rp9RenderStateEntry& entry = m_Entries[stateID];
        if (entry.pending != entry.cached)
            Apply(device, stateID, entry.pending);
    }
    ResetGeneration();
}

// RP8: FRp8TransformCache::Commit
void Rp9TransformCache::Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type)
{
    if (m_Committed != 0)
        return;
    m_ApplyMarker = 0;
    m_Committed = 1;
    const HRESULT hr = device->SetTransform(type, reinterpret_cast<const D3DMATRIX*>(m_Values));
    m_Committed = hr >= 0 ? 1 : 0;
}

// RP8: FRp8DeviceStateCaches::ReadTextureStageState
unsigned long Rp9DeviceStateCaches::ReadTextureStageState(IDirect3DDevice9* device,
                                                         unsigned long stage,
                                                         unsigned long type)
{
    Rp9TextureStageState& entry = m_TextureStates[stage][type];
    if (entry.valid != 0)
        return entry.value;

    const HRESULT hr = Rp9GetStageState(device, stage, type, &entry.value);
    entry.valid = hr >= 0 ? 1 : 0;
    if (entry.valid == 0)
        entry.value = 0;
    return entry.value;
}

// RP8: FRp8StreamCache::Reset
void Rp9StreamCache::Reset()
{
    m_Fvf = 0;
    m_VertexBuffer = nullptr;
    m_IndexBuffer = nullptr;
    m_BaseVertex = 0xFFFFFFFF;
    memset(&m_Flags, 0, sizeof(m_Flags));
}

// RP8: FRp8StreamCache::SelectVertexStream
void Rp9StreamCache::SelectVertexStream(Rp9VB* buffer, unsigned long inFvf)
{
    if (buffer != m_VertexBuffer || inFvf != m_Fvf)
    {
        m_Flags.dirty = (unsigned char)(m_Flags.dirty | STREAM_DIRTY_VERTEX_SOURCE);
        m_VertexBuffer = buffer;
        m_Fvf = inFvf;
    }
}

// RP8: FRp8StreamCache::SelectIndices
void Rp9StreamCache::SelectIndices(Rp9IB* buffer, unsigned int inBaseVertex)
{
    if (buffer != m_IndexBuffer || inBaseVertex != m_BaseVertex)
    {
        m_Flags.dirty = (unsigned char)(m_Flags.dirty | STREAM_DIRTY_INDICES);
        m_IndexBuffer = buffer;
        m_BaseVertex = inBaseVertex;
    }
}

// RP8: FRp8TransformCache::StoreAffine
void Rp9TransformCache::StoreAffine(const Transform* xform)
{
    m_Values[0] = xform->rotation.e[0][0];
    m_Values[4] = xform->rotation.e[0][1];
    m_Values[8] = xform->rotation.e[0][2];
    m_Values[1] = xform->rotation.e[1][0];
    m_Values[5] = xform->rotation.e[1][1];
    m_Values[9] = xform->rotation.e[1][2];
    m_Values[2] = xform->rotation.e[2][0];
    m_Values[6] = xform->rotation.e[2][1];
    m_Values[10] = xform->rotation.e[2][2];
    m_Values[12] = xform->translation.x;
    m_Values[13] = xform->translation.y;
    m_Values[14] = xform->translation.z;
    m_Values[3] = 0.0f;
    m_Values[7] = 0.0f;
    m_Values[11] = 0.0f;
    m_Values[15] = 1.0f;
    m_Committed = 0;
}

// RP8: FRp8TransformCache::LoadAffine
void Rp9TransformCache::LoadAffine(Transform* out) const
{
    out->rotation.e[0][0] = m_Values[0];
    out->rotation.e[0][1] = m_Values[4];
    out->rotation.e[0][2] = m_Values[8];
    out->rotation.e[1][0] = m_Values[1];
    out->rotation.e[1][1] = m_Values[5];
    out->rotation.e[1][2] = m_Values[9];
    out->rotation.e[2][0] = m_Values[2];
    out->rotation.e[2][1] = m_Values[6];
    out->rotation.e[2][2] = m_Values[10];
    out->translation = {m_Values[12], m_Values[13], m_Values[14]};
}

// RP8: FRp8TransformCache::StoreTransposed
void Rp9TransformCache::StoreTransposed(const float* m16)
{
    m_Values[0] = m16[0];
    m_Values[4] = m16[1];
    m_Values[8] = m16[2];
    m_Values[12] = m16[3];
    m_Values[1] = m16[4];
    m_Values[5] = m16[5];
    m_Values[9] = m16[6];
    m_Values[13] = m16[7];
    m_Values[2] = m16[8];
    m_Values[6] = m16[9];
    m_Values[10] = m16[10];
    m_Values[14] = m16[11];
    m_Values[3] = m16[12];
    m_Values[7] = m16[13];
    m_Values[11] = m16[14];
    m_Values[15] = m16[15];
    m_Committed = 0;
}

// RP8: FRp8TransformCache::LoadTransposed
void Rp9TransformCache::LoadTransposed(float* out16) const
{
    out16[0] = m_Values[0];
    out16[1] = m_Values[4];
    out16[2] = m_Values[8];
    out16[3] = m_Values[12];
    out16[4] = m_Values[1];
    out16[5] = m_Values[5];
    out16[6] = m_Values[9];
    out16[7] = m_Values[13];
    out16[8] = m_Values[2];
    out16[9] = m_Values[6];
    out16[10] = m_Values[10];
    out16[11] = m_Values[14];
    out16[12] = m_Values[3];
    out16[13] = m_Values[7];
    out16[14] = m_Values[11];
    out16[15] = m_Values[15];
}
