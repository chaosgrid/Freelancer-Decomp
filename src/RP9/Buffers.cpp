// CDirectX9's vertex and index buffers: the pooled dynamic vertex buffers and the IB and
// VB slots (create, destroy, resize, copy, lock, select).
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\dx8_index_buffer.h and dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

// Helpers local to this file.
namespace
{
    // __FILE__ string pushed by the retail FDUMP sites (read from rp8.dll .data).
    const char g_SrcDx8VertexBuffer[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_vertex_buffer.h";

    // RP8's buffer lists (kOffVbList 0x22E4 / kOffIbList 0x22F0), the scratch IB node (+0x14C)
    // and the pipeline-state slots (kOffViewspaceLights 0x3A8, kOffStageCount 0x39C) are the
    // named members m_VBList, m_IBList, m_ScratchIB and m_PipelineStates of CDirectX9 (RP9Internal.h).

    // FUN_06d1b480(0x200): Flags = 0x200|8 (D3DUSAGE_DYNAMIC|WRITEONLY).
    static const unsigned long VB_POOL_USAGE = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
} // namespace

// FUN_06d1bc60 (thiscall on the VB node). Every caller passes a live node.
// RP8: FRp8Vb::ReleaseGPU
void Rp9VB::ReleaseGPU()
{
    if (m_GPU == nullptr)
        return;
    if (m_Locked != 0)
    {
        m_Locked = 0;
        m_GPU->Unlock();
    }
    m_GPU->Release();
    m_GPU = nullptr;
}

// FUN_06d19aa0 (VC6 map insert) of the pair {Fvf, FUN_06d1b480(0x200)}: the pool entry for
// Fvf, a fresh {Flags 0x200|8, everything else 0} node when there is none. (Retail's
// temporary leaves +0x1C uninitialized; every grow zeroes it before use.)
// RP8: FDirectX8::FindOrInsertPoolVB
Rp9VB* CDirectX9::FindOrInsertPoolVB(unsigned int fvf)
{
    Rp9VB fresh = {};
    fresh.m_Flags = VB_POOL_USAGE;
    std::pair<std::map<unsigned long, Rp9VB>::iterator, bool> inserted =
        m_VBPool.insert(std::pair<const unsigned long, Rp9VB>(fvf, fresh));
    return &inserted.first->second;
}

// Grow the pooled buffer in blocks of 0x400 vertices.
// RP8: FDirectX8::GrowPoolVB
void CDirectX9::GrowPoolVB(Rp9VB* wrapper, unsigned int fvf, unsigned int count)
{
    if (wrapper->m_GPU != nullptr && wrapper->m_Count >= count)
        return;
    m_VBPoolBytes -= FvfStride(wrapper->m_Fvf) * wrapper->m_Count;
    unsigned int newCount = wrapper->m_Count;
    if (newCount == 0)
        newCount = 0x400;
    if (newCount < count)
        newCount = count + 0x3FF;
    newCount = (newCount >> 10) << 10;
    wrapper->ReleaseGPU();
    wrapper->m_Fvf = fvf;
    wrapper->m_Count = newCount;
    wrapper->m_Used = 0;
    wrapper->m_LockStartVertex = 0;
    m_Device->CreateVertexBuffer(FvfStride(wrapper->m_Fvf) * wrapper->m_Count, wrapper->m_Flags, fvf,
                                D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    m_VBPoolBytes += FvfStride(wrapper->m_Fvf) * wrapper->m_Count;
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
}

// The destructor's FUN_06d1a780 over the pool: every node's value goes through
// FUN_06d1bc60 before the node is freed.
// RP8: FDirectX8::ReleasePoolVbs
void CDirectX9::ReleasePoolVbs()
{
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    pool.clear();
}

// Ring-buffer offsets count 16-bit indices; OutBits is required.
// RP8: FRp8Ib::LockRange
HRESULT Rp9IB::LockRange(unsigned int start, unsigned int count, void** outBits,
                           unsigned int* outStart, unsigned char sysLock)
{
    if (m_GPU == nullptr)
        return E_FAIL;
    if (count > m_Capacity)
        return E_FAIL;
    unsigned long lockFlags = sysLock != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    if ((m_Flags & D3DUSAGE_DYNAMIC) != 0)
    {
        if (m_Cursor + count > m_Capacity)
        {
            lockFlags |= D3DLOCK_DISCARD;
            m_Cursor = 0;
            start = 0;
        }
        else
        {
            lockFlags |= D3DLOCK_NOOVERWRITE;
            start = m_Cursor;
        }
    }
    const HRESULT hr = m_GPU->Lock(start * 2, count * 2, &m_LockedBits, lockFlags);
    if (hr < 0)
        return hr;

    if (outStart != nullptr)
        *outStart = start;
    *outBits = m_LockedBits;
    m_Cursor = start + count;
    return hr;
}

// RP8: ResolveIBHandle (a free function there: Handle==-1 -> IbThis + 0x140 = object +0x14C,
// the inline scratch node).
Rp9IB* CDirectX9::ResolveIBHandle(void* handle)
{
    if (handle == (void*)((intptr_t)(-1)))
        return &m_ScratchIB;
    return static_cast<Rp9IB*>(handle);
}

// RP8: FDirectX8::CreateIB
Genresult DACOM_API CDirectX9::CreateIB(unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
    // FUN_06d12d4e (sub = object+0xC).
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4347, "WARNING",
                 "create_index_buffer() called outside of device lifetime");
        return GR_GENERIC;
    }
    unsigned long usage = 0;
    if ((flags & RP_BUFFER_DYNAMIC) != 0)
        usage |= D3DUSAGE_DYNAMIC;
    if ((flags & RP_BUFFER_SOFTWARE_PROCESSING) != 0)
        usage |= D3DUSAGE_SOFTWAREPROCESSING;
    // operator new(0x1c). +0x14 (Cursor) is not written here; ResizeIB below zeroes it before
    // anyone reads it.
    Rp9IB* wrapper = new Rp9IB;
    wrapper->m_Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->m_GPU = nullptr;
    wrapper->m_LockedBits = nullptr;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = nullptr;
    wrapper->m_Capacity = 0;
    // Append to the IB list (object+0x22F0).
    Rp9IBList* list = &m_IBList;
    Rp9IB* oldLast = list->last;
    list->last = wrapper;
    if (oldLast == nullptr)
        list->first = wrapper;
    else
        oldLast->m_Next = wrapper;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = oldLast;
    list->count += 1;
    const Genresult hr = ResizeIB(wrapper, count);
    if ((HRESULT)hr < 0)
        FdumpHr("create_ib: %s", (HRESULT)hr, 4363);
    // *Out = node even when resize failed (the node stays in the list).
    *out = (unsigned int*)(wrapper);
    return hr;
}

