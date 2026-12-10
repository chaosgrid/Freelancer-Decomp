// CFXBasicAppearance, the camera-facing quad or triangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Basic appearance: one camera-facing quad or triangle per particle. List-driven (see
    // FXBillboardAppearance.h): particles live on the node's one m_InstanceListHead /
    // m_InstanceListTail list.
    class CFXBasicAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXBasicAppearance(const char* primaryIID, const char* factoryName);
        ~CFXBasicAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // Draw now, or queue on batch list 0 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // The batch flush's per-appearance fill.
        Genresult DACOM_API FillBatchedGeometry() override;
        // Batch begin, and end-and-draw.
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        // APP_FLAG_QUAD_TEXTURE set and clear: one camera-space quad / triangle per particle
        // of this appearance's list into the open draw context.
        void FillQuadGeometry();
        void FillTriangleGeometry();
    };

} // namespace AlchemyImpl
