// Heap, a small pool allocator that hands out fixed-size blocks from a free list.
//
// The class is declared in Heap.h.
//
// Retail: Common.dll, class Heap.

#include "Common/CmnMisc.h"
#include "Common/Heap.h"

#include <cstdlib>
#include <cstring>

// ============================================================================
// Heap
// ============================================================================

Heap::Heap(unsigned int elementSize, int maxFreeCount)
    : m_ElementSize(elementSize), m_FreeList(nullptr), m_MaxFreeCount(maxFreeCount), m_CurrentFreeCount(0)
{
    // RVA 0x4d450.
}

void* Heap::Malloc()
{
    // RVA 0xae580.
    if (m_FreeList != nullptr)
    {
        FreeBlock* block = m_FreeList;
        m_FreeList = block->Next;
        --m_CurrentFreeCount;
        return block;
    }
    return malloc(m_ElementSize);
}

void Heap::Free(void* ptr)
{
    // RVA 0xae5a0. A negative MaxFreeCount means no cap. Pooled blocks get the 0xCD debug
    // fill.
    if (m_MaxFreeCount <= m_CurrentFreeCount && m_MaxFreeCount >= 0)
    {
        free(ptr);
        return;
    }

    memset(ptr, 0xCD, m_ElementSize);

    ++m_CurrentFreeCount;
    FreeBlock* const block = static_cast<FreeBlock*>(ptr);
    block->Next = m_FreeList;
    m_FreeList = block;
}

void Heap::Shrink()
{
    // RVA 0xae600.
    FreeBlock* node = m_FreeList;
    while (node != nullptr)
    {
        FreeBlock* const next = node->Next;
        free(node);
        node = next;
    }
    m_CurrentFreeCount = 0;
    m_FreeList = nullptr;
}