// FUN_06d13002: Handle points at the caller's handle variable.
// RP8: FDirectX8::DestroyIB
Genresult DACOM_API CDirectX9::DestroyIB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4372, "WARNING",
                 "destroy_index_buffer() called outside of device lifetime");
        return GR_GENERIC;
    }
    // *H is cleared before the null test.
    if (*handle == (void*)((intptr_t)-1))
        return GR_GENERIC;
    Rp9IB* wrapper = static_cast<Rp9IB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_GENERIC;
    // The selected IB -> select_ib(0,0,0,0) through the vtable.
    if (wrapper == m_StreamCache.m_IndexBuffer)
        SelectIB(nullptr, 0, 0, 0);
    Rp9IBList* list = &m_IBList;
    if (wrapper->m_Prev == nullptr)
        list->first = wrapper->m_Next;
    else
        wrapper->m_Prev->m_Next = wrapper->m_Next;
    if (wrapper->m_Next == nullptr)
        list->last = wrapper->m_Prev;
    else
        wrapper->m_Next->m_Prev = wrapper->m_Prev;
    list->count -= 1;
    ReleaseIBGPU(wrapper);
    delete wrapper;
    return GR_OK;
}

// FUN_06d131b2.
// RP8: FDirectX8::ResizeIB
Genresult DACOM_API CDirectX9::ResizeIB(void* a, unsigned int count)
{
    Rp9IB* wrapper = static_cast<Rp9IB*>(a);
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4401, "WARNING", "resize() called outside of device lifetime");
        return GR_GENERIC;
    }
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9IB*>((intptr_t)-1))
        return (Genresult)E_FAIL;
    if (wrapper->m_GPU != nullptr && count == wrapper->m_Capacity)
        return GR_OK;
    ReleaseIBGPU(wrapper);
    wrapper->m_Capacity = count;
    wrapper->m_Cursor = 0;
    const unsigned int bytes = count * 2;
    const HRESULT hr = device->CreateIndexBuffer(bytes, wrapper->m_Flags, D3DFMT_INDEX16,
                                                 D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    if (hr < 0)
        FdumpIBCreate(hr, bytes);
    return (Genresult)hr;
}

