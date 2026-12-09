// CFXOrientedAppearance, the quad in the node's local frame.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Set FUN_0622b3e0 (create FUN_0622bcc0).
    //
    // List-driven (see FXBillboardAppearance.h); GetBoundingSphere is FUN_0622bed0. Like all five
    // copies it uses no FSQRT: the distance is the 0x5f3759df reciprocal square root
    // FUN_06206b30 times LenSq.
    class CFXOrientedAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXOrientedAppearance(const char* primaryIID, const char* factoryName);
        ~CFXOrientedAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // FUN_0622c500: one function that draws every particle of the node immediately
        // (oriented has no material-batcher branch -- the four FUN_06201c70 call sites
        // are basic/rect/perp/beam). See the .cpp.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x14 (FUN_0622c3d0), +0x8C (FUN_0622bed0 via FUN_0622eca0). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_0622bbc0 (outer thunk 0622ea00).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_0622bcc0: the set FUN_0622b3e0.
        void CreatePropertySet() override;
    };

} // namespace AlchemyImpl
