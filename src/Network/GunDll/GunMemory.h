// Memory of gundll.dll: tagged process-heap blocks, the library's operator new / delete, fixed-size
// element pools with a lock, the shared node pools, and length-prefixed byte blobs.
//
// A heap block is {'ZMem', size, data, 'ZEnd'}; operator new puts a further 8-byte header in
// front of the data ({-1, unused}; -2 marks a pool element, whose second word is its pool).
//
// Retail: gundll.dll, operator new / delete, heap blocks and pools, shared pools.

#pragma once

#include <windows.h>

#include <cstddef>
#include <new>

// Tags of a heap block and of a pool element with guards.
constexpr unsigned long GUN_HEAP_TAG_MEM = 0x6d654d5a;   // 'ZMem' in front of a live block
constexpr unsigned long GUN_HEAP_TAG_END = 0x646e455a;   // 'ZEnd' behind the data
constexpr unsigned long GUN_HEAP_TAG_FREE = 0x6572465a;  // 'ZFre' written when the block is freed
constexpr unsigned long GUN_POOL_TAG_FREE = 0x45524650;  // 'PFRE' in front of a free element
constexpr unsigned long GUN_POOL_TAG_USED = 0x4c4f4f50;  // 'POOL' in front of an allocated element
constexpr unsigned long GUN_POOL_TAG_END = 0x444e4550;   // 'PEND' behind an element's data

// Tags in front of the data of operator new.
constexpr long GUN_ALLOC_TAG_HEAP = -1;    // a heap block
constexpr long GUN_ALLOC_TAG_POOL = -2;    // a pool element; the next word is its GunPool
constexpr long GUN_ALLOC_TAG_FREED = -3;   // written when the block is freed

// A process-heap block of size data bytes between its tags; null when HeapAlloc fails.
void* GunHeapAlloc(unsigned long size);
// Frees a block of GunHeapAlloc; anything without the 'ZMem' tag is left alone.
void GunHeapFree(void* data);

// size bytes behind the 8-byte {-1, unused} header, in a heap block.
void* GunAllocBlock(unsigned long size);
// The library's operator new; the same as GunAllocBlock.
void* GunAlloc(size_t size);
// The library's operator delete: frees by the header tag; null and unknown tags are
// left alone.
void GunFree(void* data);

// A blob {length, pointer to the bytes, the bytes} copied from data, in one block of
// GunAlloc. Always E_OUTOFMEMORY or S_OK.
HRESULT GunCreateBlob(struct GunBlob** blob, unsigned long length, const void* data);

// The blob of GunCreateBlob: Length bytes at Bytes, which points just behind this header.
struct GunBlob
{
    unsigned long Length;
    unsigned char* Bytes;
};

// A pool of equal-sized elements in page-sized blocks. Elements are taken
// from a one-element cache first, then from the free list under the lock. With guards, every
// element carries a tag in front ('PFRE' free, 'POOL' allocated) and 'PEND' behind its data.
class GunPool
{
public:
    // elementSize at least 4, rounded up to 4; elementsPerBlock at least 1, then
    // raised to fill whole pages. No block is allocated yet.
    GunPool(unsigned long elementSize, unsigned long elementsPerBlock, BOOL useGuards);
    // Frees every block. Enters the lock and deletes it without leaving it.
    ~GunPool();

    // One more block, under the lock. E_OUTOFMEMORY when it cannot be allocated.
    HRESULT Grow();
    // One element; null when no block can be added, or with guards when the element's tags are
    // wrong.
    void* Alloc();
    // Returns element to the pool. With guards, an element whose tags are wrong is ignored.
    void Free(void* element);
    // Adds one block to the free list; called with the lock held. FALSE when the block cannot be
    // allocated.
    BOOL AddBlock();

    // Frees a block of operator new whose header says it is a pool element (tag -2): marks the
    // header freed and returns the element, header included.
    static void FreeTaggedElement(GunPool* pool, void* data);

private:
    unsigned long m_BlockSize;          // bytes per block: elements, link word, slack
    unsigned long m_ElementsPerBlock;
    unsigned long m_Stride;             // bytes per element, guards included
    volatile long m_Outstanding;        // allocated elements (interlocked)
    unsigned long m_EndTagOffset;       // offset of 'PEND' from the data; 0 without guards
    BOOL m_UseGuards;
    void* m_Blocks;                     // list of blocks, linked through their first word
    void* m_FreeList;                   // free elements, linked through their first word
    void* volatile m_Cached;            // one freed element kept outside the lock
    CRITICAL_SECTION m_Lock;
};

// A pool shared by every user of one element size, created by the first Acquire and deleted by
// the last Release (users counted from -1). Two in the library: 12-byte event queue links
// and 16-byte hash table nodes.
template <unsigned long elementSize>
struct GunSharedPool
{
    // The first user creates the pool with one block while later users wait for it.
    static void Acquire(unsigned long elementsPerBlock);
    // The last user deletes the pool.
    static void Release();

    static inline volatile long s_Users = -1;
    static inline GunPool* volatile s_Pool = nullptr;
    static inline volatile bool s_Ready = false;
};

typedef GunSharedPool<0x0c> GunQueueLinkPool;
typedef GunSharedPool<0x10> GunHashNodePool;

template <unsigned long elementSize>
void GunSharedPool<elementSize>::Acquire(unsigned long elementsPerBlock)
{
    if (InterlockedIncrement(&s_Users) != 0)
    {
        while (!s_Ready)
            Sleep(0);
        return;
    }
    while (s_Ready)
        Sleep(0);
    GunPool* const newPool = new (std::nothrow) GunPool(elementSize, elementsPerBlock, FALSE);
    if (newPool != nullptr)
    {
        if (newPool->Grow() >= 0)
        {
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&s_Pool), newPool);
            s_Ready = true;
            return;
        }
        delete newPool;
    }
    // Both instances undo the count of the 12-byte pool, as in the original: when the 16-byte
    // pool cannot be created, its count stays raised and later users wait for it forever.
    InterlockedDecrement(&GunQueueLinkPool::s_Users);
}

template <unsigned long elementSize>
void GunSharedPool<elementSize>::Release()
{
    if (!(InterlockedDecrement(&s_Users) < 0))
        return;

    GunPool* const oldPool = static_cast<GunPool*>(
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&s_Pool), nullptr));
    s_Ready = false;
    if (oldPool != nullptr)
        delete oldPool;
}
