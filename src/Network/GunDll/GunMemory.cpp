// Tagged process-heap blocks, the library's operator new / delete, fixed-size pools and blobs.
//
// Retail: gundll.dll, operator new / delete (0x10001d20..0x10001d8f), heap blocks and pools
// (0x1000c140..0x1000c64f).

#include "GunMemory.h"

#include <string.h>

// Retail: 0x1000c1b0
void* GunHeapAlloc(unsigned long size)
{
    unsigned long* const block =
        static_cast<unsigned long*>(HeapAlloc(GetProcessHeap(), 0, size + 0xc));
    if (block == nullptr)
        return nullptr;
    block[1] = size;
    block[0] = GUN_HEAP_TAG_MEM;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(block) + size + 8) = GUN_HEAP_TAG_END;
    return block + 2;
}

// Retail: 0x1000c290
void GunHeapFree(void* data)
{
    if (data == nullptr)
        return;
    unsigned long* const block = static_cast<unsigned long*>(data) - 2;
    if (block[0] != GUN_HEAP_TAG_MEM)
        return;
    block[0] = GUN_HEAP_TAG_FREE;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(block) + block[1] + 8) = 0;
    HeapFree(GetProcessHeap(), 0, block);
}

// Retail: 0x10001d20
void* GunAllocBlock(unsigned long size)
{
    long* const header = static_cast<long*>(GunHeapAlloc(size + 8));
    if (header == nullptr)
        return nullptr;
    header[0] = GUN_ALLOC_TAG_HEAP;
    return header + 2;
}

// Retail: 0x10001d50
void* GunAlloc(size_t size)
{
    return GunAllocBlock((unsigned long)size);
}

// Retail: 0x10001d60
void GunFree(void* data)
{
    if (data == nullptr)
        return;
    long* const header = static_cast<long*>(data) - 2;
    if (header[0] == GUN_ALLOC_TAG_POOL)
    {
        GunPool::FreeTaggedElement(reinterpret_cast<GunPool*>(header[1]), data);
    }
    else if (header[0] == GUN_ALLOC_TAG_HEAP)
    {
        header[0] = GUN_ALLOC_TAG_FREED;
        GunHeapFree(header);
    }
}

// The library's operator new is 0x10001d50 and its operator delete 0x10001d60; the library's own
// objects are created with the nothrow form, which returns null as the original does. The other
// forms forward to the same two functions (port-only: VC6 has one form of each); the throwing
// form throws when the allocation fails.
void* __cdecl operator new(size_t size)
{
    void* const data = GunAlloc(size);
    if (data == nullptr)
        throw std::bad_alloc();
    return data;
}

void* __cdecl operator new[](size_t size)
{
    return operator new(size);
}

void* __cdecl operator new(size_t size, const std::nothrow_t&) noexcept
{
    return GunAlloc(size);
}

void* __cdecl operator new[](size_t size, const std::nothrow_t&) noexcept
{
    return GunAlloc(size);
}

void __cdecl operator delete(void* data) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data) noexcept
{
    GunFree(data);
}

void __cdecl operator delete(void* data, size_t) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data, size_t) noexcept
{
    GunFree(data);
}

void __cdecl operator delete(void* data, const std::nothrow_t&) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data, const std::nothrow_t&) noexcept
{
    GunFree(data);
}

// 0x1000c140. Retail calls operator delete with null on both paths (0x1000c15e, 0x1000c197).
HRESULT GunCreateBlob(GunBlob** blob, unsigned long length, const void* data)
{
    GunBlob* const newBlob = static_cast<GunBlob*>(GunAlloc(length + 8));
    if (newBlob == nullptr)
    {
        GunFree(nullptr);
        return E_OUTOFMEMORY;
    }
    newBlob->Bytes = reinterpret_cast<unsigned char*>(newBlob + 1);
    newBlob->Length = length;
    memcpy(newBlob + 1, data, length);
    *blob = newBlob;
    GunFree(nullptr);
    return S_OK;
}

// A block holds a link word, the elements and 12 bytes of slack: as many elements as
// fit into the smallest number of whole pages that holds m_ElementsPerBlock of them.
// Retail: 0x1000c2e0
GunPool::GunPool(unsigned long elementSize, unsigned long elementsPerBlockIn, BOOL useGuardsIn)
{
    if (elementSize < 4)
        elementSize = 4;
    if (elementsPerBlockIn == 0)
        elementsPerBlockIn = 1;
    const unsigned long alignedSize = (elementSize + 3) & ~3UL;
    m_Outstanding = 0;
    m_Blocks = nullptr;
    m_Cached = nullptr;
    m_FreeList = nullptr;
    m_UseGuards = useGuardsIn;
    if (useGuardsIn == FALSE)
    {
        m_Stride = alignedSize;
        m_EndTagOffset = 0;
    }
    else
    {
        m_Stride = alignedSize + 8;
        m_EndTagOffset = alignedSize;
    }
    InitializeCriticalSection(&m_Lock);

    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const unsigned long needed = m_Stride * elementsPerBlockIn + 0x10;
    unsigned long pages = needed / info.dwPageSize;
    for (unsigned long bytes = info.dwPageSize * pages; bytes < needed; bytes += info.dwPageSize)
        ++pages;
    m_ElementsPerBlock = (info.dwPageSize * pages - 0x10) / m_Stride;
    m_BlockSize = m_ElementsPerBlock * m_Stride + 0x10;
}