// RP8: FDirectX8::CopyIndices
Genresult DACOM_API CDirectX9::CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData,
                                           unsigned int count)
{
    // FUN_06d13847. Handle -1 is the inline scratch IB.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4472, "WARNING", "copy_indices() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr)
        return (Genresult)E_FAIL;
    unsigned int* inOutStart = outOffset;
    void* lockedBits = nullptr;
    unsigned int start = 0;
    // RP8 byte [IbThis+0x11C] bit1 = m_SwapFlags USE_SYSLOCK.
    const HRESULT hr = wrapper->LockRange(*inOutStart, count, &lockedBits, &start,
                                   (unsigned char)((m_SwapFlags >> 1) & 1));
    if (hr >= 0)
    {
        memcpy(lockedBits, srcData, count * 2);
        wrapper->m_LockedBits = nullptr;
        wrapper->m_GPU->Unlock();
    }
    if (hr < 0)
        FdumpHr("copy_indices: %s", hr, 4488);
    if (hr >= 0)
        *inOutStart = start;
    return (Genresult)hr;
}

// RP8: FDirectX8::LockIB
Genresult DACOM_API CDirectX9::LockIB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    // FUN_06d134ec. Handle -1 is the inline scratch IB (object+0x14C).
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4419, "WARNING", "lock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null node -> E_FAIL with no dump. The body is FUN_06d1c660 inlined (Out not tested); any
    // lock failure, including Gpu == 0 and Count > Capacity, dumps "ib_lock".
    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr)
        return (Genresult)E_FAIL;
    unsigned int start = 0;
    if (offset != nullptr)
        start = *offset;
    const HRESULT hr = wrapper->LockRange(start, count, out, offset,
                                   (unsigned char)((m_SwapFlags >> 1) & 1));
    if (hr < 0)
        FdumpHr("ib_lock: %s", hr, 4442);
    return (Genresult)hr;
}

// RP8: FDirectX8::UnlockIB
Genresult DACOM_API CDirectX9::UnlockIB(void* handle)
{
    // FUN_06d13794.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4450, "WARNING", "unlock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // No Gpu test.
    if (handle == nullptr)
        return (Genresult)E_FAIL;
    Rp9IB* wrapper = ResolveIBHandle(handle);
    wrapper->m_LockedBits = nullptr;
    const HRESULT hr = wrapper->m_GPU->Unlock();
    return (Genresult)hr;
}

// RP8: FDirectX8::SelectIB
Genresult DACOM_API CDirectX9::SelectIB(void* handle, unsigned int baseVertexIndex,
                                        unsigned int /*Unused3*/, unsigned int /*Unused4*/)
{
    // FUN_06d13bce. Retail only marks the stream block; FUN_06d04138 calls SetIndices at the
    // next draw. RP8 [IbThis+0x178] = m_DeviceReady.
    const unsigned long ready = m_DeviceReady;
    // The device pointer is not read at all.
    if ((ready & 1) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 4520, "WARNING",
                 "select_ib() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }

    Rp9StreamCache& cache = m_StreamCache;
    const unsigned int baseVertex = baseVertexIndex;
    if (handle == nullptr)
    {
        Rp9IB* prevIB = cache.m_IndexBuffer;
        const unsigned int prevBase = cache.m_BaseVertex;
        if (prevIB != nullptr || prevBase != 0)
        {
            cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_INDICES);
            cache.m_IndexBuffer = nullptr;
            cache.m_BaseVertex = 0;
        }
        return (Genresult)E_FAIL;
    }

    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr || wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9IB* current = cache.m_IndexBuffer;
    const unsigned int currentBase = cache.m_BaseVertex;
    if (wrapper != current || baseVertex != currentBase)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_INDICES);
        cache.m_IndexBuffer = wrapper;
        cache.m_BaseVertex = baseVertex;
    }
    return GR_OK;
}

