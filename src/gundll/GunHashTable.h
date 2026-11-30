// The hash table of gundll.dll: buckets of circular node lists, nodes from the shared 16-byte
// pool, removal deferred while the table is being walked.
//
// The table is a template over the value and key types; the library has two instantiations,
// attribute tables (CGunAttributeTable, GunAttributes.h) and item lists (CGunItemList). The hash
// and compare functions are __stdcall function pointers held by the table.
//
// Retail: gundll.dll, hash tables (0x10006170..0x10006bbf; copies in 0x10004b..0x10004e..).

#pragma once

#include "GunMemory.h"

#include <cstddef>

template <class TValue, class TKey>
class TGunHashTable
{
public:
    // A node, 0x10 bytes from TGunHashNodePool. Each bucket is a circular list whose head is a
    // node of the bucket array itself.
    struct FNode
    {
        FNode* Next;          // +0x00
        FNode* Prev;          // +0x04
        TValue* Value;        // +0x08
        unsigned long Bucket; // +0x0c bucket index; bit 31 marks a bucket head and a removed node
    };

    static constexpr unsigned long RemovedBit = 0x80000000;

    // The low 16 bits of the result, masked, select the bucket.
    typedef unsigned long(__stdcall* FHash)(TKey Key);
    typedef bool(__stdcall* FCompare)(TValue* Value, TKey Key);
    // Called with a value found by the lookups of CGunAttributeTable; null in every table the
    // library creates.
    typedef void(__stdcall* FTouch)(TValue* Value);
    // ForEach stops at the first false.
    typedef bool(__stdcall* FVisit)(TValue* Value, FNode* Node, void* Context);
    typedef void(__stdcall* FDispose)(TValue* Value, void* Context);

    // 0x10006170 (attribute tables) / 0x100063b0 (item lists): BucketCount is Size rounded up to
    // a power of two (one bucket is kept inside the table). Size 0 never ends; a Size above
    // 0x8000 that is not a power of two gives no buckets and a mask of 0xffff. Unused is not read
    // (the original pops it, RET 0x14); every caller passes 0x10.
    TGunHashTable(FHash HashIn, FCompare CompareIn, FTouch TouchIn, unsigned short Size, unsigned long Unused);
    // 0x10006240 / 0x10006480: returns every node to the pool; values are left alone.
    ~TGunHashTable();

    // 0x100062a0 (__stdcall, the table as first argument): Visit for every value not removed,
    // bucket by bucket. Removals during the walk only mark the node (IterationDepth).
    bool ForEach(FVisit Visit, void* Context);
    // 0x10006320 / 0x100064e0 (__stdcall, the table as first argument): Dispose for every value
    // (when both are not null), then every node is unlinked and returned, also during a walk.
    void RemoveAll(FDispose Dispose, void* Context);
    // 0x100066f0 (__stdcall, the table as first argument): marks Node removed and disposes of
    // its value.
    void MarkRemoved(FNode* Node, FDispose Dispose, void* Context);
    // 0x10006ad0 (__stdcall, the table as first argument; item lists): takes the value of Key out
    // of the table and returns it, null when there is none. Removed nodes met on the way are
    // unlinked.
    TValue* Remove(TKey Key);

protected:
    // Links a new node for Value at the front of bucket Index (inlined at every insertion of the
    // original, e.g. 0x100066b9, 0x1001b383). False when the pool has no node.
    bool LinkFront(TValue* Value, unsigned long Index);
    // Unlinks Node and returns it to the pool (inlined, e.g. 0x10006b0d).
    static void UnlinkAndFree(FNode* Node);

public:
    unsigned short BucketCount;   // +0x00
    unsigned short Mask;          // +0x02 BucketCount - 1
    FNode* Buckets;               // +0x04 InlineBucket when BucketCount < 2
    FCompare Compare;             // +0x08
    FHash Hash;                   // +0x0c
    FTouch Touch;                 // +0x10
    FNode InlineBucket;           // +0x14
    long Count;                   // +0x24 values in the table
    long IterationDepth;          // +0x28 ForEach calls in progress
};

// The 0x3c-byte table object the library allocates: the hash table, a second copy of its hash
// and compare functions, and the id of the item the table describes.
template <class TValue, class TKey>
class TGunTable : public TGunHashTable<TValue, TKey>
{
public:
    // 0x100069f0 (attribute tables; inlined after 0x10006170 / 0x100063b0 elsewhere, e.g.
    // 0x1000481f). Id is left for the caller. The hash table part is built inline in the original;
    // the unread fifth argument of the hash table's constructor is given as 0x10.
    TGunTable(typename TGunHashTable<TValue, TKey>::FHash HashIn,
              typename TGunHashTable<TValue, TKey>::FCompare CompareIn,
              typename TGunHashTable<TValue, TKey>::FTouch TouchIn, unsigned short Size);

    typename TGunHashTable<TValue, TKey>::FHash HashCopy;       // +0x2c written by the constructor
    typename TGunHashTable<TValue, TKey>::FCompare CompareCopy; // +0x30 written by the constructor
    unsigned long Id;                                           // +0x34 item id (0 for a list)
    unsigned long Field_0x38;                                   // +0x38 never written or read
};

