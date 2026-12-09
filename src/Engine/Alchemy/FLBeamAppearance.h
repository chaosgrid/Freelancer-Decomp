// CFLBeamAppearance, the ribbon through the particle list.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Set FUN_06204670 (create FUN_06205000).
    //
    // FUN_0620e430 (+0xBC), node twin LAB_062055a0: evict the pool's oldest used
    // item when full, allocate/fill through FUN_0620be90, prepend to the owning
    // node's list, then toggle the ribbon parity byte. This list is the same one
    // used by update and draw; there is no separate private particle list.
    //
    // Draw: FUN_06205620 (batch list 3), outer +0x9C/+0xA0/+0xA4 through the
    // node vtable PTR_FUN_0624b6b0 (+0x4c LAB_062069c0, +0x50 LAB_062069e0,
    // +0x54 LAB_06206a20), draw state FUN_06206850, counts +0x7c LAB_06206a30 /
    // +0x80 LAB_06206a70. See the .cpp.
    // Outer +0x64 on this vtable (PTR_LAB_0624b7d0 + 0x64 = LAB_0620e080,
    // `FLD [ESP+8]; FSTP [outer+0x90]`) is the node Age store: the appearance
    // node sits at outer+0xC, so outer+0x90 = node+0x84. The shared inline
    // SetNodeAge covers it.
    class CFLBeamAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLBeamAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // FUN_0620de30: the per-node update on outer +0x14, run every frame by the
        // IAlchemy UpdateNodes walk. `*(outer+0x90) += Dt` is Age_.
        Genresult DACOM_API UpdateNode(float dt) override;
        // Outer +0x8C FUN_0620e1b0 (`ADD [ESP+4],0xc; JMP`) -> FUN_062050c0. See the .cpp.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // FUN_06205620: draw now, or queue on batch list 3 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // LAB_062069c0 / LAB_062069e0 / LAB_06206a20 (-> FUN_06205720).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;
        // LAB_06206a30 / LAB_06206a70: 5 verts / 0x18 indices per particle, one more
        // unit when descriptor flag 0x100 is set.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06204ef0 (outer thunk 0620df10).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06205000: the set FUN_06204670.
        void CreatePropertySet() override;

    private:
        // FUN_06205720's stack struct at [ESP+0x6c], handed to FUN_06205f00 / FUN_06206020
        // as ECX: the previous ring's four vertex indices (Idx[0] == 0xffff until the first
        // ring), the ring counter, the node, the ribbon basis MulTransform(camera vt+0x10,
        // node+0x4c) and the previous ring's centre.
        struct BeamRingState
        {
            unsigned short Idx[4];  // +0x00
            long Counter;           // +0x08
            CFLBeamAppearance* Node; // +0x0c
            Transform Xform;        // +0x10
            float PrevPos[3];       // +0x40
        };

        // FUN_06206850: blend, texture, fill mode (scoped) and the node's view transform.
        void ApplyDrawState();
        // FUN_06205720: the ribbon over the particle list (newest first).
        void FillRibbon();
        // FUN_06205f00: half width, {R, G, B, A} and the ring's V for particle P.
        void EvalRingParams(const BeamRingState& state, const PooledParticle* p, float* outHalfWidth,
                            float* outRGBA, float* outV);
        // The callers' packing of that {R, G, B, A} into a diffuse colour.
        static unsigned long PackRingColor(const float* rgba);
        // FUN_06206020: one ring of four vertices at Pos, joined to the previous ring.
        void EmitRing(BeamRingState& state, const PooledParticle* p, const float* pos);
        // The join both of them inline once Idx[0] != 0xffff: flag 2 -> a centre vertex and
        // eight triangles (FUN_06208b00 order), else two quads (FUN_06208b50 order).
        void JoinRing(const BeamRingState& state, const float* pos, unsigned long diffuse,
                      const unsigned short* newIdx);

        // node+0xe1: cleared by the node ctor FUN_06204e30, flipped by every spawn
        // (FUN_0620e430 / 0x06205606); FUN_06205f00 / FUN_06206020 pick V0 or V1 by
        // comparing it with the ring counter's low bit.
        bool m_RibbonParity;
    };

} // namespace AlchemyImpl