// FUN_06d13d23.
// RP8: FDirectX8::GetIBCapacity
Genresult DACOM_API CDirectX9::GetIBCapacity(void* a, unsigned int* outCapacity)
{
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper == nullptr || outCapacity == nullptr)
        return (Genresult)E_FAIL;
    *outCapacity = wrapper->m_Capacity;
    return GR_OK;
}

// RP8: FDirectX8::IsIBValid
Genresult DACOM_API CDirectX9::IsIBValid(void* a)
{
    // FUN_06d13b69.
    if (a == nullptr)
        return GR_OK;
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper != nullptr && wrapper->m_GPU != nullptr)
        return 1;
    return GR_OK;
}

// RP8: FDirectX8::CreateVB
Genresult DACOM_API CDirectX9::CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4048, "WARNING", "create_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // flags & 1 -> the pooled buffer for Fvf: find-or-insert, the inlined grow (select_vb(0)
    // only when it grew the selected node), FUN_06d1c770.
    if ((flags & RP_BUFFER_DYNAMIC) != 0)
    {
        Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
        *out = (unsigned int*)(wrapper);
        return GR_OK;
    }
    // operator new(0x24); +0x1c is left as allocated (ResizeVB zeroes it before use).
    unsigned long usage = 0;
    if ((flags & RP_BUFFER_SOFTWARE_PROCESSING) != 0)
        usage |= D3DUSAGE_SOFTWAREPROCESSING;
    Rp9VB* wrapper = new Rp9VB;
    wrapper->m_Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->m_Fvf = 0;
    wrapper->m_Count = 0;
    wrapper->m_Used = 0;
    wrapper->m_Locked = 0;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = nullptr;
    wrapper->m_GPU = nullptr;
    // Append to the VB list (object+0x22E4).
    Rp9VBList* list = &m_VBList;
    Rp9VB* oldLast = list->last;
    list->last = wrapper;
    if (oldLast == nullptr)
        list->first = wrapper;
    else
        oldLast->m_Next = wrapper;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = oldLast;
    list->count += 1;
    // resize_vb always returns 0. No hr text here.
    const Genresult hr = ResizeVB(wrapper, fvf, count);
    if ((HRESULT)hr >= 0)
        *out = (unsigned int*)(wrapper);
    return hr;
}

// FUN_06d11db3. The argument points at the caller's handle variable: retail reads it, clears
// it, and only then tears the buffer down.
// RP8: FDirectX8::DestroyVB
Genresult DACOM_API CDirectX9::DestroyVB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4081, "WARNING", "destroy_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // *H == -1 -> 0 with the handle untouched.
    if (*handle == (void*)((intptr_t)-1))
        return GR_OK;
    Rp9VB* wrapper = static_cast<Rp9VB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_OK;
    // A pool buffer (usage bit 0x200, create_vb flags&1) is not destroyed here.
    if ((wrapper->m_Flags & D3DUSAGE_DYNAMIC) != 0)
        return GR_OK;
    // The selected VB -> select_vb(0) through the vtable.
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
    Rp9VBList* list = &m_VBList;
    if (wrapper->m_Prev == nullptr)
        list->first = wrapper->m_Next;
    else
        wrapper->m_Prev->m_Next = wrapper->m_Next;
    if (wrapper->m_Next == nullptr)
        list->last = wrapper->m_Prev;
    else
        wrapper->m_Next->m_Prev = wrapper->m_Prev;
    list->count -= 1;
    wrapper->ReleaseGPU();
    delete wrapper;
    return GR_OK;
}

