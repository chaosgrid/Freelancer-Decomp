// CFLDustAppearance, the camera-space dust streaks.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // CFLDustAppearance: the outer ctor installs PTR_LAB_0624c1b8 (0x0620f651) with the
    // node vtable PTR_FUN_0624c098 at outer+0xc (node ctor FUN_0620f4e0). Outer +0x14
    // FUN_06212220 -> node FUN_0620fb70 (update), outer +0x18 FUN_06212240 -> node +0x10
    // FUN_0620fcb0 (draw), outer +0xBC FUN_06212700 (spawn), outer +0xD0 / +0xD4
    // FUN_062125e0 / FUN_06212600 (count * 4 / count * 6).
    // Node fields beyond the shared list layout (node+0xd8 head, +0xdc tail, +0xe0 pool,
    // +0xe4 count, +0xe8 descriptor), all set by FUN_0620f4e0:
    //   +0xec  12 floats, the view transform of the last draw (ctor: identity);
    //   +0x11c the last update's Dt (ctor: 0.05, 0x3d4ccccd);
    //   +0x120 the camera position of the last draw, +0x12c its view-space step length
    //          (ctor: 0).
    // Particles carry their previous view-space position at +0x30 (pool stride 0x3C).
    class CFLDustAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLDustAppearance(const char* primaryIID, const char* factoryName);

        // Outer +0x14 -> FUN_0620fb70, the per-node update. See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        // Outer +0x8C -> FUN_0620f830 (thunk 06212510). See the .cpp.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // Outer +0xBC FUN_06212700, the spawn. See the .cpp.
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        // Outer +0x18 -> FUN_0620fcb0: draws every particle at once, in view space (no
        // batcher branch). See the .cpp.
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_0620f600 (outer thunk 06212270).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_0620f6b0: the set FUN_0620ef80.
        void CreatePropertySet() override;

    private:
        Transform m_ViewXform;    // node+0xec
        float m_LastDt;           // node+0x11c
        Vector m_LastCameraPos;   // node+0x120
        float m_LastCameraStep;   // node+0x12c
    };

} // namespace AlchemyImpl
