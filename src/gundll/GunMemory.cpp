// Tagged process-heap blocks, the library's operator new / delete, fixed-size pools and blobs.
//
// Retail: gundll.dll, operator new / delete (0x10001d20..0x10001d8f), heap blocks and pools
// (0x1000c140..0x1000c64f).

#include "GunMemory.h"

#include <string.h>

// 0x1000c1b0
void* GunHeapAlloc(unsigned long Size)
{
    unsigned long* const Block =
        static_cast<unsigned long*>(HeapAlloc(GetProcessHeap(), 0, Size + 0xc));
    if (Block == nullptr)
        return nullptr;
    Block[1] = Size;
    Block[0] = GunHeapTagMem;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(Block) + Size + 8) = GunHeapTagEnd;
    return Block + 2;
}

// 0x1000c290
void GunHeapFree(void* Data)
{
    if (Data == nullptr)
        return;
    unsigned long* const Block = static_cast<unsigned long*>(Data) - 2;
    if (Block[0] != GunHeapTagMem)
        return;
    Block[0] = GunHeapTagFree;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(Block) + Block[1] + 8) = 0;
    HeapFree(GetProcessHeap(), 0, Block);
}

// 0x10001d20
void* GunAllocBlock(unsigned long Size)
{
    long* const Header = static_cast<long*>(GunHeapAlloc(Size + 8));
    if (Header == nullptr)
        return nullptr;
    Header[0] = GunAllocTagHeap;
    return Header + 2;
}

// 0x10001d50
void* GunAlloc(size_t Size)
{
    return GunAllocBlock(static_cast<unsigned long>(Size));
}

// 0x10001d60
void GunFree(void* Data)
{
    if (Data == nullptr)
        return;
    long* const Header = static_cast<long*>(Data) - 2;
    if (Header[0] == GunAllocTagPool)
    {
        CGunPool::FreeTaggedElement(reinterpret_cast<CGunPool*>(Header[1]), Data);
    }
    else if (Header[0] == GunAllocTagHeap)
    {
        Header[0] = GunAllocTagFreed;
        GunHeapFree(Header);
    }
}

// The library's operator new is 0x10001d50 and its operator delete 0x10001d60; the library's own
// objects are created with the nothrow form, which returns null as the original does. The other
// forms forward to the same two functions (port-only: VC6 has one form of each); the throwing
// form throws when the allocation fails.
void* __cdecl operator new(size_t Size)
{
    void* const Data = GunAlloc(Size);
    if (Data == nullptr)
        throw std::bad_alloc();
    return Data;
}

void* __cdecl operator new[](size_t Size)
{
    return operator new(Size);
}

void* __cdecl operator new(size_t Size, const std::nothrow_t&) noexcept
{
    return GunAlloc(Size);
}

void* __cdecl operator new[](size_t Size, const std::nothrow_t&) noexcept
{
    return GunAlloc(Size);
}

void __cdecl operator delete(void* Data) noexcept
{
    GunFree(Data);
}

void __cdecl operator delete[](void* Data) noexcept
{
    GunFree(Data);
}

void __cdecl operator delete(void* Data, size_t) noexcept
{
    GunFree(Data);
}

void __cdecl operator delete[](void* Data, size_t) noexcept
{
    GunFree(Data);
}

void __cdecl operator delete(void* Data, const std::nothrow_t&) noexcept
{
    GunFree(Data);
}

void __cdecl operator delete[](void* Data, const std::nothrow_t&) noexcept
{
    GunFree(Data);
}

// 0x1000c140. Retail calls operator delete with null on both paths (0x1000c15e, 0x1000c197).
HRESULT GunCreateBlob(FGunBlob** Blob, unsigned long Length, const void* Data)
{
    FGunBlob* const NewBlob = static_cast<FGunBlob*>(GunAlloc(Length + 8));
    if (NewBlob == nullptr)
    {
        GunFree(nullptr);
        return E_OUTOFMEMORY;
    }
    NewBlob->Bytes = reinterpret_cast<unsigned char*>(NewBlob + 1);
    NewBlob->Length = Length;
    memcpy(NewBlob + 1, Data, Length);
    *Blob = NewBlob;
    GunFree(nullptr);
    return S_OK;
}

// 0x1000c2e0. A block holds a link word, the elements and 12 bytes of slack: as many elements as
// fit into the smallest number of whole pages that holds ElementsPerBlock of them.
CGunPool::CGunPool(unsigned long ElementSize, unsigned long ElementsPerBlockIn, BOOL bUseGuardsIn)
{
    if (ElementSize < 4)
        ElementSize = 4;
    if (ElementsPerBlockIn == 0)
        ElementsPerBlockIn = 1;
    const unsigned long AlignedSize = (ElementSize + 3) & ~3UL;
    Outstanding = 0;
    Blocks = nullptr;
    Cached = nullptr;
    FreeList = nullptr;
    bUseGuards = bUseGuardsIn;
    if (bUseGuardsIn == FALSE)
    {
        Stride = AlignedSize;
        EndTagOffset = 0;
    }
    else
    {
        Stride = AlignedSize + 8;
        EndTagOffset = AlignedSize;
    }
    InitializeCriticalSection(&Lock);

    SYSTEM_INFO Info;
    GetSystemInfo(&Info);
    const unsigned long Needed = Stride * ElementsPerBlockIn + 0x10;
    unsigned long Pages = Needed / Info.dwPageSize;
    for (unsigned long Bytes = Info.dwPageSize * Pages; Bytes < Needed; Bytes += Info.dwPageSize)
        ++Pages;
    ElementsPerBlock = (Info.dwPageSize * Pages - 0x10) / Stride;
    BlockSize = ElementsPerBlock * Stride + 0x10;
}

