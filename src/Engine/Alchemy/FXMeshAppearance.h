// CFXMeshAppearance, one IFxMesh per particle.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Set: CFXMeshAppearancePropertySet (FUN_06224710, create FUN_06224b60, set vtable
    // 0x0624dff0). Overrides the node compose (FUN_06225240)
    // to pose each instance's IFxMesh after composing its own transform; that
    // is the only place retail poses the meshes.
    //
    // Ctor FUN_06224a40 / FUN_06224a90 (operator new 0xD4, vtable PTR_FUN_0624dd90;
    // factory vtable PTR_LAB_0624dd24, CreateInstance LAB_06225e50). Same 3-word
    // child-pool list as particle (pool DAT_06257a48 = g_PoolMesh, stride 0x34).
    class CFXMeshAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXMeshAppearance(const char* primaryIID, const char* factoryName);
        ~CFXMeshAppearance() override;

        // FUN_06224c20 (vtable 0x0624dd90 +0x68): the mesh emit-one. Asks the bound
        // IFxMeshFactory (DAT_06257b9c) for the particle's IFxMesh; see the body.
        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        // Outer +0xBC is FUN_06227330, the this+0xc thunk into FUN_06224c20 (EmitOne).
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override
        {
            return EmitOne(spawn, age, duration);
        }
        // Outer +0x14 -> FUN_06225470. See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;

        // FUN_06225240 (node vtable 0x0624dd90 slot 2; outer thunk FUN_06226e60,
        // this+0xc): FUN_062401a0, then pose every instance's IFxMesh.
        Genresult DACOM_API ComposeNodeTransform(void* unused, const Transform* parent) override;
        // Outer +0x18 FUN_06226ea0 -> FUN_062256a0: each instance's IFxMesh draws itself.
        Genresult DACOM_API DrawOrEnqueue() override;

        // Outer +0xD0 LAB_06227230 / +0xD4 LAB_06227240.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06224a90 (outer thunk 06226ed0).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

        // FUN_06225000 (inner +0x34), raw center/radius output.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

    protected:
        // Node slot +0x48: FUN_06224b60. The set's slots (inner 0x0624dff0) are
        // CFXMeshAppearancePropertySet's (AlchemyInternal.h).
        void CreatePropertySet() override;

    private:
        CFXMeshAppearancePropertySet* MeshProps() const
        {
            return m_MeshPropertySet;
        }

        CFXMeshAppearancePropertySet* m_MeshPropertySet; // inner +0xc0, non-owning cache.
    };

} // namespace AlchemyImpl
