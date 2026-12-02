// The particle pools: AlchemyDefaults, the pool links and AppearancePool, and the pooled
// particle records (PooledParticle and its perp, dust, mesh and beam forms).
//
// Not standalone: included from alchemy_types.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

namespace AlchemyImpl
{
    struct AlchemyDefaults
    {
        unsigned long basicPoolSize;
        unsigned long particlePoolSize;
        unsigned long rectPoolSize;
        unsigned long perpPoolSize;
        unsigned long meshPoolSize;
        unsigned long orientedPoolSize;
        unsigned long dustPoolSize;
        unsigned long beamPoolSize;
        unsigned char useMaterialBatcher;
    };

    // FUN_0623ebc0 pool: +0 Items, +4 FreeNodes (count*{Next,Prev}), +8 stride,
    // +0xC capacity, +0x10 free count, +0x14/+0x18 used head/tail,
    // +0x1C/+0x20 free head/tail. Alloc/free only — no particle update.
    struct PoolLink
    {
        PoolLink* next;
        PoolLink* prev;
    };

    struct AppearancePool
    {
        void* m_Items;
        PoolLink* m_FreeNodes;
        unsigned long m_Stride;
        unsigned long m_Capacity;
        unsigned long m_FreeCount;
        PoolLink* m_UsedHead;
        PoolLink* m_UsedTail;
        PoolLink* m_FreeHead;
        PoolLink* m_FreeTail;

        // FUN_0623ec90 (thiscall): takes a node off the free chain, returns its item or null.
        void* AllocItem();
        // FUN_0623ecf0 (thiscall, RET 4): gives the item's node back to the free chain.
        void FreeItem(void* item);
        // FUN_0623eb40 (thiscall): frees the item and node buffers and zeroes the pool (the
        // original also unlinks every node first; see the definition).
        void Free();
        // The counters and chain heads zeroed (inline in retail).
        void ResetLists();
    };

    // Pool item: FUN_0620be90 / FUN_06215f40. Stride Basic 0x30; Beam/Mesh 0x34
    // Extra2 +0x30 = COM (FUN_062257b0), not a 3x3.
    //
    // STRIDE_PARTICLE (0x74, g_PoolParticle / CFXParticleAppearance only): the tail
    // past these 0x30 bytes is ParticleAppRecord (alchemy_appearances.h) -- +0x30
    // and +0x4c float triples, +0x3c / +0x58 quaternions, +0x68 blend, and at
    // +0x6c / +0x70 the record's life and death child EFFECTS (IFxEffect from
    // IFxEffectLibrary::CreateEffect, keyed by ParticleApp_LifeName / m_DeathName). The
    // spawn FUN_0622f6a0 (CFXParticleAppearance::SpawnParticle) builds them; the record
    // teardown FUN_06230600 (ReleaseAppearancePoolItem's g_PoolParticle branch) calls IFxEffect
    // slot 13(7) on each and releases them.
    struct PooledParticle
    {
        PooledParticle* next;
        PooledParticle* prev;
        CGenericFXObjectBase* appearance;
        Vector pos;
        Vector vel;
        float age;
        float duration;
        float invDuration;
    };

    static_assert(sizeof(PooledParticle) == 0x30,
                  "FPooledParticle must match Basic/Rect stride 0x30");

    // A g_PoolPerp record (stride STRIDE_PERP 0x3C): the billboard axis CFXPerpAppearance
    // seeds at spawn (FUN_06235db0) and carries from frame to frame (FUN_06233330).
    struct PooledPerpParticle : PooledParticle
    {
        Vector axis;            // +0x30
    };
    static_assert(offsetof(PooledPerpParticle, axis) == 0x30, "perp record Axis");
    static_assert(sizeof(PooledPerpParticle) == 0x3C, "perp record stride 0x3C");

    // A g_PoolDust record (stride STRIDE_DUST 0x3C): the camera-space position CFLDustAppearance
    // stores at spawn (FUN_06212700) and on every draw (FUN_0620fcb0), where a streak starts.
    struct PooledDustParticle : PooledParticle
    {
        Vector lastViewPos;     // +0x30
    };
    static_assert(offsetof(PooledDustParticle, lastViewPos) == 0x30, "dust record LastViewPos");
    static_assert(sizeof(PooledDustParticle) == 0x3C, "dust record stride 0x3C");

    // A g_PoolMesh record (stride STRIDE_MESH 0x34): the particle's own mesh, a counted copy
    // FUN_06224c20 stores through FUN_062257b0; updated, drawn and destroyed with the record.
    struct PooledMeshParticle : PooledParticle
    {
        IFxMesh* mesh;          // +0x30
    };
    static_assert(offsetof(PooledMeshParticle, mesh) == 0x30, "mesh record Mesh");
    static_assert(sizeof(PooledMeshParticle) == 0x34, "mesh record stride 0x34");

    // A g_PoolBeam record (stride STRIDE_BEAM 0x34): the spawn FUN_0620e430 copies node+0xdc
    // (zero from the node ctors) into +0x30; the shared emit and release treat the word as a
    // COM slot (FUN_062257b0 / Release).
    struct PooledBeamParticle : PooledParticle
    {
        IDAComponent* Field_0x30;   // +0x30 always null for beams: spawn FUN_0620e430 stores 0, the shared emit/release
                                    // only reset or Release it
    };
    static_assert(offsetof(PooledBeamParticle, Field_0x30) == 0x30, "beam record +0x30");
    static_assert(sizeof(PooledBeamParticle) == 0x34, "beam record stride 0x34");
}
