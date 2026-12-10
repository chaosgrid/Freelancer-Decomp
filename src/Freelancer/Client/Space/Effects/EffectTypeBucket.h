// The live per-type effect instance lists, walked by the effect draw frame
// (SpaceEffectsDrawFrame).
//
// Filled by CEffectBase::LinkToTypeList when an effect instance activates, not by the
// [EffectType] ini data. A live effect is linked with CEffectBase::LinkToTypeList so the
// bucket walk sees it, through its TypeLink; its EffectTypeID must be in
// [0, EFFECT_TYPE_BUCKET_COUNT).
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

// One bucket per effect type; the startup clear and the teardown walk cover exactly this
// many.
constexpr int EFFECT_TYPE_BUCKET_COUNT = 0x2f;

struct CEffectBase;

// A bucket node: an effect's TypeLink. The bucket's head and tail and the node links point at
// this node, not at the effect.
struct EffectTypeLink
{
    EffectTypeLink* Prev;  // the previous node, null at the head
    EffectTypeLink* Next;  // the next node, null at the tail
    CEffectBase* Owner;    // the effect itself while linked
};

// One bucket: count, head and tail.
struct EffectTypeBucket
{
    int Count;
    EffectTypeLink* Head;   // an effect's TypeLink
    EffectTypeLink* Tail;

    // Prepend node (an effect's TypeLink) into the bucket.
    void PushFront(EffectTypeLink* node);
};

extern EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_BUCKET_COUNT];

// Every live effect in every bucket: Kill, then unlink-and-release.
void EffectTypeListKillAll();
