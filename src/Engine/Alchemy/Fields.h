// The seven generic fields (CFXGravityField, CFXAirField, CFXRadialField, CFXTurbulenceField,
// CFXCollideField, CFLDustField, CFLBeamField): their property sets and the leaf classes. Each
// overrides IGenericFx's BeginField / ApplyFieldToVel pair and owns only its own state.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Every field's properties are ramps held by its property
    // set (tables: gravity .data 0x06256240, air 0x06255af4, radial 0x062569c8,
    // turbulence 0x06256ccc, collide 0x06255d78, dust 0x06255aa8), evaluated once per
    // frame in the field's own node update (outer +0x14, the port's UpdateNode) into node floats
    // that Begin/Apply read. The sets below hold them (shared with clones); the reader
    // fills the ramps in place through the getters.

    // Gravity set (create FUN_06223340, 0x58 bytes with the outer).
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
        INestedSingleRamp* m_GravityRamp; // +0x4c GravityField_Gravity 0xE02B8BD4, 9.8
    };

    // Air set (create FUN_06214010, 0x5c bytes).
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
        INestedSingleRamp* m_ApproachRamp;  // +0x4c AirField_Approach 0x10423CEB, 1.0
        INestedSingleRamp* m_MagnitudeRamp; // +0x50 AirField_Magnitude 0xE5E3524C, 1.0
    };

    // Radial set (inner ctor FUN_06235f50, create FUN_06236280, 0x64 bytes).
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
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp; }
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp; }
        INestedSingleRamp* GetRadiusRamp() const { return m_RadiusRamp; }
        INestedSingleRamp* GetFalloffRamp() const { return m_FalloffRamp; }

    private:
        INestedSingleRamp* m_MagnitudeRamp; // +0x4c RadialField_Magnitude 0x0064B3B9, 10
        INestedSingleRamp* m_ApproachRamp;  // +0x50 RadialField_Approach 0xF3CF5EA5, 0.3
        INestedSingleRamp* m_RadiusRamp;    // +0x54 RadialField_Radius 0xFF28F620, 50
        INestedSingleRamp* m_FalloffRamp;   // +0x58 RadialField_Attenuation 0x1A433168 (0x200)
    };

    // Turbulence set (create FUN_0623d4b0, 0x5c bytes).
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
        INestedSingleRamp* m_ApproachRamp;  // +0x4c TurbulenceField_Approach 0x1B970B9A, 1
        INestedSingleRamp* m_MagnitudeRamp; // +0x50 TurbulenceField_Magnitude 0x1CEAC6D1, 10
    };

    // Collide set (inner ctor FUN_06219a30, create FUN_06219d30, 0x60 bytes).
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
        INestedSingleRamp* m_ReflectRamp; // +0x4c CollideField_Reflectivity 0xF2468210, 0.7
        INestedSingleRamp* m_WidthRamp;   // +0x50 CollideField_Width 0x138BDB51, 10
        INestedSingleRamp* m_HeightRamp;  // +0x54 CollideField_Height 0x11336C98, 10
    };

    // Dust field set (inner ctor FUN_06212810, create FUN_06212960, 0x58 bytes).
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
        INestedSingleRamp* m_RadiusRamp; // +0x4c "SphereEmitter_MaxRadius" 0x1874DE74, 60.1
    };

    // retail update LAB_06223dd0 (outer +0x14; dead-table twin LAB_062235c0), Begin
    // LAB_062241a0, Apply LAB_06224160 (vel += cache).
    class CFXGravityField final : public CGenericFXObjectBase
    {
    public:
        CFXGravityField(const char* primaryIID, const char* factoryName);
        ~CFXGravityField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_GravityPropertySet->GetNodeClassName().m_Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_062234e0 (outer thunk 06223e50).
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

        CFXGravityFieldPropertySet* m_GravityPropertySet; // inner +0x9c, non-owning cache
        float m_Gravity;  // node+0xa0: Eval(GravityField_Gravity) * Dt
        float m_Cache[3]; // node+0xa4..+0xac
    };

    // retail update LAB_062147b0 (outer +0x14; dead-table twin LAB_062142c0), Begin
    // LAB_06214bf0, Apply LAB_06214b80 (lerp toward cache).
    class CFXAirField final : public CGenericFXObjectBase
    {
    public:
        CFXAirField(const char* primaryIID, const char* factoryName);
        ~CFXAirField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_AirPropertySet->GetNodeClassName().m_Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_062141c0 (outer thunk 06214870).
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

        CFXAirFieldPropertySet* m_AirPropertySet; // inner +0x9c, non-owning cache
        float m_Approach;  // node+0xa0
        float m_Magnitude; // node+0xa4
        float m_Blend;     // node+0xa8: min(Dt * Approach * 4, 1)
        float m_Cache[3];  // node+0xac..+0xb4
    };

    // retail Begin LAB_06236450 (cache = world origin) / Apply LAB_06236d90 (pull toward
    // the cache, attenuated, falloff-ramped). Begin is reached only through the secondary
    // interface at object+4 (adjustor thunk LAB_06236a30 in the primary vtable), Apply
    // directly at object+0, so Begin's this+0xNN offsets are object+0xNN+4: Begin stores
    // -Magnitude at object+0xa8, the blend min(Dt * Approach * 4, 1) at +0xac and
    // 1 / Radius at +0xb0, all read by Apply; object+0xa0 is the set pointer
    // (FUN_06236280).
    // The four ramps FUN_06235f50 builds (property table .data 0x062569c8; getters
    // LAB_06236200 / LAB_06236250), descriptor-inner offsets:
    //   +0x4c RadialField_Magnitude   0x0064B3B9 kind 0x202, default 10.0
    //   +0x50 RadialField_Approach    0xF3CF5EA5 kind 0x202, default 0.3
    //   +0x54 RadialField_Radius      0xFF28F620 kind 0x202, default 50.0
    //   +0x58 RadialField_Attenuation 0x1A433168 kind 0x200, keys (0, 1.0) (1.0, 0.001)
    // Apply's falloff is the Attenuation ramp.
    class CFXRadialField final : public CGenericFXObjectBase
    {
    public:
        CFXRadialField(const char* primaryIID, const char* factoryName);
        ~CFXRadialField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_RadialPropertySet->GetNodeClassName().m_Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_06236360 (outer thunk 06236a80).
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

        CFXRadialFieldPropertySet* m_RadialPropertySet; // inner +0x9c, non-owning cache
        float m_Cache[3];
        // Begin-time values Apply consumes (retail node+0xa0..+0xac): Approach, the
        // magnitude (retail stores it negated), the blend and 1 / Radius.
        float m_Magnitude;
        float m_Approach;
        float m_Blend;
        float m_DistScale;
    };

    // retail update LAB_0623dfa0 (outer +0x14; dead-table twin LAB_0623d710), Begin
    // LAB_0623e4a0 (XOR EAX,EAX; RET 8), Apply LAB_0623e370 (random unit direction *
    // random * magnitude, lerp).
    class CFXTurbulenceField final : public CGenericFXObjectBase
    {
    public:
        CFXTurbulenceField(const char* primaryIID, const char* factoryName);
        ~CFXTurbulenceField() override;

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_TurbulencePropertySet->GetNodeClassName().m_Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_0623d640 (outer thunk 0623e060).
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

        CFXTurbulenceFieldPropertySet* m_TurbulencePropertySet; // inner +0x9c, non-owning cache
        float m_Approach;  // node+0xa0
        float m_Blend;     // node+0xa4: min(Dt * Approach * 4, 1)
        float m_Magnitude; // node+0xa8
    };

    // retail update LAB_0621a780 (outer +0x14), Begin LAB_0621ab20, Apply LAB_0621a0e0
    // (reached through the ECX-less thunk LAB_0621ab10, arg1 += 4, so it runs in the node
    // frame). Begin caches, in the node: +0xa8 the unit normal (the field's local +Y
    // rotated into the appearance's space and normalised), +0xb4 the local point
    // (1, 0, 1) transformed, +0xc0 the normal * 5, and +0xcc the slot-7 transform
    // itself. Apply is a one-frame sweep: signed distances against the +0xb4 point,
    // a 5-unit margin along the normal, the crossing fraction T, reflection of the
    // velocity direction scaled by -Speed * Reflectivity, and a final position step back
    // by (1 - T) * Dt along the new velocity. See the method bodies for the term-by-term
    // trace; retail never transforms the field origin here.
    class CFXCollideField final : public CGenericFXObjectBase
    {
    public:
        CFXCollideField(const char* primaryIID, const char* factoryName);
        ~CFXCollideField() override;

        // 0621a7e0 reads the published set view, which can precede its owning swap.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_CollidePropertySet->GetNodeClassName().m_Buffer;
        }

        // Retail update LAB_0621a780 (outer +0x14): TickLifetime, node+0xa0 =
        // Eval(CollideField_Reflectivity), node+0xa4 = Dt.
        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_06219e10 (outer thunk 0621a800).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;
        // Getter LAB_06219cb0: each ramp answers to its table hash and an alias
        // (0xE462B789 / 0x061AAF28 / 0x16FF3474).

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

        CFXCollideFieldPropertySet* m_CollidePropertySet; // inner +0x9c, non-owning cache
        float m_Reflect;  // node+0xa0: Eval(CollideField_Reflectivity), this frame
        float m_UpdateDt; // node+0xa4: the Dt of the last update (Apply's sweep time)
        float m_Normal[3];       // node+0xa8: unit plane normal
        float m_Corner[3];       // node+0xb4: TransformXform(slot 7, (1, 0, 1))
        float m_ScaledNormal[3]; // node+0xc0: Normal_ * 5.0f (DAT_0624d160)
        Transform m_BeginXform;  // node+0xcc: slot 7 output (no reader besides Begin)
    };

    // retail LAB_0620ed20 (Begin) / LAB_0620ed30 (Apply) are no-ops returning 0, as the
    // inherited ones are.
    // Its property set is the base set (create FUN_06244fb0: FUN_0623f7b0 under the field
    // vtables 0x0624fda8 / 0x0624fcf0, bodies identical to the base's), which the
    // inherited CreatePropertySet builds.
    class CFLBeamField final : public CGenericFXObjectBase
    {
    public:
        CFLBeamField(const char* primaryIID, const char* factoryName)
            : CGenericFXObjectBase(primaryIID, factoryName)
        {
        }

        // FUN_0620e510 (outer thunk 0620ea10).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
    };

    // CFLDustField. Its descriptor (inner ctor FUN_06212810, create-descriptor
    // FUN_06212960 -- node slot +0x48, which FUN_0623fde0 calls on every factory create,
    // so node+0x9c is always set) holds ONE kind-0x202 ramp at inner +0x4c, keyed
    // FxAnimatedSingle 60.1 (0x42706666). Its property table (.data 0x06255aa8) names it
    // "SphereEmitter_MaxRadius", hash 0x1874DE74, min 60.1 -- the dust field reuses the
    // sphere emitter's property name; the getter is LAB_06212930.
    //   update LAB_06212c20 (outer +0x14): node+0xd8 = Dt, TickLifetime, R = Eval ->
    //     node+0xa0 (float), R*R -> node+0xa4 (float).
    //   Begin LAB_06212c70: slot 7 with the appearance into node+0xa8 (nothing else).
    //   Apply LAB_06212c90: the particle position in the field's frame (math +0x3c
    //     InverseTransform by node+0x4c); outside R^2 the particle's age is set to
    //     FLT_MAX (killed); inside, the age becomes 10 * (1 - (R - z) / 2R) * fade, where
    //     fade drops from 1 to 0 across the outer 20% of R^2 on the z < 0 side.
    class CFLDustField final : public CGenericFXObjectBase
    {
    public:
        CFLDustField(const char* primaryIID, const char* factoryName);
        ~CFLDustField() override;

        // 062137d0 reads the view published before the owning set swap.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_DustPropertySet->GetNodeClassName().m_Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        // FUN_06212b00 (outer thunk 062137f0).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(float* posVel6, float* age) override;
        // LAB_06212930 (RET 0xc): 0x1874DE74 -> set +0x4c, AddRef'd; else -8.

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

        CFXDustFieldPropertySet* m_DustPropertySet; // inner +0x9c, non-owning cache
        float m_Radius;          // node+0xa0: Eval(radius ramp), this frame
        float m_RadiusSq;        // node+0xa4: Radius^2 (float)
        Transform m_BeginXform;  // node+0xa8: slot 7 output (no reader besides Begin)
        float m_UpdateDt;        // node+0xd8: the Dt of the last update
    };

} // namespace AlchemyImpl
