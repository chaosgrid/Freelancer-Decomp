// CDirectX9's vertex and index buffers: the pooled dynamic vertex buffers and the IB and
// VB slots (create, destroy, resize, copy, lock, select).
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp, dx8_index_buffer.h and
// dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

// Constants local to this file.
namespace
{
    const char g_SrcDx8VertexBuffer[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_vertex_buffer.h";

    // Usage flags of the pooled vertex buffers.
    static const unsigned long VB_POOL_USAGE = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
} // namespace

// Every caller passes a live node.
// Retail: 0x06d1bc60
void Rp9VB::ReleaseGPU()
{
    if (GPU == nullptr)
        return;
    if (Locked != 0)
    {
        Locked = 0;
        GPU->Unlock();
    }
    GPU->Release();
    GPU = nullptr;
}

// The pool entry for fvf; a fresh node with VB_POOL_USAGE and everything else zero when there
// is none. (The original leaves LockStartVertex unset in the fresh node; every grow zeroes it
// before use.)
Rp9VB* CDirectX9::FindOrInsertPoolVB(unsigned int fvf)
{
    Rp9VB fresh = {};
    fresh.Flags = VB_POOL_USAGE;
    std::pair<std::map<unsigned long, Rp9VB>::iterator, bool> inserted =
        m_VBPool.insert(std::pair<const unsigned long, Rp9VB>(fvf, fresh));
    return &inserted.first->second;
}

// Grow the pooled buffer in blocks of 0x400 vertices.
void CDirectX9::GrowPoolVB(Rp9VB* wrapper, unsigned int fvf, unsigned int count)
{
    if (wrapper->GPU != nullptr && wrapper->Count >= count)
        return;
    m_VBPoolBytes -= FvfStride(wrapper->Fvf) * wrapper->Count;
    unsigned int newCount = wrapper->Count;
    if (newCount == 0)
        newCount = 0x400;
    if (newCount < count)
        newCount = count + 0x3FF;
    newCount = (newCount >> 10) << 10;
    wrapper->ReleaseGPU();
    wrapper->Fvf = fvf;
    wrapper->Count = newCount;
    wrapper->Used = 0;
    wrapper->LockStartVertex = 0;
    m_Device->CreateVertexBuffer(FvfStride(wrapper->Fvf) * wrapper->Count, wrapper->Flags, fvf,
                                D3DPOOL_DEFAULT, &wrapper->GPU, nullptr);
    m_VBPoolBytes += FvfStride(wrapper->Fvf) * wrapper->Count;
    if (wrapper == m_StreamCache.VertexBuffer)
        SelectVB(nullptr);
}

// Every pooled node goes through ReleaseGPU before the pool is emptied.
void CDirectX9::ReleasePoolVbs()
{
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    pool.clear();
}

// Ring-buffer offsets count 16-bit indices; outBits is required.
HRESULT Rp9IB::LockRange(unsigned int start, unsigned int count, void** outBits,
                           unsigned int* outStart, unsigned char sysLock)
{
    if (GPU == nullptr)
        return E_FAIL;
    if (count > Capacity)
        return E_FAIL;
    unsigned long lockFlags = sysLock != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    if ((Flags & D3DUSAGE_DYNAMIC) != 0)
    {
        if (Cursor + count > Capacity)
        {
            lockFlags |= D3DLOCK_DISCARD;
            Cursor = 0;
            start = 0;
        }
        else
        {
            lockFlags |= D3DLOCK_NOOVERWRITE;
            start = Cursor;
        }
    }
    const HRESULT hr = GPU->Lock(start * 2, count * 2, &LockedBits, lockFlags);
    if (hr < 0)
        return hr;

    if (outStart != nullptr)
        *outStart = start;
    *outBits = LockedBits;
    Cursor = start + count;
    return hr;
}

// SCRATCH_IB stands for the inline scratch node m_ScratchIB.
Rp9IB* CDirectX9::ResolveIBHandle(void* handle)
{
    if (handle == SCRATCH_IB)
        return &m_ScratchIB;
    return static_cast<Rp9IB*>(handle);
}

// Retail: 0x06d12d4e
Genresult DACOM_API CDirectX9::CreateIB(unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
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
    // Cursor is not written here; ResizeIB below zeroes it before anyone reads it.
    Rp9IB* wrapper = new Rp9IB;
    wrapper->Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->GPU = nullptr;
    wrapper->LockedBits = nullptr;
    wrapper->Next = nullptr;
    wrapper->Prev = nullptr;
    wrapper->Capacity = 0;
    // Append to the IB list.
    Rp9IBList* list = &m_IBList;
    Rp9IB* oldLast = list->Last;
    list->Last = wrapper;
    if (oldLast == nullptr)
        list->First = wrapper;
    else
        oldLast->Next = wrapper;
    wrapper->Next = nullptr;
    wrapper->Prev = oldLast;
    list->Count += 1;
    const Genresult hr = ResizeIB(wrapper, count);
    if ((HRESULT)hr < 0)
        FdumpHr("create_ib: %s", (HRESULT)hr, 4363);
    // *out gets the node even when the resize failed (the node stays in the list).
    *out = (unsigned int*)(wrapper);
    return hr;
}

// handle points at the caller's handle variable.
// Retail: 0x06d13002
Genresult DACOM_API CDirectX9::DestroyIB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4372, "WARNING",
                 "destroy_index_buffer() called outside of device lifetime");
        return GR_GENERIC;
    }
    // *handle is cleared before the null test.
    if (*handle == SCRATCH_IB)
        return GR_GENERIC;
    Rp9IB* wrapper = static_cast<Rp9IB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_GENERIC;
    // A selected IB is deselected first.
    if (wrapper == m_StreamCache.IndexBuffer)
        SelectIB(nullptr, 0, 0, 0);
    Rp9IBList* list = &m_IBList;
    if (wrapper->Prev == nullptr)
        list->First = wrapper->Next;
    else
        wrapper->Prev->Next = wrapper->Next;
    if (wrapper->Next == nullptr)
        list->Last = wrapper->Prev;
    else
        wrapper->Next->Prev = wrapper->Prev;
    list->Count -= 1;
    ReleaseIBGPU(wrapper);
    delete wrapper;
    return GR_OK;
}

