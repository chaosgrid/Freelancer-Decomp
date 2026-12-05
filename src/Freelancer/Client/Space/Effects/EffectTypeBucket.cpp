// The live effect lists, one bucket per effect type: link, unlink and kill-all.
//
// The buckets are declared in EffectTypeBucket.h.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectTypeBucket.h"
#include "EffectBase.h"

EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_BUCKET_COUNT] = {};

// Helpers local to this file.
namespace
{
    void** NodePrev(void* node)
    {
        return &static_cast<EffectTypeLink*>(node)->prev;
    }

    void** NodeNext(void* node)
    {
        return &static_cast<EffectTypeLink*>(node)->next;
    }

    // The owning effect's m_LinkSelf.
    void* NodeOwner(void* node)
    {
        return static_cast<EffectTypeLink*>(node)->owner;
    }

    void* EffectLinkNode(CEffectBase* effect)
    {
        return &effect->m_LinkPrev;
    }
} // namespace

void EffectTypeBucket::PushFront(void* node)
{
    // FUN_004fc920 (on the bucket): only the node is tested.
    if (node == nullptr)
        return;

    *NodeNext(node) = m_Head;
    *NodePrev(node) = nullptr;
    if (m_Head != nullptr)
    {
        *NodePrev(m_Head) = node;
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
    if (m_LinkSelf != nullptr)
        return;
    if ((m_EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
        return;

    unsigned const typeID = m_EffectTypeID;

    void* const node = EffectLinkNode(this);
    m_LinkSelf = this;
    g_EffectTypeBuckets[typeID].PushFront(node);
    m_RefCount += 1;
}

void EffectTypeListUnlinkAndRelease(void* effectPtr)
{
    // Inlined in retail's bucket walk, FUN_004f7140 and FUN_004f73c0: only a linked effect is
    // touched; +0x68 is cleared FIRST, the +0x60 node is unlinked from bucket[+0x5c], the bucket
    // count drops, then the link's reference is released (signed; below 1 deletes).
    CEffectBase* const effect = static_cast<CEffectBase*>(effectPtr);
    if (effect->m_LinkSelf == nullptr)
        return;

    EffectTypeBucket* const bucket = &g_EffectTypeBuckets[effect->m_EffectTypeID];
    void* const node = EffectLinkNode(effect);
    effect->m_LinkSelf = nullptr;

    void* const prev = *NodePrev(node);
    void* const next = *NodeNext(node);
    if (prev == nullptr)
    {
        bucket->m_Head = next;
        if (next != nullptr)
            *NodePrev(next) = nullptr;
        else
            bucket->m_Tail = nullptr;
    }
    else if (next == nullptr)
    {
        bucket->m_Tail = prev;
        *NodeNext(prev) = nullptr;
    }
    else
    {
        *NodeNext(prev) = next;
        *NodePrev(next) = prev;
    }
    *NodePrev(node) = nullptr;
    *NodeNext(node) = nullptr;
    --bucket->m_Count;

    int const remaining = (int)effect->m_RefCount - 1;
    effect->m_RefCount = (unsigned)remaining;
    if (remaining <= 0)
        delete effect;
}

void EffectTypeListKillAll()
{
    // FUN_004f73c0 (and the first half of FUN_004f7140): for every bucket, as long as it has a
    // head, take the head's effect (node +8, i.e. Effect+0x68), run its slot +4 (kill -- which
    // links it if needed), then unlink it and drop the link's reference. The head is re-read
    // each time, so the loop ends when the bucket is empty.
    for (int index = 0; index < EFFECT_TYPE_BUCKET_COUNT; ++index)
    {
        EffectTypeBucket* const bucket = &g_EffectTypeBuckets[index];
        while (bucket->m_Head != nullptr)
        {
            CEffectBase* const effect = static_cast<CEffectBase*>(NodeOwner(bucket->m_Head));
            effect->Kill();
            EffectTypeListUnlinkAndRelease(effect);
        }
    }
}
