// CFXBasicAppearance, the camera-facing quad or triangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Set FUN_06215570 (create FUN_06215e80), tables in FXBillboardAppearance.cpp.
    //
    // List-driven (see FXBillboardAppearance.h): particles live on the node's one
    // m_InstanceListHead/Tail_ list; GetBoundingSphere is FUN_06216090.
    class CFXBasicAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXBasicAppearance(const char* primaryIID, const char* factoryName);
        ~CFXBasicAppearance() override;

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // FUN_06217640: draw now, or queue on batch list 0 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0xA4, LAB_062194b0 -> LAB_06217a60: the batch flush's per-appearance fill.
        Genresult DACOM_API FillBatchedGeometry() override;
        // Outer +0x9C FUN_06219390 / +0xA0 FUN_062193b0: batch begin, and end-and-draw.
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;

        // Outer +0x14 (FUN_06216420), +0x8C (FUN_06216090). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // Outer +0xD0 LAB_06219520 / +0xD4 LAB_06219540.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06215d80 (outer thunk 06218df0).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06215e80: the set FUN_06215570.
        void CreatePropertySet() override;

    private:
        // FUN_06216550 (descriptor flag 2 set) and FUN_06216f20 (clear): one camera-space
        // quad / triangle per particle of this appearance's list into the open draw context.
        void FillQuadGeometry();
        void FillTriangleGeometry();
    };

} // namespace AlchemyImpl
