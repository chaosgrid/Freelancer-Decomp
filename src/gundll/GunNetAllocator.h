// The transport's allocator: a small COM-style object over the process heap that the event
// queues, the m_DirectPlay client and the send buffers allocate from. One instance serves the whole
// library (.data 0x10055028), created by the first Initialize of a connection.
//
// The slots have IMalloc's shape (Alloc, Realloc, Free, GetSize, DidAlloc, HeapMinimize, and a
// tenth), but QueryInterface answers only IUnknown and the library's own interface id
// {AD27F0E2-CCB6-4A1D-B0C3-879DF73F8C0F}, never IID_IMalloc.
//
// Retail: gundll.dll, CAllocator vtable 0x1004adb4 (0x1002f650..0x1002f84f), 0x10008dc0.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator
{
public:
    // 0x1002f650: a new allocator over GetProcessHeap(), reference count 1. E_INVALIDARG for a
    // null Allocator, E_OUTOFMEMORY (and *Allocator = null) when the object cannot be allocated.
    static HRESULT __stdcall Create(CGunAllocator** allocator);

    // Slot +0x00, 0x1002f6c0: IUnknown and {AD27F0E2-...} (.data 0x1005152c).
    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object);
    // Slot +0x04, 0x1002f720.
    virtual ULONG __stdcall AddRef();
    // Slot +0x08, 0x1002f740: deletes the object (no destructor) at zero.
    virtual ULONG __stdcall Release();
    // Slot +0x0c, 0x1002f780: HeapAlloc(heap, 0, Size).
    virtual void* __stdcall Alloc(SIZE_T size);
    // Slot +0x10, 0x1002f7a0: a new block of Size, the old block's HeapSize bytes copied into it,
    // the old block freed; null (old block kept) when the new one cannot be allocated.
    virtual void* __stdcall Realloc(void* block, SIZE_T size);
    // Slot +0x14, 0x1002f810: HeapFree(heap, 0, Block).
    virtual void __stdcall Free(void* block);
    // Slot +0x18, 0x1002f7f0: HeapSize(heap, 0, Block).
    virtual SIZE_T __stdcall GetSize(void* block);
    // Slot +0x1c, 0x1002f830: -1 (IMalloc's DidAlloc "don't know").
    virtual int __stdcall DidAlloc(void* block);
    // Slot +0x20, 0x1002f840: nothing.
    virtual void __stdcall HeapMinimize();
    // Slot +0x24, 0x1002f770: nothing (RET 8).
    virtual void __stdcall Slot_0x24(void* argument);

    HANDLE m_Heap;               // +0x04 GetProcessHeap()
    volatile long m_RefCount;    // +0x08
};

static_assert(offsetof(CGunAllocator, m_Heap) == 0x04 && sizeof(CGunAllocator) == 0x0c, "CGunAllocator footprint");

// .data 0x10055028: the library's allocator, created once and never released.
extern CGunAllocator* g_GunAllocator;

// 0x10008dc0: g_GunAllocator, created on the first call (the creation's result is not checked).
CGunAllocator* GunCreateGlobalAllocator();
