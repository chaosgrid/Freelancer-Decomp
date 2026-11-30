// The transport's process-heap allocator and the library's single instance of it.
//
// Retail: gundll.dll, CAllocator (0x1002f650..0x1002f84f), 0x10008dc0.

#include "GunNetAllocator.h"

#include "GunMemory.h"

#include <cstring>
#include <new>

namespace
{
    // .data 0x1005152c: {AD27F0E2-CCB6-4A1D-B0C3-879DF73F8C0F}.
    const GUID GunAllocatorIid = {0xad27f0e2, 0xccb6, 0x4a1d, {0xb0, 0xc3, 0x87, 0x9d, 0xf7, 0x3f, 0x8c, 0x0f}};
}

CGunAllocator* GGunAllocator = nullptr;

// 0x1002f650. The object is built in place: the original stores the reference count, the vtable
// and the heap into the new block without a constructor call.
HRESULT __stdcall CGunAllocator::Create(CGunAllocator** Allocator)
{
    if (Allocator == nullptr)
        return E_INVALIDARG;
    void* const Block = GunAlloc(sizeof(CGunAllocator));
    CGunAllocator* NewAllocator = nullptr;
    if (Block != nullptr)
    {
        NewAllocator = new (Block) CGunAllocator;
        NewAllocator->RefCount = 1;
        NewAllocator->Heap = GetProcessHeap();
    }
    *Allocator = NewAllocator;
    return NewAllocator != nullptr ? S_OK : E_OUTOFMEMORY;
}

// 0x1002f6c0. On a match the object is AddRef'ed and stored; otherwise *Object is cleared.
HRESULT __stdcall CGunAllocator::QueryInterface(REFIID Iid, void** Object)
{
    if (std::memcmp(&Iid, &GunAllocatorIid, sizeof(GUID)) != 0 && std::memcmp(&Iid, &IID_IUnknown, sizeof(GUID)) != 0)
    {
        *Object = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    *Object = this;
    return S_OK;
}

// 0x1002f720
ULONG __stdcall CGunAllocator::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&RefCount));
}

// 0x1002f740: operator delete of the block, no destructor.
ULONG __stdcall CGunAllocator::Release()
{
    const long Count = InterlockedDecrement(&RefCount);
    if (Count == 0)
        GunFree(this);
    return static_cast<ULONG>(Count);
}

// 0x1002f780
void* __stdcall CGunAllocator::Alloc(SIZE_T Size)
{
    return HeapAlloc(Heap, 0, Size);
}

// 0x1002f7a0. The copy takes the old block's size, also when the new block is smaller (no
// caller shrinks a block).
void* __stdcall CGunAllocator::Realloc(void* Block, SIZE_T Size)
{
    const SIZE_T OldSize = GetSize(Block);
    void* const NewBlock = Alloc(Size);
    if (NewBlock != nullptr)
    {
        std::memcpy(NewBlock, Block, OldSize);
        Free(Block);
    }
    return NewBlock;
}

// 0x1002f810
void __stdcall CGunAllocator::Free(void* Block)
{
    HeapFree(Heap, 0, Block);
}

// 0x1002f7f0
SIZE_T __stdcall CGunAllocator::GetSize(void* Block)
{
    return HeapSize(Heap, 0, Block);
}

// 0x1002f830
int __stdcall CGunAllocator::DidAlloc(void* Block)
{
    (void)Block;
    return -1;
}

// 0x1002f840
void __stdcall CGunAllocator::HeapMinimize()
{
}

// 0x1002f770
void __stdcall CGunAllocator::Slot_0x24(void* Argument)
{
    (void)Argument;
}

// 0x10008dc0
CGunAllocator* GunCreateGlobalAllocator()
{
    if (GGunAllocator == nullptr)
        CGunAllocator::Create(&GGunAllocator);
    return GGunAllocator;
}
