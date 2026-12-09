// Heap, Common's fixed-size block allocator.
//
// Retail: Common.dll, class Heap.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// Heap — tiny fixed-size-block free-list pool allocator.
// Used by CObject::Alloc's per-class object pools (6 static instances, one per
// CObject subclass size).
// ============================================================================
// Only the constructor, Malloc, Free and Shrink are exported (no class-level export: no operator=).
class Heap
{
public:
    // Sets m_ElementSize and m_MaxFreeCount; the free list starts empty.
    COMMON_API Heap(unsigned int elementSize, int maxFreeCount);

    COMMON_API void* Malloc();
    COMMON_API void Free(void* ptr);
    COMMON_API void Shrink();

private:
    // A pooled block: its first 4 bytes are the link to the next free block (the rest of the
    // block keeps the 0xCD fill written by Free).
    struct FreeBlock
    {
        FreeBlock* Next;
    };

    unsigned int m_ElementSize; // size of one pooled block, passed to malloc() on a miss
    FreeBlock* m_FreeList;     // head of the free-block linked list
    int m_MaxFreeCount;         // pool cap; negative means "unlimited" (always pool)
    int m_CurrentFreeCount;     // number of blocks currently on m_FreeList
};
