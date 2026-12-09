// The transport's process-heap allocator and the library's single instance of it.
//
// Retail: gundll.dll, CAllocator (0x1002f650..0x1002f84f), 0x10008dc0.

#include "GunAllocator.h"

#include "GunMemory.h"

#include <cstring>
#include <new>

// Constants local to this file.
namespace
{
    // .data 0x1005152c: {AD27F0E2-CCB6-4A1D-B0C3-879DF73F8C0F}.
    const GUID GUN_ALLOCATOR_IID = {0xad27f0e2, 0xccb6, 0x4a1d, {0xb0, 0xc3, 0x87, 0x9d, 0xf7, 0x3f, 0x8c, 0x0f}};
} // namespace

CGunAllocator* g_GunAllocator = nullptr;

// The object is built in place: the original stores the reference count, the vtable
// and the heap into the new block without a constructor call.
// Retail: 0x1002f650
HRESULT __stdcall CGunAllocator::Create(CGunAllocator** allocator)
{
    if (allocator == nullptr)
        return E_INVALIDARG;
    void* const block = GunAlloc(sizeof(CGunAllocator));
    CGunAllocator* newAllocator = nullptr;
    if (block != nullptr)
    {
        newAllocator = new (block) CGunAllocator;
        newAllocator->m_RefCount = 1;
        newAllocator->m_Heap = GetProcessHeap();
    }
    *allocator = newAllocator;
    return newAllocator != nullptr ? S_OK : E_OUTOFMEMORY;
}

// On a match the object is AddRef'ed and stored; otherwise *Object is cleared.
// Retail: 0x1002f6c0
HRESULT __stdcall CGunAllocator::QueryInterface(REFIID iid, void** object)
{
    if (std::memcmp(&iid, &GUN_ALLOCATOR_IID, sizeof(GUID)) != 0 && std::memcmp(&iid, &IID_IUnknown, sizeof(GUID)) != 0)
    {
        *object = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    *object = this;
    return S_OK;
}

// Retail: 0x1002f720
ULONG __stdcall CGunAllocator::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_RefCount);
}

// Operator delete of the block, no destructor.
// Retail: 0x1002f740
ULONG __stdcall CGunAllocator::Release()
{
    const long count = InterlockedDecrement(&m_RefCount);
    if (count == 0)
        GunFree(this);
    return (ULONG)count;
}

// Retail: 0x1002f780
void* __stdcall CGunAllocator::Alloc(SIZE_T size)
{
    return HeapAlloc(m_Heap, 0, size);
}

// The copy takes the old block's size, also when the new block is smaller (no
// caller shrinks a block).
// Retail: 0x1002f7a0
void* __stdcall CGunAllocator::Realloc(void* block, SIZE_T size)
{
    const SIZE_T oldSize = GetSize(block);
    void* const newBlock = Alloc(size);
    if (newBlock != nullptr)
    {
        std::memcpy(newBlock, block, oldSize);
        Free(block);
    }
    return newBlock;
}

// Retail: 0x1002f810
void __stdcall CGunAllocator::Free(void* block)
{
    HeapFree(m_Heap, 0, block);
}

// Retail: 0x1002f7f0
SIZE_T __stdcall CGunAllocator::GetSize(void* block)
{
    return HeapSize(m_Heap, 0, block);
}

// Retail: 0x1002f830
int __stdcall CGunAllocator::DidAlloc(void* block)
{
    (void)block;
    return -1;
}

// Retail: 0x1002f840
void __stdcall CGunAllocator::HeapMinimize()
{
}

// Retail: 0x1002f770
void __stdcall CGunAllocator::Slot_0x24(void* argument)
{
    (void)argument;
}

// Retail: 0x10008dc0
CGunAllocator* GunCreateGlobalAllocator()
{
    if (g_GunAllocator == nullptr)
        CGunAllocator::Create(&g_GunAllocator);
    return g_GunAllocator;
}