// 0x1000c3a0
CGunPool::~CGunPool()
{
    EnterCriticalSection(&Lock);
    void* Block = Blocks;
    while (Block != nullptr)
    {
        void* const Next = *static_cast<void**>(Block);
        GunHeapFree(Block);
        Block = Next;
    }
    DeleteCriticalSection(&Lock);
}

// 0x1000c3d0
HRESULT CGunPool::Grow()
{
    EnterCriticalSection(&Lock);
    if (!AddBlock())
    {
        LeaveCriticalSection(&Lock);
        return E_OUTOFMEMORY;
    }
    LeaveCriticalSection(&Lock);
    return S_OK;
}

// 0x1000c410. An element taken from the free list gets 0xeeeeeeee in its link word; the cached
// element keeps its link word. The count is raised before the guard check, also when the check
// then fails.
void* CGunPool::Alloc()
{
    unsigned long* Element =
        static_cast<unsigned long*>(InterlockedExchangePointer(&Cached, nullptr));
    if (Element == nullptr)
    {
        EnterCriticalSection(&Lock);
        if (FreeList == nullptr && !AddBlock())
        {
            LeaveCriticalSection(&Lock);
            return nullptr;
        }
        Element = static_cast<unsigned long*>(FreeList);
        FreeList = *reinterpret_cast<void**>(Element);
        Element[0] = 0xeeeeeeee;
        LeaveCriticalSection(&Lock);
    }
    InterlockedIncrement(&Outstanding);
    if (bUseGuards != FALSE)
    {
        unsigned long* const EndTag =
            reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(Element) + EndTagOffset);
        if (Element[-1] != GunPoolTagFree)
            return nullptr;
        if (*EndTag != GunPoolTagEnd)
            return nullptr;
        Element[-1] = GunPoolTagUsed;
        *EndTag = GunPoolTagEnd;
    }
    return Element;
}

// 0x1000c4c0. The freed element goes into the cache; the element it displaces goes onto the free
// list.
void CGunPool::Free(void* ElementIn)
{
    unsigned long* const Element = static_cast<unsigned long*>(ElementIn);
    if (bUseGuards != FALSE)
    {
        if (Element[-1] != GunPoolTagUsed)
            return;
        if (*reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(Element) + EndTagOffset) !=
            GunPoolTagEnd)
            return;
        Element[-1] = GunPoolTagFree;
    }
    void* const Displaced = InterlockedExchangePointer(&Cached, Element);
    if (Displaced != nullptr)
    {
        EnterCriticalSection(&Lock);
        *static_cast<void**>(Displaced) = FreeList;
        FreeList = Displaced;
        LeaveCriticalSection(&Lock);
    }
    InterlockedDecrement(&Outstanding);
}

// 0x1000c530
void CGunPool::FreeTaggedElement(CGunPool* Pool, void* Data)
{
    long* const Header = static_cast<long*>(Data) - 2;
    Header[0] = GunAllocTagFreed;
    Header[1] = 0;
    Pool->Free(Header);
}

// 0x1000c590. The block is filled with 0xee; its first word links it into Blocks, the elements
// follow and are pushed onto the free list in address order (so the last one is taken first).
BOOL CGunPool::AddBlock()
{
    unsigned char* const Block = static_cast<unsigned char*>(GunHeapAlloc(BlockSize));
    if (Block == nullptr)
        return FALSE;
    memset(Block, 0xee, BlockSize);
    *reinterpret_cast<void**>(Block) = Blocks;
    Blocks = Block;
    unsigned char* Element = Block + 4;
    if (bUseGuards == FALSE)
    {
        for (unsigned long Index = 0; Index < ElementsPerBlock; ++Index)
        {
            *reinterpret_cast<void**>(Element) = FreeList;
            FreeList = Element;
            Element += Stride;
        }
    }
    else
    {
        for (unsigned long Index = 0; Index < ElementsPerBlock; ++Index)
        {
            reinterpret_cast<unsigned long*>(Element)[0] = GunPoolTagFree;
            *reinterpret_cast<unsigned long*>(Element + EndTagOffset + 4) = GunPoolTagEnd;
            reinterpret_cast<void**>(Element)[1] = FreeList;
            FreeList = Element + 4;
            Element += Stride;
        }
    }
    return TRUE;
}
