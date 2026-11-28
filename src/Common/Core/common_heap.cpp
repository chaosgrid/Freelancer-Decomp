// Heap, a small pool allocator that hands out fixed-size blocks from a free list.
//
// The class is declared in common_misc.h.
//
// Retail: Common.dll, class Heap.

#include "common_misc.h"

#include <cstdlib>
#include <cstring>

// ============================================================================
// Heap
// ============================================================================

Heap::Heap(unsigned int ElementSize, int MaxFreeCount)
    : ElementSize(ElementSize), FreeList(nullptr), MaxFreeCount(MaxFreeCount), CurrentFreeCount(0)
{
    // RVA 0x4d450.
}

void* Heap::Malloc()
{
    // RVA 0xae580.
    if (FreeList != nullptr)
    {
        FFreeBlock* Block = FreeList;
        FreeList = Block->Next;
        --CurrentFreeCount;
        return Block;
    }
    return malloc(ElementSize);
}

void Heap::Free(void* Ptr)
{
    // RVA 0xae5a0. A negative MaxFreeCount means no cap. Pooled blocks get the 0xCD debug
    // fill.
    if (MaxFreeCount <= CurrentFreeCount && MaxFreeCount >= 0)
    {
        free(Ptr);
        return;
    }

    memset(Ptr, 0xCD, ElementSize);

    ++CurrentFreeCount;
    FFreeBlock* const Block = static_cast<FFreeBlock*>(Ptr);
    Block->Next = FreeList;
    FreeList = Block;
}

void Heap::Shrink()
{
    // RVA 0xae600.
    FFreeBlock* Node = FreeList;
    while (Node != nullptr)
    {
        FFreeBlock* const Next = Node->Next;
        free(Node);
        Node = Next;
    }
    CurrentFreeCount = 0;
    FreeList = nullptr;
}
