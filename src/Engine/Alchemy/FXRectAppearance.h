// CFXRectAppearance, the node-local rectangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Set FUN_06237840 (create FUN_06238150).
    //
    // List-driven (see FXBillboardAppearance.h). GetBoundingSphere is FUN_06238280, the side-length
    // member of the billboard bounds family (see CFXBasicAppearance::GetBoundingSphere): the
    // radius is the larger side ramp (+0x7c / +0x80, B > C ? B : C) times the
    // +0x78 ramp times the effectScaleRamp value.
    class CFXRectAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXRectAppearance(const char* primaryIID, const char* factoryName);
        ~CFXRectAppearance() noexcept(false) override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // FUN_062388b0: draw now, or queue on batch list 1 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x9C LAB_0623b140, +0xA0 FUN_0623b1a0, +0xA4 FUN_0623b2a0 (-> FUN_06238a70).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        // Outer +0x14 (FUN_06238780), +0x8C (FUN_06238280). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // FUN_0623b2c0, outer +0xA8: fixed unsupported result, no side effects.
        Genresult DACOM_API Pad42() override { return (Genresult)0xfffffff9; }

        // Outer +0xD0 LAB_0623b2f0 / +0xD4 LAB_0623b310.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06238050 (outer thunk 0623ac80).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06238150: the set FUN_06237840.
        void CreatePropertySet() override;

    private:
        // FUN_06238a70: one node-local quad per particle into the open draw context.
        void FillGeometry();
    };

} // namespace AlchemyImpl
