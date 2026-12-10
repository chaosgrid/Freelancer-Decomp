// CFXOrientedAppearance, the quad in the node's local frame.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Oriented appearance: one quad per particle in the node's local frame, posed by the
    // set's LocalTransform. List-driven (see FXBillboardAppearance.h). Like the other bounds
    // copies, GetBoundingSphere takes the distance as the fast reciprocal square root times
    // the squared length, with no square root instruction.
    class CFXOrientedAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXOrientedAppearance(const char* primaryIID, const char* factoryName);
        ~CFXOrientedAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // Draws every particle of the node immediately (oriented has no material-batcher
        // branch; only basic, rect, perp and beam queue).
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
    };

} // namespace AlchemyImpl
