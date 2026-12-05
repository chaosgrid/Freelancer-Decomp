// The live effect lists, one bucket per effect type: link, unlink and kill-all.
//
// The buckets are declared in EffectTypeBucket.h.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectTypeBucket.h"
#include "EffectBase.h"

EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_BUCKET_COUNT] = {};

void EffectTypeBucket::PushFront(EffectTypeLink* node)
{
    // FUN_004fc920 (on the bucket): only the node is tested.
    if (node == nullptr)
        return;

    node->next = m_Head;
    node->prev = nullptr;
    if (m_Head != nullptr)
    {
        m_Head->prev = node;
        m_Head = node;
        ++m_Count;
        return;
    }
    m_Tail = node;
    m_Head = node;
    ++m_Count;
}

void CEffectBase::LinkToTypeList()
{
    // FUN_004f7af0: no test of `this`, no range test on the type id.
    if (m_TypeLink.owner != nullptr)
        return;
    if ((m_EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
        return;

    unsigned const typeID = m_EffectTypeID;

    EffectTypeLink* const node = &m_TypeLink;
    m_TypeLink.owner = this;
    g_EffectTypeBuckets[typeID].PushFront(node);
    m_RefCount += 1;
}

void EffectTypeListUnlinkAndRelease(void* effectPtr)
{
    // Inlined in retail's bucket walk, FUN_004f7140 and FUN_004f73c0: only a linked effect is
    // touched; the link's owner is cleared FIRST, the node is unlinked from its type's bucket,
    // the bucket count drops, then the link's reference is released (signed; below 1 deletes).
    CEffectBase* const effect = static_cast<CEffectBase*>(effectPtr);
    if (effect->m_TypeLink.owner == nullptr)
        return;

    EffectTypeBucket* const bucket = &g_EffectTypeBuckets[effect->m_EffectTypeID];
    EffectTypeLink* const node = &effect->m_TypeLink;
    effect->m_TypeLink.owner = nullptr;

    EffectTypeLink* const prev = node->prev;
    EffectTypeLink* const next = node->next;
    if (prev == nullptr)
    {
        bucket->m_Head = next;
        if (next != nullptr)
            next->prev = nullptr;
        else
            bucket->m_Tail = nullptr;
    }
    else if (next == nullptr)
    {
        bucket->m_Tail = prev;
        prev->next = nullptr;
    }
    else
    {
        prev->next = next;
        next->prev = prev;
    }
    node->prev = nullptr;
    node->next = nullptr;
    --bucket->m_Count;

    int const remaining = (int)effect->m_RefCount - 1;
    effect->m_RefCount = (unsigned)remaining;
    if (remaining <= 0)
        delete effect;
}

void EffectTypeListKillAll()
{
    // FUN_004f73c0 (and the first half of FUN_004f7140): for every bucket, as long as it has a
    // head, take the head's effect (the node's owner), run its slot +4 (kill -- which links it
    // if needed), then unlink it and drop the link's reference. The head is re-read each time,
    // so the loop ends when the bucket is empty.
    for (int index = 0; index < EFFECT_TYPE_BUCKET_COUNT; ++index)
    {
        EffectTypeBucket* const bucket = &g_EffectTypeBuckets[index];
        while (bucket->m_Head != nullptr)
        {
            CEffectBase* const effect = bucket->m_Head->owner;
            effect->Kill();
            EffectTypeListUnlinkAndRelease(effect);
        }
    }
}
