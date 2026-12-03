// Heap, Common's fixed-size block allocator.
//
// Retail: Common.dll, class Heap.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// Heap — tiny fixed-size-block free-list pool allocator (0xae580/0xae5a0/0xae600).
// Used by CObject::Alloc's per-class object pools (6 static instances, one per
// CObject subclass size).
// ============================================================================
// Retail exports the ctor, Malloc, Free and Shrink only (no class-level export: no operator=).
class Heap
{
public:
    // 0x062ad450 (??0Heap@@QAE@IH@Z): {ElementSize, FreeList=nullptr, MaxFreeCount,
    // m_CurrentFreeCount=0}. No traced call site; the 6 static pools are presumably built
    // through it at static-init time.
    COMMON_API Heap(unsigned int elementSize, int maxFreeCount);

    COMMON_API void* Malloc();
    COMMON_API void Free(void* ptr);
    COMMON_API void Shrink();

private:
    // A pooled block: its first 4 bytes are the link to the next free block (the rest of the
    // block keeps the 0xCD fill written by Free).
    struct FreeBlock
    {
        FreeBlock* next;
    };

    unsigned int m_ElementSize; // +0x00  size of one pooled block, passed to malloc() on a miss
    FreeBlock* m_FreeList;     // +0x04  head of the free-block linked list
    int m_MaxFreeCount;         // +0x08  pool cap; negative means "unlimited" (always pool)
    int m_CurrentFreeCount;     // +0x0C  number of blocks currently on FreeList
};

static_assert(sizeof(Heap) == 0x10, "Heap sizeof 0x10");
