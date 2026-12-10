// CFLBeamAppearance, the ribbon through the particle list.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Beam appearance: every spawn prepends its particle to the node's list (the same list
    // update and draw use) and flips the ribbon parity; the draw builds one ribbon through
    // the list, newest first.
    class CFLBeamAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLBeamAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // The per-node update, run every frame by the IAlchemy UpdateNodes walk:
        // m_Age += dt.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // Draw now, or queue on batch list 3 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;
        // 5 verts / 0x18 indices per particle, one more unit when
        // APP_FLAG_BEAM_DUPE_FIRST_PARTICLE is set.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        // FillRibbon's ring state, handed to EvalRingParams / EmitRing: the previous ring's
        // four vertex indices (Idx[0] == 0xffff until the first ring), the ring counter, the
        // node, the ribbon basis (the camera transform composed with m_NodeWorldXform) and
        // the previous ring's centre.
        struct BeamRingState
        {
            unsigned short Idx[4];
            long Counter;
            CFLBeamAppearance* Node;
            Transform Xform;
            float PrevPos[3];
        };

        // Blend, texture, fill mode (scoped) and the node's view transform.
        void ApplyDrawState();
        // The ribbon over the particle list (newest first).
        void FillRibbon();
        // Half width, {R, G, B, A} and the ring's V for particle p.
        void EvalRingParams(const BeamRingState& state, const PooledParticle* p, float* outHalfWidth,
                            float* outRGBA, float* outV);
        // The callers' packing of that {R, G, B, A} into a diffuse colour.
        static unsigned long PackRingColor(const float* rgba);
        // One ring of four vertices at pos, joined to the previous ring.
        void EmitRing(BeamRingState& state, const PooledParticle* p, const float* pos);
        // The join both of them run once Idx[0] != 0xffff: APP_FLAG_QUAD_TEXTURE -> a centre
        // vertex and eight triangles, else two quads.
        void JoinRing(const BeamRingState& state, const float* pos, unsigned long diffuse,
                      const unsigned short* newIdx);

        // Cleared by the constructor, flipped by every spawn; EvalRingParams / EmitRing pick
        // V0 or V1 by comparing it with the ring counter's low bit.
        bool m_RibbonParity;
    };

} // namespace AlchemyImpl