// Retail: 0x06d131b2
Genresult DACOM_API CDirectX9::ResizeIB(void* a, unsigned int count)
{
    Rp9IB* wrapper = static_cast<Rp9IB*>(a);
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4401, "WARNING", "resize() called outside of device lifetime");
        return GR_GENERIC;
    }
    if (wrapper == nullptr || wrapper == SCRATCH_IB)
        return (Genresult)E_FAIL;
    if (wrapper->GPU != nullptr && count == wrapper->Capacity)
        return GR_OK;
    ReleaseIBGPU(wrapper);
    wrapper->Capacity = count;
    wrapper->Cursor = 0;
    const unsigned int bytes = count * 2;
    const HRESULT hr = device->CreateIndexBuffer(bytes, wrapper->Flags, D3DFMT_INDEX16,
                                                 D3DPOOL_DEFAULT, &wrapper->GPU, nullptr);
    if (hr < 0)
        FdumpIBCreate(hr, bytes);
    return (Genresult)hr;
}

// Retail: 0x06d13847
Genresult DACOM_API CDirectX9::CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData,
                                           unsigned int count)
{
    // SCRATCH_IB resolves to the inline scratch IB.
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
    // SWAP_FLAG_USE_SYSLOCK in m_SwapFlags lets the lock take the system lock.
    const HRESULT hr = wrapper->LockRange(*inOutStart, count, &lockedBits, &start,
                                   (unsigned char)((m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0));
    if (hr >= 0)
    {
        memcpy(lockedBits, srcData, count * 2);
        wrapper->LockedBits = nullptr;
        wrapper->GPU->Unlock();
    }
    if (hr < 0)
        FdumpHr("copy_indices: %s", hr, 4488);
    if (hr >= 0)
        *inOutStart = start;
    return (Genresult)hr;
}

// Retail: 0x06d134ec
Genresult DACOM_API CDirectX9::LockIB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    // SCRATCH_IB resolves to the inline scratch IB.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4419, "WARNING", "lock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null node returns E_FAIL with no dump; out is not tested. Any lock failure, including a
    // missing GPU buffer and count > Capacity, dumps "ib_lock".
    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr)
        return (Genresult)E_FAIL;
    unsigned int start = 0;
    if (offset != nullptr)
        start = *offset;
    const HRESULT hr = wrapper->LockRange(start, count, out, offset,
                                   (unsigned char)((m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0));
    if (hr < 0)
        FdumpHr("ib_lock: %s", hr, 4442);
    return (Genresult)hr;
}