// RP8: FDirectX8::ResizeVB
Genresult DACOM_API CDirectX9::ResizeVB(void* handle, unsigned int fvf, unsigned int count)
{
    IDirect3DDevice9* device = m_Device;
    // FUN_06d11f78. The text keeps retail's "ressize_vb" spelling.
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4112, "WARNING", "ressize_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == reinterpret_cast<Rp9VB*>((intptr_t)-1) || wrapper == nullptr)
        return GR_OK;
    wrapper->ReleaseGPU();
    wrapper->m_Fvf = fvf;
    wrapper->m_Count = count;
    wrapper->m_Used = 0;
    wrapper->m_LockStartVertex = 0;
    // FvfStride is inlined in retail.
    const unsigned int stride = FvfStride(wrapper->m_Fvf);
    const HRESULT hr = device->CreateVertexBuffer(
        stride * wrapper->m_Count, wrapper->m_Flags,
        fvf, D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    if (hr < 0)
        FdumpHr("create_vb: %s", hr, 4123);
    // The hr is not returned: always 0.
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
    return GR_OK;
}

// RP8: FDirectX8::CopyVertices
Genresult DACOM_API CDirectX9::CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* src, unsigned int startVertex, unsigned int count)
{
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);

    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4136, "WARNING", "copy_vertices() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d1228c.
    HRESULT hr = (HRESULT)0xFFFFFFFF;
    if (wrapper == nullptr)
        return (Genresult)hr;

    // node -1 -> the pooled buffer for the source descriptor's FVF ([desc+0x68], read
    // unguarded): find-or-insert, the grow (FUN_06d1b650), FUN_06d1c770 on the stream cache.
    if (wrapper == reinterpret_cast<Rp9VB*>((intptr_t)-1))
    {
        const unsigned int fvf = src->srcFvf;
        wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
    }

    // A node that is already locked (+0x10 holds its data pointer) is written in
    // place at stride * offset with hr 0; otherwise lock_vb (vtbl+0x1c) locks Count vertices and
    // updates the offset.
    unsigned int offset = outOffset != nullptr ? *outOffset : 0;
    unsigned char* bits = nullptr;
    const unsigned int stride = FvfStride(wrapper->m_Fvf);
    const bool wasLocked = wrapper->m_Locked != 0;
    if (wasLocked)
    {
        bits = (unsigned char*)((uintptr_t)wrapper->m_Locked) + stride * offset;
        hr = 0;
    }
    else
    {
        hr = (HRESULT)(LockVB(wrapper, &offset, (void**)(&bits), count));
    }
    if (hr < 0)
        return (Genresult)hr;

    // FUN_06d1f040 adds StartVertex back; a node locked here is unlocked again, Unlock's hr
    // being the result.
    bits -= stride * startVertex;
    CopyVertexData(bits, wrapper->m_Fvf, src, startVertex, count);
    if (!wasLocked)
    {
        wrapper->m_Locked = 0;
        hr = wrapper->m_GPU->Unlock();
    }
    if (outOffset != nullptr)
        *outOffset = offset;
    return (Genresult)hr;
}

// RP8: FDirectX8::LockVB
Genresult DACOM_API CDirectX9::LockVB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    // FUN_06d126bb.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4189, "WARNING", "lock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null or -1 node returns E_FAIL with no text.
    HRESULT hr = E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9VB*>((INT_PTR)-1))
        return (Genresult)hr;
    // The caller's offset is taken as a BYTE offset (it is not scaled); on success the vertex
    // index is written back.
    unsigned int startBytes = offset != nullptr ? *offset : 0;
    // RP8 [sub+0x118] = m_SwapFlags.
    const bool sysLock = ((m_SwapFlags >> 1) & 1) != 0;
    if (wrapper->m_GPU == nullptr)
        hr = E_FAIL;
    else if (wrapper->m_Count < count)
    {
        // dx8_vertex_buffer.h line 0xa9.
        char text[0x2000];
        _snprintf(text, sizeof(text),
                  "vertex buffer %x at %d verts too small to hold requested locked verts %d",
                  (unsigned int)((UINT_PTR)wrapper->m_GPU),
                  (int)wrapper->m_Count, (int)count);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_NOTICE, 169, "NOTICE", text, g_SrcDx8VertexBuffer);
        hr = E_FAIL;
    }
    else
    {
        const unsigned int stride = FvfStride(wrapper->m_Fvf);
        const unsigned int capacityBytes = stride * wrapper->m_Count;
        const unsigned int requestBytes = count * stride;
        unsigned long lockFlags = sysLock ? 0ul : D3DLOCK_NOSYSLOCK;
        // Dynamic (usage 0x200): a ring that restarts at 0 with DISCARD when full, else appends
        // with NOOVERWRITE.
        if ((wrapper->m_Flags & D3DUSAGE_DYNAMIC) != 0)
        {
            if (wrapper->m_Used + requestBytes > capacityBytes)
            {
                wrapper->m_Used = 0;
                wrapper->m_LockStartVertex = 0;
                lockFlags |= D3DLOCK_DISCARD;
                startBytes = 0;
            }
            else
            {
                lockFlags |= D3DLOCK_NOOVERWRITE;
                startBytes = wrapper->m_Used;
            }
        }
        // The data pointer lands in +0x10, which doubles as the "locked" marker everywhere else.
        hr = wrapper->m_GPU->Lock(startBytes, requestBytes,
                                (void**)(&wrapper->m_Locked), lockFlags);
        if (hr >= 0)
        {
            wrapper->m_LockStartVertex = startBytes / stride;
            if (offset != nullptr)
                *offset = wrapper->m_LockStartVertex;
            *out = (void*)((UINT_PTR)wrapper->m_Locked);
            wrapper->m_Used = startBytes + requestBytes;
        }
    }
    // Also reached by the two early failures.
    if (hr < 0)
        FdumpHr("vb_lock: %s", hr, 4213);
    return (Genresult)hr;
}

