// The live per-type effect instance lists (DAT_00674ce0/ce4/ce8), walked by the effect draw
// frame (SpaceEffectsDrawFrame, FUN_004f7810).
//
// Filled by FUN_004f7af0 / FUN_004fc920 when an effect instance activates, not by the
// [EffectType] ini data (that is FUN_004fd5a0). A live Effect* is linked with
// CEffectBase::LinkToTypeList so the bucket walk sees it: link fields at Effect+0x60 (prev), +0x64
// (next), +0x68 (self when linked); the type id at +0x5C must be in [0, 0x2f).
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

// 0x2f buckets: the static initializer LAB_004f6f60 zeroes exactly 0x2f {Count, Head, Tail}
// triples from DAT_00674ce0, and the teardown walk FUN_004f7140 stops at 0x00674f18.
constexpr int EFFECT_TYPE_BUCKET_COUNT = 0x2f;

struct CEffectBase;

// A bucket node: an effect's m_TypeLink (CEffectBase +0x60..+0x68). The bucket's head and tail
// and the node links point at this node, not at the effect.
struct EffectTypeLink
{
    EffectTypeLink* prev;  // +0x00 (Effect+0x60) the previous node, null at the head
    EffectTypeLink* next;  // +0x04 (Effect+0x64) the next node, null at the tail
    CEffectBase* owner;    // +0x08 (Effect+0x68) the effect itself while linked
};
static_assert(sizeof(EffectTypeLink) == 0xc, "effect type link 0xc");

// One retail bucket: count / head / tail (stride 3 dwords from DAT_00674ce0).
struct EffectTypeBucket
{
    int m_Count;              // DAT_00674ce0[i]
    EffectTypeLink* m_Head;   // DAT_00674ce4[i] — an effect's m_TypeLink
    EffectTypeLink* m_Tail;   // DAT_00674ce8[i]

    // FUN_004fc920 — prepend Node (an effect's m_TypeLink) into Bucket.
    void PushFront(EffectTypeLink* node);
};

extern EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_BUCKET_COUNT];

// FUN_004f7af0 is CEffectBase::LinkToTypeList (EffectBase.h).

// The retail unlink-and-release, inlined at three sites: linked only;
// +0x68 = 0, node out of the bucket, count--, then RefCount-- and, at <= 0, slot +0x20 (1).
void EffectTypeListUnlinkAndRelease(void* effect);

// FUN_004f73c0 — every live effect in every bucket: slot +4 (kill), then unlink-and-release.
void EffectTypeListKillAll();