// Retail: 0x06d13794
Genresult DACOM_API CDirectX9::UnlockIB(void* handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4450, "WARNING", "unlock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // GPU is not tested.
    if (handle == nullptr)
        return (Genresult)E_FAIL;
    Rp9IB* wrapper = ResolveIBHandle(handle);
    wrapper->LockedBits = nullptr;
    const HRESULT hr = wrapper->GPU->Unlock();
    return (Genresult)hr;
}

// Retail: 0x06d13bce
Genresult DACOM_API CDirectX9::SelectIB(void* handle, unsigned int baseVertexIndex,
                                        unsigned int /*Unused3*/, unsigned int /*Unused4*/)
{
    // This only marks the stream block; the next draw calls SetIndices.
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
        Rp9IB* prevIB = cache.IndexBuffer;
        const unsigned int prevBase = cache.BaseVertex;
        if (prevIB != nullptr || prevBase != 0)
        {
            cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty | STREAM_DIRTY_INDICES);
            cache.IndexBuffer = nullptr;
            cache.BaseVertex = 0;
        }
        return (Genresult)E_FAIL;
    }

    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr || wrapper->GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9IB* current = cache.IndexBuffer;
    const unsigned int currentBase = cache.BaseVertex;
    if (wrapper != current || baseVertex != currentBase)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty | STREAM_DIRTY_INDICES);
        cache.IndexBuffer = wrapper;
        cache.BaseVertex = baseVertex;
    }
    return GR_OK;
}

// Retail: 0x06d13d23
Genresult DACOM_API CDirectX9::GetIBCapacity(void* a, unsigned int* outCapacity)
{
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper == nullptr || outCapacity == nullptr)
        return (Genresult)E_FAIL;
    *outCapacity = wrapper->Capacity;
    return GR_OK;
}

// Retail: 0x06d13b69
Genresult DACOM_API CDirectX9::IsIBValid(void* a)
{
    if (a == nullptr)
        return GR_OK;
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper != nullptr && wrapper->GPU != nullptr)
        return 1;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4048, "WARNING", "create_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // RP_BUFFER_DYNAMIC: the pooled buffer for fvf, grown when needed (which deselects it when
    // it was selected) and then selected on stream 0.
    if ((flags & RP_BUFFER_DYNAMIC) != 0)
    {
        Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
        *out = (unsigned int*)(wrapper);
        return GR_OK;
    }
    // LockStartVertex is left unset here; ResizeVB zeroes it before use.
    unsigned long usage = 0;
    if ((flags & RP_BUFFER_SOFTWARE_PROCESSING) != 0)
        usage |= D3DUSAGE_SOFTWAREPROCESSING;
    Rp9VB* wrapper = new Rp9VB;
    wrapper->Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->Fvf = 0;
    wrapper->Count = 0;
    wrapper->Used = 0;
    wrapper->Locked = 0;
    wrapper->Next = nullptr;
    wrapper->Prev = nullptr;
    wrapper->GPU = nullptr;
    // Append to the VB list.
    Rp9VBList* list = &m_VBList;
    Rp9VB* oldLast = list->Last;
    list->Last = wrapper;
    if (oldLast == nullptr)
        list->First = wrapper;
    else
        oldLast->Next = wrapper;
    wrapper->Next = nullptr;
    wrapper->Prev = oldLast;
    list->Count += 1;
    // ResizeVB always returns GR_OK, so there is no failure text here.
    const Genresult hr = ResizeVB(wrapper, fvf, count);
    if ((HRESULT)hr >= 0)
        *out = (unsigned int*)(wrapper);
    return hr;
}