// Retail: 0x1000c3a0
GunPool::~GunPool()
{
    EnterCriticalSection(&m_Lock);
    void* block = m_Blocks;
    while (block != nullptr)
    {
        void* const next = *static_cast<void**>(block);
        GunHeapFree(block);
        block = next;
    }
    DeleteCriticalSection(&m_Lock);
}

// Retail: 0x1000c3d0
HRESULT GunPool::Grow()
{
    EnterCriticalSection(&m_Lock);
    if (!AddBlock())
    {
        LeaveCriticalSection(&m_Lock);
        return E_OUTOFMEMORY;
    }
    LeaveCriticalSection(&m_Lock);
    return S_OK;
}

// An element taken from the free list gets 0xeeeeeeee in its link word; the cached
// element keeps its link word. The count is raised before the guard check, also when the check
// then fails.
// Retail: 0x1000c410
void* GunPool::Alloc()
{
    unsigned long* element =
        static_cast<unsigned long*>(InterlockedExchangePointer(&m_Cached, nullptr));
    if (element == nullptr)
    {
        EnterCriticalSection(&m_Lock);
        if (m_FreeList == nullptr && !AddBlock())
        {
            LeaveCriticalSection(&m_Lock);
            return nullptr;
        }
        element = static_cast<unsigned long*>(m_FreeList);
        m_FreeList = *reinterpret_cast<void**>(element);
        element[0] = 0xeeeeeeee;
        LeaveCriticalSection(&m_Lock);
    }
    InterlockedIncrement(&m_Outstanding);
    if (m_UseGuards == FALSE)
        return element;

    unsigned long* const endTag =
        reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(element) + m_EndTagOffset);
    if (element[-1] != GUN_POOL_TAG_FREE)
        return nullptr;
    if (*endTag != GUN_POOL_TAG_END)
        return nullptr;
    element[-1] = GUN_POOL_TAG_USED;
    *endTag = GUN_POOL_TAG_END;
    return element;
}

// The freed element goes into the cache; the element it displaces goes onto the free
// list.
// Retail: 0x1000c4c0
void GunPool::Free(void* elementIn)
{
    unsigned long* const element = static_cast<unsigned long*>(elementIn);
    if (m_UseGuards != FALSE)
    {
        if (element[-1] != GUN_POOL_TAG_USED)
            return;
        if (*reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(element) + m_EndTagOffset) !=
            GUN_POOL_TAG_END)
            return;
        element[-1] = GUN_POOL_TAG_FREE;
    }
    void* const displaced = InterlockedExchangePointer(&m_Cached, element);
    if (displaced != nullptr)
    {
        EnterCriticalSection(&m_Lock);
        *static_cast<void**>(displaced) = m_FreeList;
        m_FreeList = displaced;
        LeaveCriticalSection(&m_Lock);
    }
    InterlockedDecrement(&m_Outstanding);
}

// Retail: 0x1000c530
void GunPool::FreeTaggedElement(GunPool* pool, void* data)
{
    long* const header = static_cast<long*>(data) - 2;
    header[0] = GUN_ALLOC_TAG_FREED;
    header[1] = 0;
    pool->Free(header);
}

// The block is filled with 0xee; its first word links it into Blocks, the elements
// follow and are pushed onto the free list in address order (so the last one is taken first).
// Retail: 0x1000c590
BOOL GunPool::AddBlock()
{
    unsigned char* const block = static_cast<unsigned char*>(GunHeapAlloc(m_BlockSize));
    if (block == nullptr)
        return FALSE;
    memset(block, 0xee, m_BlockSize);
    *reinterpret_cast<void**>(block) = m_Blocks;
    m_Blocks = block;
    unsigned char* element = block + 4;
    if (m_UseGuards == FALSE)
    {
        for (unsigned long index = 0; index < m_ElementsPerBlock; ++index)
        {
            *reinterpret_cast<void**>(element) = m_FreeList;
            m_FreeList = element;
            element += m_Stride;
        }
    }
    else
    {
        for (unsigned long index = 0; index < m_ElementsPerBlock; ++index)
        {
            reinterpret_cast<unsigned long*>(element)[0] = GUN_POOL_TAG_FREE;
            *reinterpret_cast<unsigned long*>(element + m_EndTagOffset + 4) = GUN_POOL_TAG_END;
            reinterpret_cast<void**>(element)[1] = m_FreeList;
            m_FreeList = element + 4;
            element += m_Stride;
        }
    }
    return TRUE;
}
