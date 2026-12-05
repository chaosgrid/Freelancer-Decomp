// The three generic emitters (CFXConeEmitter, CFXCubeEmitter, CFXSphereEmitter): their property
// sets, the shared emitter base CFXEmitterBase (lifetime and particle spawning) and the
// per-shape samplers.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Retail layout: each emitter has an outer IGenericFx vtable (cone 0624d320,
// cube 0624d680, sphere 0624f2f8) whose slots are this+4 adjustor thunks into
// the embedded node object's vtable (cone 0624d2c8, cube 0624d628, sphere
// 0624f2a0; shared base node vtables 0624d3c8 / 0624d728 / 0624f3a0). The port
// folds outer and node into one CGenericFXObjectBase-derived class; offsets
// below are NODE-relative.
//
// Per frame: IAlchemy UpdateNodes (LAB_06201870 / FUN_06201810) calls outer +0x14
// (IGenericFx::UpdateNode) on every node. For an emitter that is the per-type update
// (cone LAB_0621b9d0, cube LAB_0621d360, sphere LAB_0623bcf0): evaluate the
// shape properties at (node+0x8c, Dt + Age), cache them at node+0xf4.., then
// run the shared emitter body FUN_06245bf0 (CFXEmitterBase::UpdateEmitter),
// which ticks the lifetime and spawns particles through node slot 20 (+0x50,
// the per-type sampler: cone LAB_0621ba90, cube LAB_0621d430, sphere
// LAB_0623bd60 -- EmitParticle below).
//
// Properties. Retail keeps them in the emitter's property set
// (node+0x9c / +0xf0 / +0x80, created by cone FUN_0621b7b0, cube FUN_0621d140, sphere
// FUN_0623bb80 -- node slot +0x48 -- and shared with clones by FUN_06245b30): the emitter
// part built by FUN_062455b0 (+0x4c..+0x68) and the shape part by the per-type set ctor
// (cone FUN_0621b490, cube FUN_0621cdd0, sphere inline in FUN_0623bb80; +0x6c..). Every
// value but m_InitialParticles is a ramp with a default key, evaluated by the update. The
// sets below hold them; the reader fills the ramps in place through the getters.
namespace AlchemyImpl
{
    __declspec(noinline) Genresult ForwardEmitterPad46(
        IGenericFx* appearance, const float* six, const float& ageOffset, const float& lifeSpan);
    __declspec(noinline) Genresult ForwardEmitterPad47(
        IGenericFx* appearance, const float* six, const float& ageOffset, const float& lifeSpan);

    // FUN_062455b0 (set vtable 0x0624fe18, table .data 0x06257700). Set-proper offsets:
    class CFXEmitterPropertySet : public CFXNodePropertySet
    {
    public:
        CFXEmitterPropertySet();
        ~CFXEmitterPropertySet() override;

        // The emitter set's slots: +0x0c FUN_06245ad0 / +0x10 FUN_06245b00
        // (Emitter_InitialParticles -> +0x64), +0x3c FUN_06245aa0 (Emitter_LODCurve),
        // +0x40 FUN_06245a20 (the six 0x202 ramps), +0x54 FUN_062458f0 (base rows, then
        // .data 0x06257700).
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetFrequencyRamp() const { return m_FrequencyRamp; }
        INestedSingleRamp* GetMaxParticlesRamp() const { return m_MaxParticlesRamp; }
        INestedSingleRamp* GetInitLifeSpanRamp() const { return m_InitLifeSpanRamp; }
        INestedSingleRamp* GetPressureRamp() const { return m_PressureRamp; }
        INestedSingleRamp* GetEmitCountRamp() const { return m_EmitCountRamp; }
        INestedSingleRamp* GetVelocityApproachRamp() const { return m_VelocityApproachRamp; }
        unsigned long GetInitialParticles() const { return m_InitialParticles; }
        INestedSingleRamp* GetLODCurveRamp() const { return m_LODCurveRamp; }

    private:
        INestedSingleRamp* m_FrequencyRamp;       // +0x4c Emitter_Frequency 0x023C350C, 100
        INestedSingleRamp* m_MaxParticlesRamp;     // +0x50 Emitter_MaxParticles 0xF5042852, 10000
        INestedSingleRamp* m_InitLifeSpanRamp;     // +0x54 Emitter_InitLifeSpan 0x0A635880, 2
        INestedSingleRamp* m_PressureRamp;         // +0x58 Emitter_Pressure 0x0AB180C5, 10
        INestedSingleRamp* m_EmitCountRamp;        // +0x5c Emitter_EmitCount 0xE7221F95, 0
        INestedSingleRamp* m_VelocityApproachRamp; // +0x60 Emitter_VelocityApproach 0x0681233E, 0
        unsigned long m_InitialParticles;          // +0x64 Emitter_InitialParticles 0x0F9A9D52, 0
        INestedSingleRamp* m_LODCurveRamp;         // +0x68 Emitter_LODCurve 0xFE077E05 (0x200), 1
    };

