// CFXMeshAppearance, one IFxMesh per particle.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Mesh appearance: one IFxMesh per particle, on the same 3-word child-pool list as the
    // particle appearance (g_PoolMesh). Overrides the node compose to pose each instance's
    // IFxMesh after composing its own transform; that is the only place the meshes are
    // posed.
    class CFXMeshAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXMeshAppearance(const char* primaryIID, const char* factoryName);
        ~CFXMeshAppearance() override;

        // The mesh emit-one. Asks the bound IFxMeshFactory for the particle's IFxMesh; see
        // the body.
        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override
        {
            return EmitOne(spawn, age, duration);
        }
        Genresult DACOM_API UpdateNode(float dt) override;

        // The shared compose, then pose every instance's IFxMesh.
        Genresult DACOM_API ComposeNodeTransform(void* unused, const Transform* parent) override;
        // Each instance's IFxMesh draws itself.
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

        // Raw center/radius output.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

    protected:
        // The set is a CFXMeshAppearancePropertySet (AlchemyInternal.h).
        void CreatePropertySet() override;

    private:
        CFXMeshAppearancePropertySet* MeshProps() const
        {
            return m_MeshPropertySet;
        }

        CFXMeshAppearancePropertySet* m_MeshPropertySet; // non-owning cache of the adopted set
    };

} // namespace AlchemyImpl
