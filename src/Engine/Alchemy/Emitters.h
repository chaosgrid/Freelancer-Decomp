// The three generic emitters (CFXConeEmitter, CFXCubeEmitter, CFXSphereEmitter): their property
// sets, the shared emitter base CFXEmitterBase (lifetime and particle spawning) and the
// per-shape samplers.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Each emitter is one CGenericFXObjectBase-derived class; the original splits it into an
// outer interface object and an embedded node object.
//
// Per frame: CAlchemy::UpdateNodes calls IGenericFx::UpdateNode on every node. For an
// emitter that is the per-type update: evaluate the shape properties at (outer time,
// dt + age), cache them, then run the shared emitter body CFXEmitterBase::UpdateEmitter,
// which ticks the lifetime and spawns particles through the per-type sampler
// (EmitParticle below).
//
// Properties live in the emitter's property set (made by CreatePropertySet and shared
// with clones): the emitter part built by CFXEmitterPropertySet and the shape part by the
// per-type set. Every value but InitialParticles is a ramp with a default key, evaluated
// by the update. The sets below hold them; the reader fills the ramps in place through
// the getters.
namespace AlchemyImpl
{
    __declspec(noinline) Genresult ForwardTestParticleSpawn(
        IGenericFx* appearance, const ParticleSpawn* spawn, const float& ageOffset, const float& lifeSpan);
    __declspec(noinline) Genresult ForwardSpawnParticle(
        IGenericFx* appearance, const ParticleSpawn* spawn, const float& ageOffset, const float& lifeSpan);

    // The emitter part of every emitter's property set; the values after each member are
    // its property name and default.
    class CFXEmitterPropertySet : public CFXNodePropertySet
    {
    public:
        CFXEmitterPropertySet();
        ~CFXEmitterPropertySet() override;

        // Emitter_InitialParticles (int), Emitter_LODCurve, the six animated ramps, and
        // the enumeration (the base rows, then the emitter rows).
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* FrequencyRamp;       // Emitter_Frequency, 100
        INestedSingleRamp* MaxParticlesRamp;     // Emitter_MaxParticles, 10000
        INestedSingleRamp* InitLifeSpanRamp;     // Emitter_InitLifeSpan, 2
        INestedSingleRamp* PressureRamp;         // Emitter_Pressure, 10
        INestedSingleRamp* EmitCountRamp;        // Emitter_EmitCount, 0
        INestedSingleRamp* VelocityApproachRamp; // Emitter_VelocityApproach, 0
        unsigned long InitialParticles;          // Emitter_InitialParticles, 0
        INestedSingleRamp* LODCurveRamp;         // Emitter_LODCurve (single-ramp ramp), 1
    };

    // The cone emitter's property set.
    class CFXConeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXConeEmitterPropertySet();
        ~CFXConeEmitterPropertySet() override;

