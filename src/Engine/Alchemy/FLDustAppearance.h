// CFLDustAppearance, the camera-space dust streaks.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Dust appearance: camera-space streaks from each particle's previous view-space
    // position (PooledDustParticle::LastViewPos) to its current one, faded by how fast
    // the camera moves.
    class CFLDustAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLDustAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        // Draws every particle at once, in view space (no batcher branch).
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        Transform m_ViewXform;    // the view transform of the last draw (starts as identity)
        float m_LastDt;           // the last update's dt (starts at 0.05)
        Vector m_LastCameraPos;   // the camera position of the last draw
        float m_LastCameraStep;   // its view-space step length
    };

} // namespace AlchemyImpl
