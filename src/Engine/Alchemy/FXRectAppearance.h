// CFXRectAppearance, the node-local rectangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Rect appearance: one node-local rectangle per particle along its velocity. List-driven
    // (see FXBillboardAppearance.h). GetBoundingSphere is the side-length member of the
    // billboard bounds family (see CFXBasicAppearance::GetBoundingSphere): the radius is the
    // larger side ramp (TexFrameRamp / AxisOverrideRamp, B > C ? B : C) times
    // PrimarySizeRamp times the EffectScaleRamp value.
    class CFXRectAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXRectAppearance(const char* primaryIID, const char* factoryName);
        ~CFXRectAppearance() noexcept(false) override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // Draw now, or queue on batch list 1 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // Fixed unsupported result, no side effects.
        Genresult DACOM_API Pad42() override { return (Genresult)0xfffffff9; }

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
