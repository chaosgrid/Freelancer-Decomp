// CFXParticleAppearance, whose particles own child effects, and its particle record.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // A g_PoolParticle record on a particle appearance's list (the 3-word child-pool list,
    // not the billboard list). It owns two child effects created through
    // IFxEffectLibrary::CreateEffect: the life effect (ParticleApp_LifeName, +0x6c) at spawn
    // and the death effect (ParticleApp_DeathName, +0x70) once the record has aged out.
    // SpawnParticle fills +0x08..+0x2c and +0x6c/+0x70 on the new record, then +0x30..+0x68
    // on the list tail.
    struct ParticleAppRecord : PooledParticle
    {
        // Raw spawn words; the complete field Apply contract exposes only +0x0c..+0x27.
        // Particle's own operations never consume these six seeded words.
        std::uint32_t UnusedSpawnWords_0x30[3];
        Quaternion BlendQuat;   // +0x3c, w x y z: the SmoothRotation slerp state
        std::uint32_t UnusedSpawnWords_0x4c[3];
        Quaternion VelQuat;     // +0x58, w x y z: orientation from the velocity
        float Blend;            // +0x68
        IFxEffect* LifeEffect;  // +0x6c
        IFxEffect* DeathEffect; // +0x70
    };
    static_assert(sizeof(ParticleAppRecord) == 0x74, "retail particle record stride");

    // Particle appearance: each particle is a ParticleAppRecord whose life and death effects
    // are ordinary child effects. The appearance draws nothing itself.
    class CFXParticleAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXParticleAppearance(const char* primaryIID, const char* factoryName);
        ~CFXParticleAppearance() override;

        // Death effects, then the shared compose.
        Genresult DACOM_API ComposeNodeTransform(void* unused, const Transform* parent) override;
        // Age, fields, records.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API SetNodeOuterTime(float outerTime) override;
        Genresult DACOM_API SetNodeLODInput(float lodInput) override;
        // The children's bounds merged.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // Spawn one record + life effect.
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // The set is a CFXParticleAppearancePropertySet (AlchemyInternal.h).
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

        // Borrowed typed cache of the adopted set; clones read the source after callbacks.
        CFXParticleAppearancePropertySet* m_ParticlePropertySet;

        // Move, orient, hand the life effect its transform.
        __declspec(noinline) void IntegrateRecord(PooledParticle* record, const float& dt);
        // On the node's list: unlink, tear the record down (inside
        // ReleaseAppearancePoolItem) and give it back to the pool. Returns the next record.
        PooledParticle* EraseRecord(PooledParticle* record);
    };

} // namespace AlchemyImpl