template <class TValue, class TKey>
TGunHashTable<TValue, TKey>::TGunHashTable(FHash HashIn, FCompare CompareIn, FTouch TouchIn,
                                           unsigned short Size, unsigned long Unused)
{
    (void)Unused;
    TGunHashNodePool::Acquire(0xfe);
    Touch = TouchIn;
    Hash = HashIn;
    Compare = CompareIn;
    Count = 0;
    IterationDepth = 0;
    unsigned char Bit = 15;
    for (;;)
    {
        Mask = static_cast<unsigned short>(1u << (Bit & 0x1f));
        if ((Mask & Size) != 0)
            break;
        --Bit;
    }
    if (Mask != Size)
        Mask = static_cast<unsigned short>(1u << ((Bit + 1) & 0x1f));
    BucketCount = Mask;
    Mask = static_cast<unsigned short>(BucketCount - 1);
    if (BucketCount < 2)
        Buckets = &InlineBucket;
    else
        Buckets = static_cast<FNode*>(GunAlloc(BucketCount * sizeof(FNode)));
    for (unsigned short Index = 0; Index < BucketCount; ++Index)
    {
        FNode* const Head = &Buckets[Index];
        Head->Next = Head;
        Head->Prev = Head;
        Head->Value = nullptr;
        Head->Bucket = Index | RemovedBit;
    }
}

template <class TValue, class TKey>
TGunHashTable<TValue, TKey>::~TGunHashTable()
{
    for (unsigned short Index = 0; Index < BucketCount; ++Index)
    {
        FNode* const Head = &Buckets[Index];
        FNode* Node = Head->Next;
        while (Node != Head)
        {
            FNode* const Next = Node->Next;
            TGunHashNodePool::Pool->Free(Node);
            Node = Next;
        }
    }
    if (BucketCount > 1)
        GunFree(Buckets);
    Buckets = nullptr;
    TGunHashNodePool::Release();
}

template <class TValue, class TKey>
bool TGunHashTable<TValue, TKey>::ForEach(FVisit Visit, void* Context)
{
    ++IterationDepth;
    for (unsigned short Index = 0; Index < BucketCount; ++Index)
    {
        FNode* const Head = &Buckets[Index];
        for (FNode* Node = Head->Next; Node != Head; Node = Node->Next)
        {
            if ((Node->Bucket & RemovedBit) != 0)
                continue;
            if (!Visit(Node->Value, Node, Context))
            {
                --IterationDepth;
                return false;
            }
        }
    }
    --IterationDepth;
    return true;
}

template <class TValue, class TKey>
void TGunHashTable<TValue, TKey>::RemoveAll(FDispose Dispose, void* Context)
{
    for (unsigned short Index = 0; Index < BucketCount; ++Index)
    {
        FNode* const Head = &Buckets[Index];
        FNode* Node = Head->Next;
        while (Node != Head)
        {
            if (Dispose != nullptr && Node->Value != nullptr)
            {
                Dispose(Node->Value, Context);
                Node->Value = nullptr;
            }
            FNode* const Next = Node->Next;
            UnlinkAndFree(Node);
            Node = Next;
        }
    }
    Count = 0;
}

template <class TValue, class TKey>
void TGunHashTable<TValue, TKey>::MarkRemoved(FNode* Node, FDispose Dispose, void* Context)
{
    if ((Node->Bucket & RemovedBit) != 0)
        return;
    Node->Bucket |= RemovedBit;
    if (Dispose != nullptr && Node->Value != nullptr)
        Dispose(Node->Value, Context);
    Node->Value = nullptr;
    --Count;
}

template <class TValue, class TKey>
TValue* TGunHashTable<TValue, TKey>::Remove(TKey Key)
{
    FNode* const Head = &Buckets[Hash(Key) & Mask];
    FNode* Node = Head->Next;
    if (Node == Head)
        return nullptr;
    do
    {
        FNode* const Next = Node->Next;
        if ((Node->Bucket & RemovedBit) != 0)
        {
            UnlinkAndFree(Node);
        }
        else
        {
            TValue* const Value = Node->Value;
            if (Compare(Value, Key))
            {
                if (IterationDepth == 0)
                {
                    UnlinkAndFree(Node);
                    --Count;
                    return Value;
                }
                if ((Node->Bucket & RemovedBit) == 0)
                {
                    Node->Bucket |= RemovedBit;
                    Node->Value = nullptr;
                    --Count;
                }
                return Value;
            }
        }
        Node = Next;
    } while (Node != Head);
    return nullptr;
}

template <class TValue, class TKey>
bool TGunHashTable<TValue, TKey>::LinkFront(TValue* Value, unsigned long Index)
{
    FNode* const Head = &Buckets[Index];
    FNode* const Node = static_cast<FNode*>(TGunHashNodePool::Pool->Alloc());
    if (Node == nullptr)
        return false;
    Node->Value = Value;
    Node->Bucket = Index;
    Node->Prev = Head;
    Node->Next = Head->Next;
    Head->Next = Node;
    Node->Next->Prev = Node;
    ++Count;
    return true;
}

template <class TValue, class TKey>
void TGunHashTable<TValue, TKey>::UnlinkAndFree(FNode* Node)
{
    Node->Prev->Next = Node->Next;
    Node->Next->Prev = Node->Prev;
    Node->Prev = nullptr;
    Node->Next = nullptr;
    TGunHashNodePool::Pool->Free(Node);
}

template <class TValue, class TKey>
TGunTable<TValue, TKey>::TGunTable(typename TGunHashTable<TValue, TKey>::FHash HashIn,
                                   typename TGunHashTable<TValue, TKey>::FCompare CompareIn,
                                   typename TGunHashTable<TValue, TKey>::FTouch TouchIn,
                                   unsigned short Size)
    : TGunHashTable<TValue, TKey>(HashIn, CompareIn, TouchIn, Size, 0x10)
{
    HashCopy = HashIn;
    CompareCopy = CompareIn;
}
