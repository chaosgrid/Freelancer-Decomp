// The hash table of gundll.dll: buckets of circular node lists, nodes from the shared 16-byte
// pool, removal deferred while the table is being walked.
//
// The table is a template over the value and key types; the library has two instantiations,
// attribute tables (GunAttributeTable, GunAttributes.h) and item lists (GunItemList). The hash
// and compare functions are function pointers held by the table.
//
// Retail: gundll.dll, hash tables.

#pragma once

#include "GunMemory.h"

#include <cstddef>

template <class ValueType, class KeyType>
class GunHashTable
{
public:
    // A node from GunHashNodePool. Each bucket is a circular list whose head is a
    // node of the bucket array itself.
    struct Node
    {
        Node* Next;
        Node* Prev;
        ValueType* Value;
        unsigned long Bucket; // bucket index; bit 31 marks a bucket head and a removed node
    };

    static constexpr unsigned long REMOVED_BIT = 0x80000000;

    // The low 16 bits of the result, masked, select the bucket.
    typedef unsigned long(__stdcall* HashFn)(KeyType key);
    typedef bool(__stdcall* CompareFn)(ValueType* value, KeyType key);
    // Called with a value found by the lookups of GunAttributeTable; null in every table the
    // library creates.
    typedef void(__stdcall* TouchFn)(ValueType* value);
    // ForEach stops at the first false.
    typedef bool(__stdcall* VisitFn)(ValueType* value, Node* node, void* context);
    typedef void(__stdcall* DisposeFn)(ValueType* value, void* context);

    // m_BucketCount is size rounded up to a power of two (one bucket is kept inside the table).
    // A size of 0 never ends; a size above 0x8000 that is not a power of two gives no buckets
    // and a mask of 0xffff. unused is not read; every caller passes 0x10.
    GunHashTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size, unsigned long unused);
    // Returns every node to the pool; values are left alone.
    ~GunHashTable();

    // visit for every value not removed, bucket by bucket. Removals during the walk only mark
    // the node (m_IterationDepth).
    bool ForEach(VisitFn visit, void* context);
    // dispose for every value (when both are not null), then every node is unlinked and
    // returned, also during a walk.
    void RemoveAll(DisposeFn dispose, void* context);
    // Marks node removed and disposes of its value.
    void MarkRemoved(Node* node, DisposeFn dispose, void* context);
    // Takes the value of key out of the table and returns it, null when there is none; item
    // lists use it. Removed nodes met on the way are unlinked.
    ValueType* Remove(KeyType key);

protected:
    // Links a new node for value at the front of bucket index (inlined at every insertion of
    // the original). False when the pool has no node.
    bool LinkFront(ValueType* value, unsigned long index);
    // Unlinks node and returns it to the pool.
    static void UnlinkAndFree(Node* node);

public:
    long GetCount() const { return m_Count; }

protected:
    unsigned short m_BucketCount;
    unsigned short m_Mask;          // m_BucketCount - 1
    Node* m_Buckets;               // m_InlineBucket when m_BucketCount < 2
    CompareFn m_Compare;
    HashFn m_Hash;
    TouchFn m_Touch;
    Node m_InlineBucket;
    long m_Count;                   // values in the table
    long m_IterationDepth;          // ForEach calls in progress
};

// The table object the library allocates: the hash table, a second copy of its hash
// and compare functions, and the id of the item the table describes.
template <class ValueType, class KeyType>
class GunTable : public GunHashTable<ValueType, KeyType>
{
public:
    // ID is left for the caller. The unread fifth argument of the hash table's constructor is
    // given as 0x10.
    GunTable(typename GunHashTable<ValueType, KeyType>::HashFn hashIn,
              typename GunHashTable<ValueType, KeyType>::CompareFn compareIn,
              typename GunHashTable<ValueType, KeyType>::TouchFn touchIn, unsigned short size);