// The argument points at the caller's handle variable: retail reads it, clears
// it, and only then tears the buffer down.
// Retail: 0x06d11db3
Genresult DACOM_API CDirectX9::DestroyVB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4081, "WARNING", "destroy_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // SHARED_VB returns GR_OK with the handle untouched.
    if (*handle == SHARED_VB)
        return GR_OK;
    Rp9VB* wrapper = static_cast<Rp9VB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_OK;
    // A pool buffer (D3DUSAGE_DYNAMIC, created with RP_BUFFER_DYNAMIC) is not destroyed here.
    if ((wrapper->Flags & D3DUSAGE_DYNAMIC) != 0)
        return GR_OK;
    // A selected VB is deselected first.
    if (wrapper == m_StreamCache.VertexBuffer)
        SelectVB(nullptr);
    Rp9VBList* list = &m_VBList;
    if (wrapper->Prev == nullptr)
        list->First = wrapper->Next;
    else
        wrapper->Prev->Next = wrapper->Next;
    if (wrapper->Next == nullptr)
        list->Last = wrapper->Prev;
    else
        wrapper->Next->Prev = wrapper->Prev;
    list->Count -= 1;
    wrapper->ReleaseGPU();
    delete wrapper;
    return GR_OK;
}

// Retail: 0x06d11f78
Genresult DACOM_API CDirectX9::ResizeVB(void* handle, unsigned int fvf, unsigned int count)
{
    IDirect3DDevice9* device = m_Device;
    // The text keeps the original's "ressize_vb" spelling.
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4112, "WARNING", "ressize_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == SHARED_VB || wrapper == nullptr)
        return GR_OK;
    wrapper->ReleaseGPU();
    wrapper->Fvf = fvf;
    wrapper->Count = count;
    wrapper->Used = 0;
    wrapper->LockStartVertex = 0;
    const unsigned int stride = FvfStride(wrapper->Fvf);
    const HRESULT hr = device->CreateVertexBuffer(
        stride * wrapper->Count, wrapper->Flags,
        fvf, D3DPOOL_DEFAULT, &wrapper->GPU, nullptr);
    if (hr < 0)
        FdumpHr("create_vb: %s", hr, 4123);
    // The hr is not returned: always 0.
    if (wrapper == m_StreamCache.VertexBuffer)
        SelectVB(nullptr);
    return GR_OK;
}

Genresult DACOM_API CDirectX9::CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* src, unsigned int startVertex, unsigned int count)
{
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);

    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4136, "WARNING", "copy_vertices() called outside of device lifetime");
        return GR_GENERIC;
    }
    HRESULT hr = (HRESULT)0xFFFFFFFF;
    if (wrapper == nullptr)
        return (Genresult)hr;

    // SHARED_VB stands for the pooled buffer of the source descriptor's FVF (src is read
    // unguarded), grown when needed and selected on stream 0.
    if (wrapper == SHARED_VB)
    {
        const unsigned int fvf = src->SrcFvf;
        wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
    }

    // A node that is already locked (Locked holds its data pointer) is written in place at
    // stride * offset with hr 0; otherwise LockVB locks count vertices and updates the offset.
    unsigned int offset = outOffset != nullptr ? *outOffset : 0;
    unsigned char* bits = nullptr;
    const unsigned int stride = FvfStride(wrapper->Fvf);
    const bool wasLocked = wrapper->Locked != 0;
    if (wasLocked)
    {
        bits = (unsigned char*)((uintptr_t)wrapper->Locked) + stride * offset;
        hr = 0;
    }
    else
    {
        hr = (HRESULT)(LockVB(wrapper, &offset, (void**)(&bits), count));
    }
    if (hr < 0)
        return (Genresult)hr;

    // CopyVertexData adds startVertex back; a node locked here is unlocked again, Unlock's hr
    // being the result.
    bits -= stride * startVertex;
    CopyVertexData(bits, wrapper->Fvf, src, startVertex, count);
    if (!wasLocked)
    {
        wrapper->Locked = 0;
        hr = wrapper->GPU->Unlock();
    }
    if (outOffset != nullptr)
        *outOffset = offset;
    return (Genresult)hr;
}

