// Memory of gundll.dll: tagged process-heap blocks, the library's operator new / delete, fixed-size
// element pools with a lock, the shared node pools, and length-prefixed byte blobs.
//
// A heap block is {'ZMem', size, data, 'ZEnd'}; operator new puts a further 8-byte header in
// front of the data ({-1, unused}; -2 marks a pool element, whose second word is its pool).
//
// Retail: gundll.dll, operator new / delete (0x10001d20..0x10001d8f), heap blocks and pools
// (0x1000c140..0x1000c64f), shared pools (0x1001ac80..0x1001af1f).

#pragma once

#include <windows.h>

#include <cstddef>
#include <new>

// Tags of a heap block (0x1000c1b0 / 0x1000c290) and of a pool element with guards (0x1000c590).
constexpr unsigned long GunHeapTagMem = 0x6d654d5a;   // 'ZMem' in front of a live block
constexpr unsigned long GunHeapTagEnd = 0x646e455a;   // 'ZEnd' behind the data
constexpr unsigned long GunHeapTagFree = 0x6572465a;  // 'ZFre' written when the block is freed
constexpr unsigned long GunPoolTagFree = 0x45524650;  // 'PFRE' in front of a free element
constexpr unsigned long GunPoolTagUsed = 0x4c4f4f50;  // 'POOL' in front of an allocated element
constexpr unsigned long GunPoolTagEnd = 0x444e4550;   // 'PEND' behind an element's data

// Tags in front of the data of operator new (0x10001d20, 0x10001d60).
constexpr long GunAllocTagHeap = -1;    // a heap block
constexpr long GunAllocTagPool = -2;    // a pool element; the next word is its CGunPool
constexpr long GunAllocTagFreed = -3;   // written when the block is freed

// 0x1000c1b0: a process-heap block of Size data bytes between its tags; null when HeapAlloc fails.
void* GunHeapAlloc(unsigned long Size);
// 0x1000c290: frees a block of GunHeapAlloc; anything without the 'ZMem' tag is left alone.
void GunHeapFree(void* Data);

// 0x10001d20: Size bytes behind the 8-byte {-1, unused} header, in a heap block.
void* GunAllocBlock(unsigned long Size);
// 0x10001d50: the library's operator new; the same as GunAllocBlock.
void* GunAlloc(size_t Size);
// 0x10001d60: the library's operator delete: frees by the header tag; null and unknown tags are
// left alone.
void GunFree(void* Data);

// 0x1000c140: a blob {length, pointer to the bytes, the bytes} copied from Data, in one block of
// GunAlloc. Always E_OUTOFMEMORY or S_OK.
HRESULT GunCreateBlob(struct FGunBlob** Blob, unsigned long Length, const void* Data);

// The blob of 0x1000c140: Length bytes at Bytes, which points just behind this header.
struct FGunBlob
{
    unsigned long Length;   // +0x00
    unsigned char* Bytes;   // +0x04
};

// A pool of equal-sized elements in page-sized blocks, 0x3c bytes (0x1000c2e0). Elements are taken
// from a one-element cache first, then from the free list under the lock. With guards, every
// element carries a tag in front ('PFRE' free, 'POOL' allocated) and 'PEND' behind its data.
class CGunPool
{
public:
    // 0x1000c2e0: ElementSize at least 4, rounded up to 4; ElementsPerBlock at least 1, then
    // raised to fill whole pages. No block is allocated yet.
    CGunPool(unsigned long ElementSize, unsigned long ElementsPerBlock, BOOL bUseGuards);
    // 0x1000c3a0: frees every block. Enters the lock and deletes it without leaving it.
    ~CGunPool();

