// The transport's allocator: a small COM-style object over the process heap that the event
// queues, the DirectPlay client and the send buffers allocate from. One instance serves the whole
// library, created by the first Initialize of a connection.
//
// The methods have IMalloc's shape (Alloc, Realloc, Free, GetSize, DidAlloc, HeapMinimize, and
// a tenth), but QueryInterface answers only IUnknown and the library's own interface id
// {AD27F0E2-CCB6-4A1D-B0C3-879DF73F8C0F}, never IID_IMalloc.
//
// Retail: gundll.dll, class CAllocator.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator
{
public:
    // A new allocator over GetProcessHeap(), reference count 1. E_INVALIDARG for a
    // null allocator, E_OUTOFMEMORY (and *allocator = null) when the object cannot be allocated.
    static HRESULT __stdcall Create(CGunAllocator** allocator);

    // IUnknown and {AD27F0E2-...}.
    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object);
    virtual ULONG __stdcall AddRef();
    // Deletes the object (no destructor) at zero.
    virtual ULONG __stdcall Release();
    // HeapAlloc(heap, 0, size).
    virtual void* __stdcall Alloc(SIZE_T size);
    // A new block of size, the old block's HeapSize bytes copied into it, the old block freed;
    // null (old block kept) when the new one cannot be allocated.
    virtual void* __stdcall Realloc(void* block, SIZE_T size);
    // HeapFree(heap, 0, block).
    virtual void __stdcall Free(void* block);
    // HeapSize(heap, 0, block).
    virtual SIZE_T __stdcall GetSize(void* block);
    // -1 (IMalloc's DidAlloc "don't know").
    virtual int __stdcall DidAlloc(void* block);
    // Nothing.
    virtual void __stdcall HeapMinimize();
    // Nothing.
    virtual void __stdcall Slot_0x24(void* argument);

private:
    HANDLE m_Heap;               // GetProcessHeap()
    volatile long m_RefCount;
};

// The library's allocator, created once and never released.
extern CGunAllocator* g_GunAllocator;

// g_GunAllocator, created on the first call (the creation's result is not checked).
CGunAllocator* GunCreateGlobalAllocator();
