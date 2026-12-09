// CFXPerpAppearance, the quad perpendicular to each particle's velocity.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Set FUN_062323a0 (create FUN_06232b00).
    //
    // List-driven (see FXBillboardAppearance.h); GetBoundingSphere is FUN_06232cc0.
    // DrawOrEnqueue is IGenericFx +0x18 (outer thunk FUN_06235700 @0624e9e8), reached
    // from the IAlchemy draw walk LAB_06201910; the batcher gate is DAT_06257919
    // (g_Defaults.useMaterialBatcher).
    class CFXPerpAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXPerpAppearance(const char* primaryIID, const char* factoryName);
        ~CFXPerpAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        // FUN_06233170: draw now, or queue on batch list 2 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x9C FUN_06235a40, +0xA0 FUN_06235a60, +0xA4 FUN_06235b40 (-> FUN_06233330).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        // Outer +0x14 (FUN_06233040), +0x8C (FUN_06232cc0). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // Outer +0xD0 LAB_06235b90 / +0xD4 LAB_06235bb0.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06232a00 (outer thunk 06235730).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06232b00: the set FUN_062323a0.
        void CreatePropertySet() override;

    private:
        // FUN_06233330: one node-local quad per particle into the open draw context.
        void FillGeometry();
    };

} // namespace AlchemyImpl