    // 0x1000c3d0 (__stdcall with the pool as argument): one more block, under the lock.
    // E_OUTOFMEMORY when it cannot be allocated.
    HRESULT Grow();
    // 0x1000c410 (__stdcall with the pool as argument): one element; null when no block can be
    // added, or with guards when the element's tags are wrong.
    void* Alloc();
    // 0x1000c4c0 (__stdcall with the pool as argument): returns Element to the pool. With guards,
    // an element whose tags are wrong is ignored.
    void Free(void* Element);
    // 0x1000c590 (__stdcall with the pool as argument): adds one block to the free list; called
    // with the lock held. FALSE when the block cannot be allocated.
    BOOL AddBlock();

    // 0x1000c530 (__stdcall): frees a block of operator new whose header says it is a pool
    // element (tag -2): marks the header freed and returns the element, header included.
    static void FreeTaggedElement(CGunPool* Pool, void* Data);

    unsigned long BlockSize;          // +0x00 bytes per block: elements, link word, slack
    unsigned long ElementsPerBlock;   // +0x04
    unsigned long Stride;             // +0x08 bytes per element, guards included
    volatile long Outstanding;        // +0x0c allocated elements (interlocked)
    unsigned long EndTagOffset;       // +0x10 offset of 'PEND' from the data; 0 without guards
    BOOL bUseGuards;                  // +0x14
    void* Blocks;                     // +0x18 list of blocks, linked through their first word
    void* FreeList;                   // +0x1c free elements, linked through their first word
    void* volatile Cached;            // +0x20 one freed element kept outside the lock
    CRITICAL_SECTION Lock;            // +0x24
};

static_assert(sizeof(CGunPool) == 0x3c, "CGunPool footprint");
static_assert(offsetof(CGunPool, Cached) == 0x20 && offsetof(CGunPool, Lock) == 0x24, "CGunPool lock");

// A pool shared by every user of one element size, created by the first Acquire and deleted by
// the last Release (users counted from -1). Two in the library: 12-byte event queue links
// (0x1001ac80 / 0x1001ad90) and 16-byte hash table nodes (0x1001add0 / 0x1001aee0).
template <unsigned long ElementSize>
struct TGunSharedPool
{
    // 0x1001ac80 / 0x1001add0: the first user creates the pool with one block while later users
    // wait for it.
    static void Acquire(unsigned long ElementsPerBlock);
    // 0x1001ad90 / 0x1001aee0: the last user deletes the pool.
    static void Release();

    static inline volatile long Users = -1;          // .data 0x10050644 / 0x10050648
    static inline CGunPool* volatile Pool = nullptr; // 0x1005504c / 0x10055050
    static inline volatile bool bReady = false;      // 0x10055054 / 0x10055055
};

typedef TGunSharedPool<0x0c> TGunQueueLinkPool;
typedef TGunSharedPool<0x10> TGunHashNodePool;

template <unsigned long ElementSize>
void TGunSharedPool<ElementSize>::Acquire(unsigned long ElementsPerBlock)
{
    if (InterlockedIncrement(&Users) != 0)
    {
        while (!bReady)
            Sleep(0);
        return;
    }
    while (bReady)
        Sleep(0);
    CGunPool* const NewPool = new (std::nothrow) CGunPool(ElementSize, ElementsPerBlock, FALSE);
    if (NewPool != nullptr)
    {
        if (NewPool->Grow() >= 0)
        {
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&Pool), NewPool);
            bReady = true;
            return;
        }
        delete NewPool;
    }
    // Both instances undo the count of the 12-byte pool (0x1001ae98 and 0x1001ac80 decrement
    // .data 0x10050644): when the 16-byte pool cannot be created, its count stays raised and
    // later users wait for it forever.
    InterlockedDecrement(&TGunQueueLinkPool::Users);
}

template <unsigned long ElementSize>
void TGunSharedPool<ElementSize>::Release()
{
    if (InterlockedDecrement(&Users) < 0)
    {
        CGunPool* const OldPool = static_cast<CGunPool*>(
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&Pool), nullptr));
        bReady = false;
        if (OldPool != nullptr)
            delete OldPool;
    }
}
