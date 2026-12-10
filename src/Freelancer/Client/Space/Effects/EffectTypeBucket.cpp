// The live effect lists, one bucket per effect type: link, unlink and kill-all.
//
// The buckets are declared in EffectTypeBucket.h.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectTypeBucket.h"
#include "EffectBase.h"

EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_BUCKET_COUNT] = {};

// Retail: 0x004fc920
void EffectTypeBucket::PushFront(EffectTypeLink* node)
{
    // Only the node is tested.
    if (node == nullptr)
        return;

    node->Next = Head;
    node->Prev = nullptr;
    if (Head != nullptr)
    {
        Head->Prev = node;
        Head = node;
        ++Count;
        return;
    }
    Tail = node;
    Head = node;
    ++Count;
}

// Retail: 0x004f7af0
void CEffectBase::LinkToTypeList()
{
    // No test of `this`, no range test on the type id.
    if (TypeLink.Owner != nullptr)
        return;
    if ((EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
        return;

    unsigned const typeID = EffectTypeID;

    EffectTypeLink* const node = &TypeLink;
    TypeLink.Owner = this;
    g_EffectTypeBuckets[typeID].PushFront(node);
    RefCount += 1;
}

void CEffectBase::UnlinkFromTypeListAndRelease()
{
    // Written out in the original's bucket walk, EffectSystemShutdown and
    // EffectTypeListKillAll: only a linked effect is touched; the link's owner is cleared FIRST, the node is unlinked from its type's bucket,
    // the bucket count drops, then the link's reference is released (signed; below 1 deletes).
    if (TypeLink.Owner == nullptr)
        return;

    EffectTypeBucket* const bucket = &g_EffectTypeBuckets[EffectTypeID];
    EffectTypeLink* const node = &TypeLink;
    TypeLink.Owner = nullptr;

    EffectTypeLink* const prev = node->Prev;
    EffectTypeLink* const next = node->Next;
    if (prev == nullptr)
    {
        bucket->Head = next;
        if (next != nullptr)
            next->Prev = nullptr;
        else
            bucket->Tail = nullptr;
    }
    else if (next == nullptr)
    {
        bucket->Tail = prev;
        prev->Next = nullptr;
    }
    else
    {
        prev->Next = next;
        next->Prev = prev;
    }
    node->Prev = nullptr;
    node->Next = nullptr;
    --bucket->Count;

    int const remaining = (int)RefCount - 1;
    RefCount = (unsigned)remaining;
    if (remaining <= 0)
        delete this;
}

// Retail: 0x004f73c0
void EffectTypeListKillAll()
{
    // Also the first half of EffectSystemShutdown: for every bucket, as long as it has a head,
    // take the head's effect (the node's owner), run its Kill (which links it if needed), then
    // unlink it and drop the link's reference. The head is re-read each time,
    // so the loop ends when the bucket is empty.
    for (int index = 0; index < EFFECT_TYPE_BUCKET_COUNT; ++index)
    {
        EffectTypeBucket* const bucket = &g_EffectTypeBuckets[index];
        while (bucket->Head != nullptr)
        {
            CEffectBase* const effect = bucket->Head->Owner;
            effect->Kill();
            effect->UnlinkFromTypeListAndRelease();
        }
    }
}