        // The four shape ramps, else the emitter set's; the enumeration adds the cone rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* MinRadiusRamp; // ConeEmitter_MinRadius, 0
        INestedSingleRamp* MaxRadiusRamp; // ConeEmitter_MaxRadius, 1
        INestedSingleRamp* MinSpreadRamp; // ConeEmitter_MinSpread, 0 (deg)
        INestedSingleRamp* MaxSpreadRamp; // ConeEmitter_MaxSpread, 0 (deg)
    };

    // The cube emitter's property set.
    class CFXCubeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXCubeEmitterPropertySet();
        ~CFXCubeEmitterPropertySet() override;

        // The five shape ramps, else the emitter set's; the enumeration adds the cube rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* WidthRamp;     // CubeEmitter_Width, 5
        INestedSingleRamp* HeightRamp;    // CubeEmitter_Height, 5
        INestedSingleRamp* DepthRamp;     // CubeEmitter_Depth, 5
        INestedSingleRamp* MinSpreadRamp; // CubeEmitter_MinSpread, 0 (deg)
        INestedSingleRamp* MaxSpreadRamp; // CubeEmitter_MaxSpread, 15 (deg)
    };

    // The sphere emitter's property set.
    class CFXSphereEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXSphereEmitterPropertySet();
        ~CFXSphereEmitterPropertySet() override;

        // The two shape ramps, else the emitter set's; the enumeration adds the sphere rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetMinRadiusRamp() const { return m_MinRadiusRamp; }
        INestedSingleRamp* GetMaxRadiusRamp() const { return m_MaxRadiusRamp; }

    private:
        INestedSingleRamp* m_MinRadiusRamp; // SphereEmitter_MinRadius, 0
        INestedSingleRamp* m_MaxRadiusRamp; // SphereEmitter_MaxRadius, 1
    };

    class CFXEmitterBase : public CGenericFXObjectBase
    {
    public:
        // The same for the cone, cube and sphere: the emit state zeroed,
        // m_ResetEmitHistory = 1, m_EmitterXform = identity, m_IsEmitterNode = 1.
        CFXEmitterBase(const char* primaryIID, const char* factoryName);
        ~CFXEmitterBase() override;

        // Swap the associated appearance (Release old, AddRef new), always set
        // m_ResetEmitHistory = 1, then AddEmitterRef on the (possibly unchanged) appearance
        // when it is set. Returns 0.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;
        // With an appearance associated and the new flags negative (dead), call its
        // ReleaseEmitterRef first; then store.
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override;

    protected:
        CFXEmitterPropertySet* EmitterProps() const
        {
            return static_cast<CFXEmitterPropertySet*>(m_PropertySet);
        }

        // Called by each per-type update with the frame dt.
        Genresult UpdateEmitter(float dt);

        // The per-type sampler: spawn one particle. ageOffset = how long ago inside this
        // frame it was emitted, posOffset3 = the emitter-motion compensation
        // (emitter-local), vel3 = the inherited velocity term.
        virtual void EmitParticle(float ageOffset, const float* posOffset3,
                                  const float* vel3) = 0;

        // The common tail of all three samplers. pos3 = the sampled position P, vel3 = the
        // sampled velocity W (both already rounded to float). Q = W * ageOffset (float);
        // position = (Q + P) + posOffset with x and y kept in double and z rounded after
        // Q + P; velocity = W + velIn; then Rotate / TransformXform by m_EmitterXform, and
        // the appearance's TestParticleSpawn and, when that is >= 0, SpawnParticle with
        // (spawn = {pos, vel}, ageOffset, m_InitLifeSpan).
        void SubmitParticle(const float* pos3, const float* vel3, const float& ageOffset,
                            const float* posOffset3, const float* velIn3);

        Vector m_PrevNodePos;        // world translation at the last emit
        float m_LastEmitTime;        // age at which emission was last settled
        float m_Pressure;            // Emitter_Pressure, this frame
        float m_InitLifeSpan;        // Emitter_InitLifeSpan, this frame
        unsigned char m_ResetEmitHistory; // set by the constructor / AssociateAppearance
        Transform m_EmitterXform;    // this node in the appearance's frame
        float m_EmitFraction;        // fractional particle carry-over
    };

    class CFXConeEmitter final : public CFXEmitterBase
    {
    public:
        CFXConeEmitter(const char* primaryIID, const char* factoryName);
        ~CFXConeEmitter() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXConeEmitterPropertySet* ConeProps() const
        {
            return static_cast<CFXConeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;
        float m_SpreadRangeRad;
        float m_MinRadius;
        float m_RadiusRange;
    };

    class CFXCubeEmitter final : public CFXEmitterBase
    {
    public:
        CFXCubeEmitter(const char* primaryIID, const char* factoryName);
        ~CFXCubeEmitter() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXCubeEmitterPropertySet* CubeProps() const
        {
            return static_cast<CFXCubeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;
        float m_SpreadRangeRad;
        float m_Width;
        float m_Height;
        float m_Depth;
    };

    class CFXSphereEmitter final : public CFXEmitterBase
    {
    public:
        CFXSphereEmitter(const char* primaryIID, const char* factoryName);
        ~CFXSphereEmitter() override;

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXSphereEmitterPropertySet* SphereProps() const
        {
            return static_cast<CFXSphereEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinRadius;
        float m_RadiusRange;
    };

} // namespace AlchemyImpl