// RP8: FDirectX8::UnlockVB
Genresult DACOM_API CDirectX9::UnlockVB(void* handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4222, "WARNING", "unlock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d12a8b. The buffer pointer is not tested.
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9VB*>((INT_PTR)-1))
        return (Genresult)E_FAIL;
    wrapper->m_Locked = 0;
    return (Genresult)(wrapper->m_GPU->Unlock());
}

// RP8: FDirectX8::UnsupportedVertexBufferOperation
Genresult DACOM_API CDirectX9::UnsupportedVertexBufferOperation(void* /*Handle*/)
{
    // FUN_06d12b30: one explicit dword, unread.
    return (Genresult)0xFFFFFFF9;
}

// RP8: FDirectX8::SelectVB
Genresult DACOM_API CDirectX9::SelectVB(void* handle)
{
    // FUN_06d12b9d (IRPVertexBuffer this = object+0x10). RP8 [VbThis+0x174] = m_DeviceReady.
    const unsigned long ready = m_DeviceReady;
    // The device pointer is not read at all.
    if ((ready & 1) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 4265, "WARNING",
                 "select_vb() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }

    Rp9StreamCache& cache = m_StreamCache;
    if (handle == nullptr)
    {
        cache.m_Fvf = 0;
        cache.m_VertexBuffer = nullptr;
        cache.m_IndexBuffer = nullptr;
        cache.m_BaseVertex = 0xFFFFFFFF;
        memset(&cache.m_Flags, 0, sizeof(cache.m_Flags));
        return (Genresult)E_FAIL;
    }

    // -1 -> the node already selected. The device is not called here -- FUN_06d04138 binds the
    // stream at the next draw.
    Rp9VB* wrapper = nullptr;
    if (handle == (void*)((INT_PTR)-1))
        wrapper = cache.m_VertexBuffer;
    else
        wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9VB* current = cache.m_VertexBuffer;
    const unsigned long overrideFvf = cache.m_Fvf;
    if (wrapper != current || overrideFvf != 0)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_VERTEX_SOURCE);
        cache.m_VertexBuffer = wrapper;
        cache.m_Fvf = 0;
    }
    return GR_OK;
}

// RP8: FDirectX8::GetVBInfo
Genresult DACOM_API CDirectX9::GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount)
{
    if (handle == nullptr || handle == (void*)((intptr_t)(-1)))
        return (Genresult)E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;
    Genresult result = (Genresult)E_FAIL;
    if (outFvf != nullptr)
    {
        *outFvf = wrapper->m_Fvf;
        result = GR_OK;
    }
    if (outCount != nullptr)
    {
        *outCount = wrapper->m_Count;
        result = GR_OK;
    }
    return result;
}

// RP8: FDirectX8::IsVBValid
Genresult DACOM_API CDirectX9::IsVBValid(void* a)
{
    if (a == nullptr)
        return GR_OK;
    if (a == (void*)((intptr_t)(-1)))
        return 1;
    Rp9VB* wrapper = static_cast<Rp9VB*>(a);
    return (wrapper->m_GPU != nullptr) ? (Genresult)(1) : GR_OK;
}
