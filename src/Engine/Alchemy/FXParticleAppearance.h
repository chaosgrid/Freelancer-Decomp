// CFXParticleAppearance, whose particles own child effects, and its particle record.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Set: CFXParticleAppearancePropertySet (create FUN_0622f550, set vtable 0x0624e790).
    //
    // Ctor FUN_0622f430 / FUN_0622f480 (operator new 0xD4, vtable PTR_FUN_0624e530;
    // factory vtable PTR_LAB_0624e4c8, CreateInstance LAB_06230c60). Uses the 3-word
    // child-pool list (pool DAT_06257ac4 = g_PoolParticle, stride 0x74), not the
    // billboard list.
    //
    // Each "particle" is a 0x74 record from
    // g_PoolParticle on this node's list (retail node+0xb4/+0xb8, pool +0xbc) that owns
    // two child EFFECTS created through IFxEffectLibrary::CreateEffect: the life effect
    // (ParticleApp_LifeName, +0x6c) at spawn and the death effect (ParticleApp_DeathName,
    // +0x70) once the record has aged out. The appearance draws nothing itself (outer
    // +0x18 FUN_06231de0 returns 0): the children are ordinary effects. Outer vtable
    // 0x0624e650, node (this+0xc) vtable 0x0624e530.
    // A g_PoolParticle record (stride 0x74). FUN_06231d30 fills +0x08..+0x2c and
    // +0x6c/+0x70, the spawn FUN_0622f6a0 +0x30..+0x68.
    struct ParticleAppRecord
    {
        PooledParticle base;   // Next, Prev, owner node, Six, Age, Duration, 1/Duration
        // Raw spawn words; the complete field Apply contract exposes only +0x0c..+0x27.
        // Particle's own operations never consume these six seeded words.
        std::uint32_t UnusedSpawnWords_0x30[3];
        Quaternion blendQuat;   // +0x3c, w x y z: the SmoothRotation slerp state
        std::uint32_t UnusedSpawnWords_0x4c[3];
        Quaternion velQuat;     // +0x58, w x y z: orientation from the velocity
        float blend;            // +0x68
        IFxEffect* lifeEffect;  // +0x6c
        IFxEffect* deathEffect; // +0x70
    };
    static_assert(sizeof(ParticleAppRecord) == 0x74, "retail particle record stride");

    class CFXParticleAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXParticleAppearance(const char* primaryIID, const char* factoryName);
        ~CFXParticleAppearance() override;

        // Outer +0x10 FUN_06231da0 -> FUN_0622fcf0: death effects, then FUN_062401a0.
        Genresult DACOM_API ComposeNodeTransform(void* unused, const Transform* parent) override;
        // Outer +0x14 FUN_06231dc0 -> FUN_06230370: age, fields, records.
        Genresult DACOM_API UpdateNode(float dt) override;
        // Outer +0x5C FUN_06231f40 -> FUN_0622f8b0 / +0x88 FUN_06232090 -> FUN_0622f960.
        Genresult DACOM_API SetNodeOuterTime(float outerTime) override;
        Genresult DACOM_API SetNodeLODInput(float lodInput) override;
        // Outer +0x8C FUN_062320b0 -> FUN_0622fa10: the children's bounds merged.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // Outer +0xBC FUN_06232270 -> FUN_0622f6a0: spawn one record + life effect.
        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;

        // Outer +0xD0 LAB_06232170 / +0xD4 LAB_06232180.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_0622f480 (outer thunk 06231e10).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48: FUN_0622f550. The set's slots (inner 0x0624e790) are
        // CFXParticleAppearancePropertySet's (AlchemyInternal.h).
        void CreatePropertySet() override;
        void OnPropertySetChanged() override;

    private:
        static void ForwardEffectFloat(IFxEffect* effect,
                                       Genresult (DACOM_API IFxEffect::*method)(float),
                                       const float& value);
        void ForwardChildFloat(Genresult (DACOM_API IFxEffect::*method)(float),
                               const float& value);

        CFXParticleAppearancePropertySet* ParticleProps() const
        {
            return m_ParticlePropertySet;
        }

        // Node +0xc0: borrowed typed cache; clones read the source after callbacks.
        CFXParticleAppearancePropertySet* m_ParticlePropertySet;

        // FUN_0622ff00 (node this, record, Dt): move, orient, hand the life effect its
        // transform.
        __declspec(noinline) void IntegrateRecord(PooledParticle* record, const float& dt);
        // FUN_062306e0 on the node's list: unlink, tear the record down (FUN_06230600,
        // inside ReleaseAppearancePoolItem) and give it back to the pool. Returns the next record.
        PooledParticle* EraseRecord(PooledParticle* record);
    };

} // namespace AlchemyImpl