    // FUN_0621b490 (cone set, 0x84 bytes with the outer).
    class CFXConeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXConeEmitterPropertySet();
        ~CFXConeEmitterPropertySet() override;

        // +0x40 LAB_0621c030 (the four shape ramps, else FUN_06245a20); +0x54 LAB_0621c0e0
        // (FUN_062458f0, then .data 0x06255e28).
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetMinRadiusRamp() const { return m_MinRadiusRamp; }
        INestedSingleRamp* GetMaxRadiusRamp() const { return m_MaxRadiusRamp; }
        INestedSingleRamp* GetMinSpreadRamp() const { return m_MinSpreadRamp; }
        INestedSingleRamp* GetMaxSpreadRamp() const { return m_MaxSpreadRamp; }

    private:
        INestedSingleRamp* m_MinRadiusRamp; // +0x6c ConeEmitter_MinRadius 0x1C73D16B, 0
        INestedSingleRamp* m_MaxRadiusRamp; // +0x70 ConeEmitter_MaxRadius 0xF636F07F, 1
        INestedSingleRamp* m_MinSpreadRamp; // +0x74 ConeEmitter_MinSpread 0x100E7F55, 0 (deg)
        INestedSingleRamp* m_MaxSpreadRamp; // +0x78 ConeEmitter_MaxSpread 0xFA4B5E41, 0 (deg)
    };

    // FUN_0621cdd0 (cube set, 0x88 bytes with the outer).
    class CFXCubeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXCubeEmitterPropertySet();
        ~CFXCubeEmitterPropertySet() override;

        // +0x40 LAB_0621d080 (the five shape ramps, else FUN_06245a20); +0x54 LAB_0621d8c0
        // (FUN_062458f0, then .data 0x06255f30).
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetWidthRamp() const { return m_WidthRamp; }
        INestedSingleRamp* GetHeightRamp() const { return m_HeightRamp; }
        INestedSingleRamp* GetDepthRamp() const { return m_DepthRamp; }
        INestedSingleRamp* GetMinSpreadRamp() const { return m_MinSpreadRamp; }
        INestedSingleRamp* GetMaxSpreadRamp() const { return m_MaxSpreadRamp; }

    private:
        INestedSingleRamp* m_WidthRamp;     // +0x6c CubeEmitter_Width 0xFD22A11C, 5
        INestedSingleRamp* m_HeightRamp;    // +0x70 CubeEmitter_Height 0xEFB0F8CF, 5
        INestedSingleRamp* m_DepthRamp;     // +0x74 CubeEmitter_Depth 0x14B74EB2, 5
        INestedSingleRamp* m_MinSpreadRamp; // +0x78 CubeEmitter_MinSpread 0xE282006B, 0 (deg)
        INestedSingleRamp* m_MaxSpreadRamp; // +0x7c CubeEmitter_MaxSpread 0x08C7217F, 15 (deg)
    };

    // The sphere set, built inline by FUN_0623bb80 (0x7c bytes with the outer).
    class CFXSphereEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXSphereEmitterPropertySet();
        ~CFXSphereEmitterPropertySet() override;

        // +0x40 LAB_0623c210 (the two shape ramps, else FUN_06245a20); +0x54 LAB_0623c290
        // (FUN_062458f0, then .data 0x06256c4c).
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetMinRadiusRamp() const { return m_MinRadiusRamp; }
        INestedSingleRamp* GetMaxRadiusRamp() const { return m_MaxRadiusRamp; }

    private:
        INestedSingleRamp* m_MinRadiusRamp; // +0x6c SphereEmitter_MinRadius 0xF231FF60, 0
        INestedSingleRamp* m_MaxRadiusRamp; // +0x70 SphereEmitter_MaxRadius 0x1874DE74, 1
    };

    class CFXEmitterBase : public CGenericFXObjectBase
    {
    public:
        // FUN_0621b890 (cone; cube / sphere ctors identical): node+0x98..+0xb4 = 0,
        // +0xb8 = 1, +0xbc = identity, +0xec = 0, byte +0x95 = 1, +0xf0.. = 0.
        CFXEmitterBase(const char* primaryIID, const char* factoryName);
        ~CFXEmitterBase() override;

        // FUN_06245b50: swap the associated appearance (Release old, AddRef new),
        // always set +0xb8 = 1, then the (possibly unchanged) appearance's outer
        // +0xC4 (AddEmitterRef) when non-null. Returns 0.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;
        // FUN_06245bb0: with an appearance associated and the new flags negative
        // (dead), call its outer +0xC8 (ReleaseEmitterRef) first; then store.
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override;

    protected:
        CFXEmitterPropertySet* EmitterProps() const
        {
            return static_cast<CFXEmitterPropertySet*>(m_PropertySet);
        }

        // FUN_06245bf0 (called by each per-type update with the frame Dt).
        Genresult UpdateEmitter(float dt);

        // Node slot 20 (+0x50), thiscall RET 0xC: spawn one particle.
        // AgeOffset = how long ago inside this frame it was emitted, PosOffset3 =
        // the emitter-motion compensation (emitter-local), Vel3 = the inherited
        // velocity term.
        virtual void EmitParticle(float ageOffset, const float* posOffset3,
                                  const float* vel3) = 0;

        // The common tail of all three samplers (cone 0621bb88..0621bca4 and its
        // cube / sphere twins). Pos3 = the sampled position P, Vel3 = the sampled
        // velocity W (both already FSTP float). Q = W * AgeOffset (float); position =
        // (Q + P) + PosOffset with x and y kept in the FPU and z rounded after Q + P;
        // velocity = W + VelIn; then Rotate / TransformXform by +0xbc and the
        // appearance's outer +0xB8 (TestParticleSpawn) and, when that is >= 0, +0xBC (SpawnParticle) with
        // (Six = {Pos, Vel}, AgeOffset, InitLifeSpan).
        void SubmitParticle(const float* pos3, const float* vel3, const float& ageOffset,
                            const float* posOffset3, const float* velIn3);

        Vector m_PrevNodePos;        // +0xa0: world translation at the last emit
        float m_LastEmitTime;        // +0xac: Age at which emission was last settled
        float m_Pressure;            // +0xb0: Emitter_Pressure, this frame
        float m_InitLifeSpan;        // +0xb4: Emitter_InitLifeSpan, this frame
        unsigned char m_ResetEmitHistory; // +0xb8: set by ctor / AssociateAppearance
        Transform m_EmitterXform;    // +0xbc: this node in the appearance's frame (slot 7)
        float m_EmitFraction;        // +0xec: fractional particle carry-over
    };

    class CFXConeEmitter final : public CFXEmitterBase
    {
    public:
        CFXConeEmitter(const char* primaryIID, const char* factoryName);
        ~CFXConeEmitter() override;

        // LAB_0621b9d0 (outer thunk LAB_0621c140).
        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_0621b890 (outer thunk 0621c190).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // FUN_0621b7b0 (node slot +0x48).
        void CreatePropertySet() override;
        // LAB_0621ba90.
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXConeEmitterPropertySet* ConeProps() const
        {
            return static_cast<CFXConeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;   // +0xf4
        float m_SpreadRangeRad; // +0xf8
        float m_MinRadius;      // +0xfc
        float m_RadiusRange;    // +0x100
    };

    class CFXCubeEmitter final : public CFXEmitterBase
    {
    public:
        CFXCubeEmitter(const char* primaryIID, const char* factoryName);
        ~CFXCubeEmitter() override;

        // LAB_0621d360.
        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_0621d220 (outer thunk 0621d970).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // FUN_0621d140 (node slot +0x48).
        void CreatePropertySet() override;
        // LAB_0621d430.
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXCubeEmitterPropertySet* CubeProps() const
        {
            return static_cast<CFXCubeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;   // +0xf4
        float m_SpreadRangeRad; // +0xf8
        float m_Width;          // +0xfc
        float m_Height;         // +0x100
        float m_Depth;          // +0x104
    };

    class CFXSphereEmitter final : public CFXEmitterBase
    {
    public:
        CFXSphereEmitter(const char* primaryIID, const char* factoryName);
        ~CFXSphereEmitter() override;

        // LAB_0623bcf0 (outer slot 5 LAB_0623c2f0 is an inlined copy of it).
        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_0623ba50 (outer thunk 0623c390).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // FUN_0623bb80 (node slot +0x48).
        void CreatePropertySet() override;
        // LAB_0623bd60.
        void EmitParticle(float ageOffset, const float* posOffset3, const float* vel3) override;

    private:
        CFXSphereEmitterPropertySet* SphereProps() const
        {
            return static_cast<CFXSphereEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinRadius;   // +0xf4
        float m_RadiusRange; // +0xf8
    };

} // namespace AlchemyImpl
