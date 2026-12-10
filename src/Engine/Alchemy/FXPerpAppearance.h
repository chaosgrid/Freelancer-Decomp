// CFXPerpAppearance, the quad perpendicular to each particle's velocity.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Perp appearance: one quad per particle perpendicular to its velocity, in the node's
    // local frame. List-driven (see FXBillboardAppearance.h); DrawOrEnqueue is reached from
    // the IAlchemy draw walk and queues when g_Defaults.UseMaterialBatcher is set.
    class CFXPerpAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXPerpAppearance(const char* primaryIID, const char* factoryName);
        ~CFXPerpAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        // Draw now, or queue on batch list 2 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        // One node-local quad per particle into the open draw context.
        void FillGeometry();
    };

} // namespace AlchemyImpl