// Retail: 0x06d126bb
Genresult DACOM_API CDirectX9::LockVB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4189, "WARNING", "lock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null or -1 node returns E_FAIL with no text.
    HRESULT hr = E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == SHARED_VB)
        return (Genresult)hr;
    // The caller's offset is taken as a BYTE offset (it is not scaled); on success the vertex
    // index is written back.
    unsigned int startBytes = offset != nullptr ? *offset : 0;
    const bool sysLock = (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0;
    if (wrapper->GPU == nullptr)
        hr = E_FAIL;
    else if (wrapper->Count < count)
    {
        // dx8_vertex_buffer.h line 0xa9.
        char text[0x2000];
        _snprintf(text, sizeof(text),
                  "vertex buffer %x at %d verts too small to hold requested locked verts %d",
                  (unsigned int)((UINT_PTR)wrapper->GPU),
                  (int)wrapper->Count, (int)count);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_NOTICE, 169, "NOTICE", text, g_SrcDx8VertexBuffer);
        hr = E_FAIL;
    }
    else
    {
        const unsigned int stride = FvfStride(wrapper->Fvf);
        const unsigned int capacityBytes = stride * wrapper->Count;
        const unsigned int requestBytes = count * stride;
        unsigned long lockFlags = sysLock ? 0ul : D3DLOCK_NOSYSLOCK;
        // D3DUSAGE_DYNAMIC: a ring that restarts at 0 with DISCARD when full, else appends
        // with NOOVERWRITE.
        if ((wrapper->Flags & D3DUSAGE_DYNAMIC) != 0)
        {
            if (wrapper->Used + requestBytes > capacityBytes)
            {
                wrapper->Used = 0;
                wrapper->LockStartVertex = 0;
                lockFlags |= D3DLOCK_DISCARD;
                startBytes = 0;
            }
            else
            {
                lockFlags |= D3DLOCK_NOOVERWRITE;
                startBytes = wrapper->Used;
            }
        }
        // The data pointer lands in Locked, which doubles as the "locked" marker everywhere else.
        hr = wrapper->GPU->Lock(startBytes, requestBytes,
                                (void**)(&wrapper->Locked), lockFlags);
        if (hr >= 0)
        {
            wrapper->LockStartVertex = startBytes / stride;
            if (offset != nullptr)
                *offset = wrapper->LockStartVertex;
            *out = (void*)((UINT_PTR)wrapper->Locked);
            wrapper->Used = startBytes + requestBytes;
        }
    }
    // Also reached by the two early failures.
    if (hr < 0)
        FdumpHr("vb_lock: %s", hr, 4213);
    return (Genresult)hr;
}

// Retail: 0x06d12a8b
Genresult DACOM_API CDirectX9::UnlockVB(void* handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4222, "WARNING", "unlock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // The buffer pointer is not tested.
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == SHARED_VB)
        return (Genresult)E_FAIL;
    wrapper->Locked = 0;
    return (Genresult)(wrapper->GPU->Unlock());
}

// Retail: 0x06d12b30
Genresult DACOM_API CDirectX9::UnsupportedVertexBufferOperation(void* /*Handle*/)
{
    return (Genresult)0xFFFFFFF9;
}

// Retail: 0x06d12b9d
Genresult DACOM_API CDirectX9::SelectVB(void* handle)
{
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
        cache.Fvf = 0;
        cache.VertexBuffer = nullptr;
        cache.IndexBuffer = nullptr;
        cache.BaseVertex = 0xFFFFFFFF;
        memset(&cache.Flags, 0, sizeof(cache.Flags));
        return (Genresult)E_FAIL;
    }

    // SHARED_VB means the node already selected. The device is not called here; the next draw
    // binds the stream.
    Rp9VB* wrapper = nullptr;
    if (handle == SHARED_VB)
        wrapper = cache.VertexBuffer;
    else
        wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper->GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9VB* current = cache.VertexBuffer;
    const unsigned long overrideFvf = cache.Fvf;
    if (wrapper != current || overrideFvf != 0)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty | STREAM_DIRTY_VERTEX_SOURCE);
        cache.VertexBuffer = wrapper;
        cache.Fvf = 0;
    }
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount)
{
    if (handle == nullptr || handle == SHARED_VB)
        return (Genresult)E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper->GPU == nullptr)
        return (Genresult)E_FAIL;
    Genresult result = (Genresult)E_FAIL;
    if (outFvf != nullptr)
    {
        *outFvf = wrapper->Fvf;
        result = GR_OK;
    }
    if (outCount != nullptr)
    {
        *outCount = wrapper->Count;
        result = GR_OK;
    }
    return result;
}

Genresult DACOM_API CDirectX9::IsVBValid(void* a)
{
    if (a == nullptr)
        return GR_OK;
    if (a == SHARED_VB)
        return 1;
    Rp9VB* wrapper = static_cast<Rp9VB*>(a);
    return (wrapper->GPU != nullptr) ? (Genresult)(1) : GR_OK;
}
