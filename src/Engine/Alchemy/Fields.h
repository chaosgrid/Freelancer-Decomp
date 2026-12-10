// The seven generic fields (CFXGravityField, CFXAirField, CFXRadialField, CFXTurbulenceField,
// CFXCollideField, CFLDustField, CFLBeamField): their property sets and the leaf classes. Each
// overrides IGenericFx's BeginField / ApplyFieldToVel pair and owns only its own state.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Every field's properties are ramps held by its property set, evaluated once per
    // frame in the field's UpdateNode into node floats that BeginField / ApplyFieldToVel
    // read. The sets below hold them (shared with clones); the reader fills the ramps in
    // place through the getters.

    // Property set of CFXGravityField.
    class CFXGravityFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXGravityFieldPropertySet();
        ~CFXGravityFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetGravityRamp() const { return m_GravityRamp; }

    private:
        INestedSingleRamp* m_GravityRamp; // GravityField_Gravity, default 9.8
    };

    // Property set of CFXAirField.
    class CFXAirFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXAirFieldPropertySet();
        ~CFXAirFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp; }

    private:
        INestedSingleRamp* m_ApproachRamp;  // AirField_Approach, default 1.0
        INestedSingleRamp* m_MagnitudeRamp; // AirField_Magnitude, default 1.0
    };

    // Property set of CFXRadialField.
    class CFXRadialFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXRadialFieldPropertySet();
        ~CFXRadialFieldPropertySet() override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* MagnitudeRamp; // RadialField_Magnitude, default 10
        INestedSingleRamp* ApproachRamp;  // RadialField_Approach, default 0.3
        INestedSingleRamp* RadiusRamp;    // RadialField_Radius, default 50
        INestedSingleRamp* FalloffRamp;   // RadialField_Attenuation (FX_PROP_SINGLE_RAMP_RAMP)
    };

    // Property set of CFXTurbulenceField.
    class CFXTurbulenceFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXTurbulenceFieldPropertySet();
        ~CFXTurbulenceFieldPropertySet() noexcept(false) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp; }

    private:
        INestedSingleRamp* m_ApproachRamp;  // TurbulenceField_Approach, default 1
        INestedSingleRamp* m_MagnitudeRamp; // TurbulenceField_Magnitude, default 10
    };

    // Property set of CFXCollideField.
    class CFXCollideFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXCollideFieldPropertySet();
        ~CFXCollideFieldPropertySet() noexcept(false) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetReflectRamp() const { return m_ReflectRamp; }

    private:
        INestedSingleRamp* m_ReflectRamp; // CollideField_Reflectivity, default 0.7
        INestedSingleRamp* m_WidthRamp;   // CollideField_Width, default 10
        INestedSingleRamp* m_HeightRamp;  // CollideField_Height, default 10
    };

    // Property set of CFLDustField.
    class CFXDustFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXDustFieldPropertySet();
        ~CFXDustFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetRadiusRamp() const { return m_RadiusRamp; }

    private:
        INestedSingleRamp* m_RadiusRamp; // "SphereEmitter_MaxRadius", default 60.1
    };

    // Gravity field: adds the gravity vector, turned into the appearance's space by
    // BeginField, to every particle velocity.
    class CFXGravityField final : public CGenericFXObjectBase
    {
    public:
        CFXGravityField(const char* primaryIID, const char* factoryName);
        ~CFXGravityField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_GravityPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_GravityPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXGravityFieldPropertySet* GravityProps() const
        {
            return m_GravityPropertySet;
        }

        CFXGravityFieldPropertySet* m_GravityPropertySet; // non-owning cache of the adopted set
        float m_Gravity;  // Eval(GravityField_Gravity) * dt
        float m_Cache[3]; // the down vector in the appearance's space, from BeginField
    };

    // Air field: blends every particle velocity toward a constant wind along the field's
    // +Y axis, turned into the appearance's space by BeginField.
    class CFXAirField final : public CGenericFXObjectBase
    {
    public:
        CFXAirField(const char* primaryIID, const char* factoryName);
        ~CFXAirField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_AirPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_AirPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXAirFieldPropertySet* AirProps() const
        {
            return m_AirPropertySet;
        }

        CFXAirFieldPropertySet* m_AirPropertySet; // non-owning cache of the adopted set
        float m_Approach;
        float m_Magnitude;
        float m_Blend;     // min(dt * approach * 4, 1)
        float m_Cache[3];  // the wind vector in the appearance's space, from BeginField
    };

    // Radial field: blends every particle velocity toward a pull to the field origin,
    // scaled by the magnitude and by the RadialField_Attenuation ramp over the distance
    // relative to the radius.
    class CFXRadialField final : public CGenericFXObjectBase
    {
    public:
        CFXRadialField(const char* primaryIID, const char* factoryName);
        ~CFXRadialField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_RadialPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_RadialPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXRadialFieldPropertySet* RadialProps() const
        {
            return m_RadialPropertySet;
        }

        CFXRadialFieldPropertySet* m_RadialPropertySet; // non-owning cache of the adopted set
        float m_Cache[3];
        // Values UpdateNode stores for ApplyFieldToVel: the magnitude (the original stores
        // it negated), the approach rate, the blend and 1 / radius.
        float m_Magnitude;
        float m_Approach;
        float m_Blend;
        float m_DistScale;
    };

    // Turbulence field: blends every particle velocity toward a random direction times a
    // random fraction of the magnitude. BeginField does nothing.
    class CFXTurbulenceField final : public CGenericFXObjectBase
    {
    public:
        CFXTurbulenceField(const char* primaryIID, const char* factoryName);
        ~CFXTurbulenceField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_TurbulencePropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_TurbulencePropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXTurbulenceFieldPropertySet* TurbulenceProps() const
        {
            return m_TurbulencePropertySet;
        }

        CFXTurbulenceFieldPropertySet* m_TurbulencePropertySet; // non-owning cache of the adopted set
        float m_Approach;
        float m_Blend;     // min(dt * approach * 4, 1)
        float m_Magnitude;
    };

    // Collide field: a plane through the field's local point (1, 0, 1) with the local +Y
    // axis as normal, cached in the appearance's space by BeginField. ApplyFieldToVel sweeps
    // each particle over one update with a 5-unit margin along the normal; on a crossing it
    // moves the particle to the crossing point, reflects the velocity direction scaled by
    // -speed * reflectivity, and steps back by (1 - T) * dt along the new velocity.
    class CFXCollideField final : public CGenericFXObjectBase
    {
    public:
        CFXCollideField(const char* primaryIID, const char* factoryName);
        ~CFXCollideField() override;

        // Reads the cached set pointer, which CreatePropertySet stores before the base
        // adopts the set.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_CollidePropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_CollidePropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXCollideFieldPropertySet* CollideProps() const
        {
            return m_CollidePropertySet;
        }

        CFXCollideFieldPropertySet* m_CollidePropertySet; // non-owning cache of the adopted set
        float m_Reflect;  // Eval(CollideField_Reflectivity), this frame
        float m_UpdateDt; // the dt of the last update (ApplyFieldToVel's sweep time)
        float m_Normal[3];       // unit plane normal
        float m_Corner[3];       // TransformXform(m_BeginXform, (1, 0, 1))
        float m_ScaledNormal[3]; // m_Normal * COLLIDE_NORMAL_SCALE
        Transform m_BeginXform;  // the field in the appearance's space; only BeginField reads it
    };

    // Beam field: no field behaviour. BeginField and ApplyFieldToVel are the inherited
    // no-ops, and the inherited CreatePropertySet builds the base property set.
    class CFLBeamField final : public CGenericFXObjectBase
    {
    public:
        CFLBeamField(const char* primaryIID, const char* factoryName)
            : CGenericFXObjectBase(primaryIID, factoryName)
        {
        }

        Genresult DACOM_API CloneNode(IDAComponent** out) override;
    };

    // Dust field: kills particles outside a sphere of the radius ramp's value (age set to
    // FLT_MAX); inside, the age becomes 10 * (1 - (R - z) / 2R) * fade, where fade drops
    // from 1 to 0 across the outer 20% of R^2 on the z < 0 side. Its one ramp reuses the
    // sphere emitter's property name "SphereEmitter_MaxRadius".
    class CFLDustField final : public CGenericFXObjectBase
    {
    public:
        CFLDustField(const char* primaryIID, const char* factoryName);
        ~CFLDustField() override;

        // Reads the cached set pointer, which CreatePropertySet stores before the base
        // adopts the set.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_DustPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_DustPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXDustFieldPropertySet* DustProps() const
        {
            return m_DustPropertySet;
        }

        CFXDustFieldPropertySet* m_DustPropertySet; // non-owning cache of the adopted set
        float m_Radius;          // Eval(radius ramp), this frame
        float m_RadiusSq;        // Radius^2 (float)
        Transform m_BeginXform;  // the field in the appearance's space; nothing reads it
        float m_UpdateDt;        // the dt of the last update; nothing reads it
    };

} // namespace AlchemyImpl