    typename GunHashTable<ValueType, KeyType>::HashFn HashCopy;       // written by the constructor
    typename GunHashTable<ValueType, KeyType>::CompareFn CompareCopy; // written by the constructor
    unsigned long ID;                                           // item id (0 for a list)
    unsigned long Field_0x38;                                   // cleared by Create, never read
};

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::GunHashTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn,
                                           unsigned short size, unsigned long unused)
{
    (void)unused;
    GunHashNodePool::Acquire(0xfe);
    m_Touch = touchIn;
    m_Hash = hashIn;
    m_Compare = compareIn;
    m_Count = 0;
    m_IterationDepth = 0;
    unsigned char bit = 15;
    for (;;)
    {
        m_Mask = (unsigned short)(1u << (bit & 0x1f));
        if ((m_Mask & size) != 0)
            break;
        --bit;
    }
    if (m_Mask != size)
        m_Mask = (unsigned short)(1u << ((bit + 1) & 0x1f));
    m_BucketCount = m_Mask;
    m_Mask = (unsigned short)(m_BucketCount - 1);
    if (m_BucketCount < 2)
        m_Buckets = &m_InlineBucket;
    else
        m_Buckets = static_cast<Node*>(GunAlloc(m_BucketCount * sizeof(Node)));
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node* const head = &m_Buckets[index];
        head->Next = head;
        head->Prev = head;
        head->Value = nullptr;
        head->Bucket = index | REMOVED_BIT;
    }
}

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::~GunHashTable()
{
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node* const head = &m_Buckets[index];
        Node* node = head->Next;
        while (node != head)
        {
            Node* const next = node->Next;
            GunHashNodePool::s_Pool->Free(node);
            node = next;
        }
    }
    if (m_BucketCount > 1)
        GunFree(m_Buckets);
    m_Buckets = nullptr;
    GunHashNodePool::Release();
}

template <class ValueType, class KeyType>
bool GunHashTable<ValueType, KeyType>::ForEach(VisitFn visit, void* context)
{
    ++m_IterationDepth;
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node* const head = &m_Buckets[index];
        for (Node* node = head->Next; node != head; node = node->Next)
        {
            if ((node->Bucket & REMOVED_BIT) != 0)
                continue;
            if (!visit(node->Value, node, context))
            {
                --m_IterationDepth;
                return false;
            }
        }
    }
    --m_IterationDepth;
    return true;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::RemoveAll(DisposeFn dispose, void* context)
{
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node* const head = &m_Buckets[index];
        Node* node = head->Next;
        while (node != head)
        {
            if (dispose != nullptr && node->Value != nullptr)
            {
                dispose(node->Value, context);
                node->Value = nullptr;
            }
            Node* const next = node->Next;
            UnlinkAndFree(node);
            node = next;
        }
    }
    m_Count = 0;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::MarkRemoved(Node* node, DisposeFn dispose, void* context)
{
    if ((node->Bucket & REMOVED_BIT) != 0)
        return;
    node->Bucket |= REMOVED_BIT;
    if (dispose != nullptr && node->Value != nullptr)
        dispose(node->Value, context);
    node->Value = nullptr;
    --m_Count;
}

template <class ValueType, class KeyType>
ValueType* GunHashTable<ValueType, KeyType>::Remove(KeyType key)
{
    Node* const head = &m_Buckets[m_Hash(key) & m_Mask];
    Node* node = head->Next;
    if (node == head)
        return nullptr;
    do
    {
        Node* const next = node->Next;
        if ((node->Bucket & REMOVED_BIT) != 0)
        {
            UnlinkAndFree(node);
        }
        else
        {
            ValueType* const value = node->Value;
            if (m_Compare(value, key))
            {
                if (m_IterationDepth == 0)
                {
                    UnlinkAndFree(node);
                    --m_Count;
                    return value;
                }
                if ((node->Bucket & REMOVED_BIT) == 0)
                {
                    node->Bucket |= REMOVED_BIT;
                    node->Value = nullptr;
                    --m_Count;
                }
                return value;
            }
        }
        node = next;
    } while (node != head);
    return nullptr;
}

template <class ValueType, class KeyType>
bool GunHashTable<ValueType, KeyType>::LinkFront(ValueType* value, unsigned long index)
{
    Node* const head = &m_Buckets[index];
    Node* const node = static_cast<Node*>(GunHashNodePool::s_Pool->Alloc());
    if (node == nullptr)
        return false;
    node->Value = value;
    node->Bucket = index;
    node->Prev = head;
    node->Next = head->Next;
    head->Next = node;
    node->Next->Prev = node;
    ++m_Count;
    return true;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::UnlinkAndFree(Node* node)
{
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    node->Prev = nullptr;
    node->Next = nullptr;
    GunHashNodePool::s_Pool->Free(node);
}

template <class ValueType, class KeyType>
GunTable<ValueType, KeyType>::GunTable(typename GunHashTable<ValueType, KeyType>::HashFn hashIn,
                                   typename GunHashTable<ValueType, KeyType>::CompareFn compareIn,
                                   typename GunHashTable<ValueType, KeyType>::TouchFn touchIn,
                                   unsigned short size)
    : GunHashTable<ValueType, KeyType>(hashIn, compareIn, touchIn, size, 0x10)
{
    HashCopy = hashIn;
    CompareCopy = compareIn;
}
