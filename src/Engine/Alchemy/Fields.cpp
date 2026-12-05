// The field leaves: typed property sets and the behaviour of each field on particle velocity.
// Declared in Fields.h.
//
// Retail: alchemy.dll.

#include "Fields.h"

#include "Shared.h"
#include "MathKernels.h"
#include "Ramp.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Types and helpers local to this file.
    namespace
    {
        // Field descriptor ramp defaults, from the descriptor builders and named by each
        // field's inner ramp getter:
        //   gravity 0x06223408: inner +0x4c = 9.8 (0x411ccccd), GravityField_Gravity
        //     0xE02B8BD4 (getter LAB_06223310);
        //   air 0x062140c2 / 0x062140f6: +0x4c = 1.0 AirField_Approach 0x10423CEB,
        //     +0x50 = 1.0 AirField_Magnitude 0xE5E3524C (getter LAB_06213fd0).
        constexpr float DEFAULT_GRAVITY = 9.8f;
        constexpr float DEFAULT_AIR_APPROACH = 1.0f;
        constexpr float DEFAULT_AIR_MAGNITUDE = 1.0f;
        // Radial FUN_06235f50 (three FxAnimatedSingleRamps, FUN_06206ce0 + FUN_06209ad0),
        // named by the property table .data 0x062569c8: +0x4c RadialField_Magnitude 10.0,
        // +0x50 RadialField_Approach 0.3, +0x54 RadialField_Radius 50.0.
        constexpr float DEFAULT_RADIAL_MAGNITUDE = 10.0f;
        constexpr float DEFAULT_RADIAL_APPROACH = 0.3f;
        constexpr float DEFAULT_RADIAL_RADIUS = 50.0f;
        // Turbulence 0x0623d547: +0x4c TurbulenceField_Approach 1.0 (0x1B970B9A), +0x50
        // TurbulenceField_Magnitude 10.0 (0x1CEAC6D1) (getter LAB_0623d470, property table
        // .data 0x06256ccc).
        constexpr float DEFAULT_TURBULENCE_APPROACH = 1.0f;
        constexpr float DEFAULT_TURBULENCE_MAGNITUDE = 10.0f;
        // Collide FUN_06219a30: reflect 0x3f333333 = 0.7f (.text:06219aec); +0x50
        // CollideField_Width and +0x54 CollideField_Height 10.0 (0x06219b92, 0x06219c38).
        constexpr float DEFAULT_COLLIDE_REFLECT = 0.7f;
        constexpr float DEFAULT_COLLIDE_WIDTH = 10.0f;
        constexpr float DEFAULT_COLLIDE_HEIGHT = 10.0f;

        // DAT_0624d160 (0x40A00000 = 5.0f): CFXCollideField::BeginField's scale of the
        // unit plane normal into m_ScaledNormal.
        const float COLLIDE_NORMAL_SCALE = 5.0f;

        // DAT_0624d168 (double 0.001): CFXCollideField::ApplyFieldToVel's post-impact
        // speed gate -- below it only the impact position is written, the velocity is
        // not reflected.
        const double COLLIDE_SPEED_EPSILON = 0.001;

        // DAT_062579d4 (.data, 0 at load): read once, by the dust field's Apply
        // (0x06212d80); no instruction in the image writes it.
        unsigned char g_DustAgeMinusUpdateDt = 0;

        // Field property-name hashes (the names of the rows below).
        const unsigned long GRAVITY_FIELD_GRAVITY_HASH = 0xE02B8BD4;
        const unsigned long AIR_FIELD_MAGNITUDE_HASH = 0xE5E3524C;
        const unsigned long AIR_FIELD_APPROACH_HASH = 0x10423CEB;
        const unsigned long RADIAL_FIELD_RADIUS_HASH = 0xFF28F620;
        const unsigned long RADIAL_FIELD_ATTENUATION_HASH = 0x1A433168;
        const unsigned long RADIAL_FIELD_MAGNITUDE_HASH = 0x0064B3B9;
        const unsigned long RADIAL_FIELD_APPROACH_HASH = 0xF3CF5EA5;
        const unsigned long TURBULENCE_FIELD_MAGNITUDE_HASH = 0x1CEAC6D1;
        const unsigned long TURBULENCE_FIELD_APPROACH_HASH = 0x1B970B9A;
        const unsigned long COLLIDE_FIELD_REFLECTIVITY_HASH = 0xF2468210;
        const unsigned long COLLIDE_FIELD_WIDTH_HASH = 0x138BDB51;
        const unsigned long COLLIDE_FIELD_HEIGHT_HASH = 0x11336C98;
        const unsigned long SPHERE_EMITTER_MAX_RADIUS_HASH = 0x1874DE74;

        // The field sets' property tables (.data 0x06256240 gravity, 0x06255af4 air,
        // 0x062569c8 radial, 0x06256ccc turbulence, 0x06255d78 collide, 0x06255aa8 dust),
        // each enumerated after the base rows.
        const NodePropertyRow g_GravityPropertyRows[] = {
            {"GravityField_Gravity", GRAVITY_FIELD_GRAVITY_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_AirPropertyRows[] = {
            {"AirField_Magnitude", AIR_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"AirField_Approach", AIR_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 2.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_RadialPropertyRows[] = {
            {"RadialField_Radius", RADIAL_FIELD_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RadialField_Attenuation", RADIAL_FIELD_ATTENUATION_HASH, FX_PROP_SINGLE_RAMP_RAMP, -1.0f, 1.0f},
            {"RadialField_Magnitude", RADIAL_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"RadialField_Approach", RADIAL_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 10.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_TurbulencePropertyRows[] = {
            {"TurbulenceField_Magnitude", TURBULENCE_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"TurbulenceField_Approach", TURBULENCE_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 2.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_CollidePropertyRows[] = {
            {"CollideField_Reflectivity", COLLIDE_FIELD_REFLECTIVITY_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"CollideField_Width", COLLIDE_FIELD_WIDTH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CollideField_Height", COLLIDE_FIELD_HEIGHT_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_DustFieldPropertyRows[] = {
            {"SphereEmitter_MaxRadius", SPHERE_EMITTER_MAX_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 60.1f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // A ramp getter's hit: *Out = the ramp, AddRef, 0.
        Genresult HandOutFieldRamp(INestedSingleRamp* ramp, INestedSingleRamp** out)
        {
            *out = ramp;
            ramp->AddRef();
            return GR_OK;
        }

        // Collide's owned members unwind in reverse construction order (0625146c),
        // and its destructor advances the EH state before each Release (06251564).
        struct CollideRampCleanup
        {
            INestedSingleRamp** m_Slots[4];
            unsigned long m_Remaining;

            ~CollideRampCleanup() noexcept(false) { ReleaseRemaining(); }

            void ReleaseRemaining()
            {
                while (m_Remaining != 0)
                {
                    --m_Remaining;
                    ReleaseDescriptorSlot(*m_Slots[m_Remaining]);
                }
            }
        };
    } // namespace

    // ---- Field property sets ------------------------------------------------

    // Gravity create FUN_06223340: +0x4c a one-key FxAnimatedSingleRamp of 9.8 (0x411ccccd).
    CFXGravityFieldPropertySet::CFXGravityFieldPropertySet() : m_GravityRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_GravityRamp, nullptr, nullptr, nullptr}, 1};
        MakeAnimatedSingleRamp(DEFAULT_GRAVITY, &m_GravityRamp);
        cleanup.m_Remaining = 0;
    }

    CFXGravityFieldPropertySet::~CFXGravityFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_GravityRamp);
    }

    // Air create FUN_06214010: +0x4c and +0x50 one-key FxAnimatedSingleRamps.
    CFXAirFieldPropertySet::CFXAirFieldPropertySet() : m_ApproachRamp(nullptr), m_MagnitudeRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr, nullptr}, 2};
        MakeAnimatedSingleRamp(DEFAULT_AIR_APPROACH, &m_ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_AIR_MAGNITUDE, &m_MagnitudeRamp);
        cleanup.m_Remaining = 0;
    }

    CFXAirFieldPropertySet::~CFXAirFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_ApproachRamp);
        ReleaseDescriptorSlot(m_MagnitudeRamp);
    }

    // FUN_06235f50: +0x4c / +0x50 / +0x54 one-key FxAnimatedSingleRamps; +0x58 an
    // FxRampSingleRamp whose child ramp runs 1.0 -> 0.001 in mode 3 (ease-out).
    CFXRadialFieldPropertySet::CFXRadialFieldPropertySet()
        : m_MagnitudeRamp(nullptr), m_ApproachRamp(nullptr), m_RadiusRamp(nullptr), m_FalloffRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_MagnitudeRamp, &m_ApproachRamp, &m_RadiusRamp, &m_FalloffRamp}, 4};
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_MAGNITUDE, &m_MagnitudeRamp);
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_APPROACH, &m_ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_RADIUS, &m_RadiusRamp);
        struct ChildReference
        {
            IDAComponent* child;
            ~ChildReference() noexcept(false)
            {
                if (child != nullptr)
                    child->Release();
            }
        };
        {
            CRampSingleRamp* const ramp = new CRampSingleRamp();
            ChildReference childReference = {nullptr};
            IRampSingle* child = nullptr;
            MakeRampSingle(1.0f, &child);
            childReference.child = child;
            ramp->AddKey(0.0f, child);
            m_FalloffRamp = ramp;
        }
        {
            ChildReference childReference = {nullptr};
            m_FalloffRamp->GetKeyValue(0, &childReference.child);
            IRampSingle* const child = static_cast<IRampSingle*>(childReference.child);
            const float endValue = 0.001f;
            child->AddKey(1.0f, &endValue);
            child->SetMode(3);
        }
        cleanup.m_Remaining = 0;
    }

    // FUN_062373c0.
    CFXRadialFieldPropertySet::~CFXRadialFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_MagnitudeRamp);
        ReleaseDescriptorSlot(m_ApproachRamp);
        ReleaseDescriptorSlot(m_RadiusRamp);
        ReleaseDescriptorSlot(m_FalloffRamp);
    }

    // Turbulence create FUN_0623d4b0: +0x4c and +0x50 one-key FxAnimatedSingleRamps.
    CFXTurbulenceFieldPropertySet::CFXTurbulenceFieldPropertySet()
        : m_ApproachRamp(nullptr), m_MagnitudeRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr}, 2};
        MakeAnimatedSingleRamp(DEFAULT_TURBULENCE_APPROACH, &m_ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_TURBULENCE_MAGNITUDE, &m_MagnitudeRamp);
        cleanup.m_Remaining = 0;
    }

    CFXTurbulenceFieldPropertySet::~CFXTurbulenceFieldPropertySet() noexcept(false)
    {
        CollideRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr}, 2};
        cleanup.ReleaseRemaining();
    }

    // FUN_06219a30: +0x4c / +0x50 / +0x54 one-key FxAnimatedSingleRamps.
    CFXCollideFieldPropertySet::CFXCollideFieldPropertySet()
        : m_ReflectRamp(nullptr), m_WidthRamp(nullptr), m_HeightRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_ReflectRamp, &m_WidthRamp, &m_HeightRamp}, 3};
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_REFLECT, &m_ReflectRamp);
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_WIDTH, &m_WidthRamp);
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_HEIGHT, &m_HeightRamp);
        cleanup.m_Remaining = 0;
    }

    CFXCollideFieldPropertySet::~CFXCollideFieldPropertySet() noexcept(false)
    {
        CollideRampCleanup cleanup = {{&m_ReflectRamp, &m_WidthRamp, &m_HeightRamp}, 3};
        cleanup.ReleaseRemaining();
    }

    // FUN_06212810: +0x4c a one-key FxAnimatedSingleRamp of 60.1 (0x42706666).
    CFXDustFieldPropertySet::CFXDustFieldPropertySet() : m_RadiusRamp(nullptr)
    {
        CollideRampCleanup cleanup = {{&m_RadiusRamp, nullptr, nullptr}, 1};
        MakeAnimatedSingleRamp(60.1f, &m_RadiusRamp);
        cleanup.m_Remaining = 0;
    }

    CFXDustFieldPropertySet::~CFXDustFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_RadiusRamp);
    }

    // ---- CFXGravityField -------------------------------------------------

    CFXGravityField::CFXGravityField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_GravityPropertySet(nullptr), m_Gravity(0.0f)
    {
        m_Cache[0] = 0.0f;
        m_Cache[1] = 0.0f;
        m_Cache[2] = 0.0f;
    }

    CFXGravityField::~CFXGravityField()
    {
    }

    // FUN_06223340 (node slot +0x48).
    void CFXGravityField::CreatePropertySet()
    {
        CFXGravityFieldPropertySet* const set = new CFXGravityFieldPropertySet();
        m_GravityPropertySet = set;
        AdoptPropertySet(set);
    }

    // FUN_062234e0: the gravity constructor inline, FUN_06244f90 (FUN_0623fc30 and the
    // +0x98 set cache), then the +0x9c set cache. The borrowed cache is copied after base
    // initialization.
    Genresult DACOM_API CFXGravityField::CloneNode(IDAComponent** out)
    {
        CFXGravityField* const node = new CFXGravityField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_GravityPropertySet = m_GravityPropertySet;
        *out = node;
        return GR_OK;
    }

    // Set getter LAB_06223310.
    Genresult DACOM_API CFXGravityFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash != GRAVITY_FIELD_GRAVITY_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(m_GravityRamp, out);
    }

    // LAB_06223d70: the base rows, then .data 0x06256240.
    int DACOM_API CFXGravityFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                             void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_GravityPropertyRows, callback, context);
    }

    // LAB_06223dd0 (outer +0x14): node+0xa0 = Gravity * Dt.
    Genresult DACOM_API CFXGravityField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        m_Gravity = (float)(
            GravityProps()->m_GravityRamp->Eval(m_AppearanceOuterTime, m_Age) * dt);
        return GR_OK;
    }

    void DACOM_API CFXGravityField::BeginField(IDAComponent* appearance)
    {
        // LAB_062241a0: the down vector in the appearance's space, cached at node+0xa4.
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        const Vector source = { 0.0f, -m_Gravity, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector result;
        math->Rotate(result, xform, source);
        std::memcpy(m_Cache, &result, sizeof(result));
    }

    // LAB_06224160.
    void DACOM_API CFXGravityField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        vel[0] += m_Cache[0];
        vel[1] += m_Cache[1];
        vel[2] += m_Cache[2];
    }

    // ---- CFXAirField -------------------------------------------------------

    CFXAirField::CFXAirField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_AirPropertySet(nullptr),
          m_Approach(0.0f), m_Magnitude(0.0f),
          m_Blend(0.0f)
    {
        m_Cache[0] = 0.0f;
        m_Cache[1] = 0.0f;
        m_Cache[2] = 0.0f;
    }

    CFXAirField::~CFXAirField()
    {
    }

    // FUN_06214010 (node slot +0x48).
    void CFXAirField::CreatePropertySet()
    {
        CFXAirFieldPropertySet* const set = new CFXAirFieldPropertySet();
        m_AirPropertySet = set;
        AdoptPropertySet(set);
    }

    // FUN_062141c0: as gravity's, plus -- the only clone that copies node state -- the
    // Begin-time Cache_ (+0xac..+0xb4).
    Genresult DACOM_API CFXAirField::CloneNode(IDAComponent** out)
    {
        CFXAirField* const node = new CFXAirField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_AirPropertySet = m_AirPropertySet;
        std::memcpy(node->m_Cache, m_Cache, sizeof(m_Cache));
        *out = node;
        return GR_OK;
    }

    // Set getter LAB_06213fd0: 0x10423CEB AirField_Approach, 0xE5E3524C AirField_Magnitude.
    Genresult DACOM_API CFXAirFieldPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                          INestedSingleRamp** out)
    {
        if (hash == AIR_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(m_ApproachRamp, out);
        if (hash == AIR_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(m_MagnitudeRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // LAB_06214750: the base rows, then .data 0x06255af4.
    int DACOM_API CFXAirFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                         void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_AirPropertyRows, callback, context);
    }

    // LAB_062147b0 (outer +0x14): Blend (4.0 = DAT_0624ca50) is kept when <= 1 or unordered.
    Genresult DACOM_API CFXAirField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXAirFieldPropertySet* const set = AirProps();
        m_Approach = (float)set->m_ApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->m_MagnitudeRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = dt * m_Approach * 4.0f;
        if (m_Blend > 1.0f)
            m_Blend = 1.0f;
        return GR_OK;
    }

    void DACOM_API CFXAirField::BeginField(IDAComponent* appearance)
    {
        // LAB_06214bf0: as Gravity, with (0, Magnitude, 0) cached at node+0xac.
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        const Vector source = { 0.0f, m_Magnitude, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector result;
        math->Rotate(result, xform, source);
        std::memcpy(m_Cache, &result, sizeof(result));
    }

    // LAB_06214b80.
    void DACOM_API CFXAirField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        LerpVel3(vel, m_Cache, m_Blend);
    }

    // ---- CFXRadialField ------------------------------------------------------

    CFXRadialField::CFXRadialField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_RadialPropertySet(nullptr),
          m_Magnitude(0.0f), m_Approach(0.0f),
          m_Blend(0.0f), m_DistScale(0.0f)
    {
        m_Cache[0] = 0.0f;
        m_Cache[1] = 0.0f;
        m_Cache[2] = 0.0f;
    }

    CFXRadialField::~CFXRadialField()
    {
    }

    // FUN_06236280 (node slot +0x48): operator_new(0x64).
    void CFXRadialField::CreatePropertySet()
    {
        CFXRadialFieldPropertySet* const set = new CFXRadialFieldPropertySet();
        AdoptPropertySet(set);
        m_RadialPropertySet = set;
    }

    // FUN_06236360: as gravity's.
    Genresult DACOM_API CFXRadialField::CloneNode(IDAComponent** out)
    {
        CFXRadialField* const node = new CFXRadialField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_RadialPropertySet = m_RadialPropertySet;
        *out = node;
        return GR_OK;
    }

    // Set getter +0x3c LAB_06236250 (kind 0x200).
    Genresult DACOM_API CFXRadialFieldPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                         INestedSingleRamp** out)
    {
        if (hash != RADIAL_FIELD_ATTENUATION_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(m_FalloffRamp, out);
    }

    // Set getter +0x40 LAB_06236200 (kind 0x202).
    Genresult DACOM_API CFXRadialFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == RADIAL_FIELD_RADIUS_HASH)
            return HandOutFieldRamp(m_RadiusRamp, out);
        if (hash == RADIAL_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(m_MagnitudeRamp, out);
        if (hash == RADIAL_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(m_ApproachRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // LAB_062369d0: the base rows, then .data 0x062569c8.
    int DACOM_API CFXRadialFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_RadialPropertyRows, callback, context);
    }

    // LAB_06236450: the radial field's own per-node update (outer +0x14; the other fields
    // use the shared FUN_06240180; the inner vtable reaches it through LAB_06236a30).
    // An ordered Radius < 0.001 (double DAT_0624d168) becomes float 0.001 (DAT_0624ee18)
    // before 1 / R. Retail stores the magnitude negated (FCHS); the port negates at its one
    // use in ApplyFieldToVel (exact). Retail also stores Dt at node+0xb0, which nothing
    // reads (not kept).
    Genresult DACOM_API CFXRadialField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXRadialFieldPropertySet* const set = RadialProps(); // node+0x9c
        const double radius = set->m_RadiusRamp->Eval(m_AppearanceOuterTime, m_Age);
        if (radius < 0.001)
            m_DistScale = (float)(1.0 / (double)0.001f);
        else
            m_DistScale = (float)(1.0 / radius);
        m_Approach = (float)set->m_ApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->m_MagnitudeRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = dt * m_Approach * 4.0f;
        if (m_Blend > 1.0f)
            m_Blend = 1.0f;
        return GR_OK;
    }

    // LAB_06236ea0: the field origin in the appearance's space, cached at node+0xb4.
    void DACOM_API CFXRadialField::BeginField(IDAComponent* appearance)
    {
        Transform xform = {
            Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
            {0.0f, 0.0f, 0.0f}
        };
        ComputeRelativeTransform(appearance, &xform);
        const Vector origin = { 0.0f, 0.0f, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector transformedOrigin;
        math->TransformXform(transformedOrigin,
            xform, origin);
        std::memcpy(m_Cache, &transformedOrigin, sizeof(transformedOrigin));
    }

    void DACOM_API CFXRadialField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        // dx, dy are stored as float; dz is stored too, but the unrounded difference stays
        // in ST0 and multiplies the stored float.
        const float dx = m_Cache[0] - posVel6[0];
        const float dy = m_Cache[1] - posVel6[1];
        const double dzExt = (double)m_Cache[2] - posVel6[2];
        const float dz = (float)dzExt;
        // Summed in the order z, x, y, all in the FPU.
        const double distExt =
            std::sqrt(dzExt * dz + (double)dx * dx + (double)dy * dy) *
            m_DistScale;
        // Kept when <= 1 or unordered.
        float dist = (float)distExt;
        if (distExt > 1.0)
            dist = 1.0f;
        // The falloff ramp is not null-checked.
        const double scale =
            RadialProps()->m_FalloffRamp->Eval(m_AppearanceOuterTime, dist) * -m_Magnitude;
        // Tx stays in ST0; Ty and Tz are stored as float.
        const double targetX = (double)dx * scale;
        const float targetY = (float)((double)dy * scale);
        const float targetZ = (float)((double)dz * scale);
        // Retail's node+0xa8: min(Dt * Approach * 4.0f, 1.0f) from the update (Blend_).
        LerpVel3(vel, targetX, targetY, targetZ, m_Blend);
    }

    // ---- CFXTurbulenceField --------------------------------------------------

    CFXTurbulenceField::CFXTurbulenceField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_TurbulencePropertySet(nullptr),
          m_Approach(0.0f), m_Blend(0.0f),
          m_Magnitude(0.0f)
    {
    }

    CFXTurbulenceField::~CFXTurbulenceField()
    {
    }

    // FUN_0623d4b0 (node slot +0x48).
    void CFXTurbulenceField::CreatePropertySet()
    {
        CFXTurbulenceFieldPropertySet* const set = new CFXTurbulenceFieldPropertySet();
        m_TurbulencePropertySet = set;
        AdoptPropertySet(set);
    }

    // FUN_0623d640: as gravity's.
    Genresult DACOM_API CFXTurbulenceField::CloneNode(IDAComponent** out)
    {
        CFXTurbulenceField* const node = new CFXTurbulenceField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_TurbulencePropertySet = m_TurbulencePropertySet;
        *out = node;
        return GR_OK;
    }

    // Set getter LAB_0623d470: 0x1B970B9A TurbulenceField_Approach, 0x1CEAC6D1
    // TurbulenceField_Magnitude.
    Genresult DACOM_API CFXTurbulenceFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == TURBULENCE_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(m_ApproachRamp, out);
        if (hash == TURBULENCE_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(m_MagnitudeRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // LAB_0623df40: the base rows, then .data 0x06256ccc.
    int DACOM_API CFXTurbulenceFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                                void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_TurbulencePropertyRows, callback, context);
    }

    // LAB_0623dfa0 (outer +0x14): Blend (4.0 = DAT_0624ca50) is computed in double and
    // kept when <= 1 or unordered.
    Genresult DACOM_API CFXTurbulenceField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXTurbulenceFieldPropertySet* const set = TurbulenceProps();
        const double approach = set->m_ApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
        CFXTurbulenceFieldPropertySet* const magnitudeSet = TurbulenceProps();
        m_Approach = (float)approach;
        m_Magnitude = (float)magnitudeSet->m_MagnitudeRamp->Eval(m_AppearanceOuterTime, m_Age);
        const double blend = (double)dt * m_Approach * 4.0;
        m_Blend = (float)blend;
        if (blend > 1.0)
            m_Blend = 1.0f;
        return GR_OK;
    }

    // LAB_0623e4a0: no-op.
    void DACOM_API CFXTurbulenceField::BeginField(IDAComponent* /*Appearance*/)
    {
    }

    // LAB_0623e370: a random unit direction (fast inverse square root, DAT_0624bab8 = 0.5,
    // DAT_0624bac0 = 1.5) -- the second draw is x, the first is y -- scaled by
    // rand * Magnitude and blended into the velocity. No zero-length guard.
    void DACOM_API CFXTurbulenceField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        // FUN_0623f1f0 leaves its product in ST0; R1/R2 are stored as float and R3 stays in
        // the FPU.
        const float r1 = (float)((AlchemyRand01() - 0.5) * 2.0);
        const float r2 = (float)((AlchemyRand01() - 0.5) * 2.0);
        const double r3 = (AlchemyRand01() - 0.5) * 2.0;
        const float lengthSq = (float)(r3 * r3 + (double)r2 * r2 +
                                                  (double)r1 * r1);
        const long bits = BitCast<long>(lengthSq);
        const long guessBits = 0x5f3759dfL - (bits >> 1);
        const float guess = BitCast<float>(guessBits);
        const double scale =
            (1.5 - (double)guess * guess * lengthSq * 0.5) * guess;
        float dir[3];
        dir[0] = (float)(r2 * scale);
        dir[1] = (float)(r1 * scale);
        dir[2] = (float)(r3 * scale);
        // The push and the x product stay in the FPU; y and z are stored as float.
        const double push = AlchemyRand01() * m_Magnitude;
        const double targetX = (double)dir[0] * push;
        const float targetY = (float)((double)dir[1] * push);
        const float targetZ = (float)((double)dir[2] * push);
        LerpVel3(vel, targetX, targetY, targetZ, m_Blend);
    }

    // ---- CFXCollideField -----------------------------------------------------

    CFXCollideField::CFXCollideField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_CollidePropertySet(nullptr),
          m_Reflect(0.0f), m_UpdateDt(0.0f)
    {
        unsigned long index = 0;
        for (index = 0; index < 3; ++index)
        {
            m_Normal[index] = 0.0f;
            m_Corner[index] = 0.0f;
            m_ScaledNormal[index] = 0.0f;
        }
        float* const beginWords = reinterpret_cast<float*>(&m_BeginXform);
        for (index = 0; index < 12; ++index)
            beginWords[index] = 0.0f;
        // Retail calls the 3x3 identity constructor, then clears translation.
        m_BeginXform.rotation.e[0][0] = m_BeginXform.rotation.e[1][1] = m_BeginXform.rotation.e[2][2] = 1.0f;
    }

    CFXCollideField::~CFXCollideField()
    {
    }

    // FUN_06219d30 (node slot +0x48): operator_new(0x60).
    void CFXCollideField::CreatePropertySet()
    {
        CFXCollideFieldPropertySet* const set = new CFXCollideFieldPropertySet();
        m_CollidePropertySet = set;
        AdoptPropertySet(set);
    }

    // FUN_06219e10: as gravity's.
    Genresult DACOM_API CFXCollideField::CloneNode(IDAComponent** out)
    {
        CFXCollideField* const node = new CFXCollideField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        // Retail reloads the source's non-owning cache after the helper returns.
        node->m_CollidePropertySet = m_CollidePropertySet;
        *out = node;
        return GR_OK;
    }

    // FUN_0620e510: the constructor inline and FUN_06244f90, nothing else.
    Genresult DACOM_API CFLBeamField::CloneNode(IDAComponent** out)
    {
        CFLBeamField* const node = new (std::nothrow) CFLBeamField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // Set getter LAB_06219cb0 (also reached by the +4 thunk 0x0621a6f0); two hashes per
    // ramp.
    Genresult DACOM_API CFXCollideFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == COLLIDE_FIELD_REFLECTIVITY_HASH || hash == 0xE462B789)
            return HandOutFieldRamp(m_ReflectRamp, out);
        if (hash == COLLIDE_FIELD_WIDTH_HASH || hash == 0x061AAF28)
            return HandOutFieldRamp(m_WidthRamp, out);
        if (hash == COLLIDE_FIELD_HEIGHT_HASH || hash == 0x16FF3474)
            return HandOutFieldRamp(m_HeightRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // LAB_0621a720: the base rows, then .data 0x06255d78.
    int DACOM_API CFXCollideFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                             void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_CollidePropertyRows, callback, context);
    }

    // LAB_0621a780 (outer +0x14): node+0xa0 Reflect, node+0xa4 Dt.
    Genresult DACOM_API CFXCollideField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        m_Reflect = (float)CollideProps()->m_ReflectRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_UpdateDt = dt;
        return GR_OK;
    }

    void DACOM_API CFXCollideField::BeginField(IDAComponent* appearance)
    {
        // LAB_0621ab20: the field in the appearance's space (node+0xcc); the plane normal
        // (node+0xa8), corner (node+0xb4) and scaled normal (node+0xc0) follow.
        ComputeRelativeTransform(appearance, &m_BeginXform);
        const Vector normalSource = { 0.0f, 1.0f, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector rotatedNormal;
        math->Rotate(rotatedNormal, m_BeginXform,
                     normalSource);
        std::memcpy(m_Normal, &rotatedNormal, sizeof(rotatedNormal));
        // The length stays in the FPU. No zero-length guard.
        const double lengthSq = (double)m_Normal[0] * m_Normal[0] +
                                (double)m_Normal[1] * m_Normal[1] +
                                (double)m_Normal[2] * m_Normal[2];
        const double invLength = 1.0 / ComputeAlchemyFpuSquareRoot(lengthSq);
        StoreAlchemyFpuFloat(m_Normal[0], invLength * m_Normal[0]);
        StoreAlchemyFpuFloat(m_Normal[1], invLength * m_Normal[1]);
        StoreAlchemyFpuFloat(m_Normal[2], invLength * m_Normal[2]);
        const Vector cornerSource = { 1.0f, 0.0f, 1.0f };
        math = Shared3DMath();
        Vector transformedCorner;
        math->TransformXform(transformedCorner, m_BeginXform,
                             cornerSource);
        std::memcpy(m_Corner, &transformedCorner, sizeof(transformedCorner));
        m_ScaledNormal[0] = m_Normal[0] * COLLIDE_NORMAL_SCALE;
        m_ScaledNormal[1] = m_Normal[1] * COLLIDE_NORMAL_SCALE;
        m_ScaledNormal[2] = m_Normal[2] * COLLIDE_NORMAL_SCALE;
    }

    void DACOM_API CFXCollideField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        // LAB_0621a0e0. Every 3-vector temporary goes through FUN_06206be0 / FUN_06206c10 /
        // FUN_06206ab0 (float per component); dot products and scalars stay in the FPU
        // (double here) and are summed in z, y, x order.
        float* pos = posVel6;
        float* vel = posVel6 + 3;
        const float* n = m_Normal;

        const float t0[3] = { pos[0] + m_ScaledNormal[0], pos[1] + m_ScaledNormal[1],
                              pos[2] + m_ScaledNormal[2] };
        const float t1[3] = { t0[0] - m_Corner[0], t0[1] - m_Corner[1], t0[2] - m_Corner[2] };
        // An ordered D0 < 0 exits; equal and unordered go on.
        const double d0Ext = ((double)t1[2] * n[2] + (double)t1[1] * n[1]) +
                             (double)t1[0] * n[0];
        if (d0Ext < 0.0)
            return;
        const float d0 = (float)d0Ext;

        const float s = m_UpdateDt;
        const float v1[3] = { s * vel[0], s * vel[1], s * vel[2] };
        const double vnExt = ((double)v1[2] * n[2] + (double)v1[1] * n[1]) +
                             (double)v1[0] * n[0];
        if (vnExt < 0.0)
            return;

        const float v2[3] = { v1[0] - m_ScaledNormal[0], v1[1] - m_ScaledNormal[1],
                              v1[2] - m_ScaledNormal[2] };
        const float v3[3] = { v2[0] + t0[0], v2[1] + t0[1], v2[2] + t0[2] };
        const float v4[3] = { v3[0] - m_Corner[0], v3[1] - m_Corner[1], v3[2] - m_Corner[2] };
        // <= 0 or unordered goes on.
        const double d1 = ((double)v4[2] * n[2] + (double)v4[1] * n[1]) +
                          (double)v4[0] * n[0];
        if (d1 > 0.0)
            return;

        // Uses the float-stored D0.
        const float t = (float)((double)d0 /
                                           ((double)d0 - d1));
        const float v5[3] = { v2[0] * t, v2[1] * t, v2[2] * t };
        pos[0] = v5[0] + t0[0];
        pos[1] = v5[1] + t0[1];
        pos[2] = v5[2] + t0[2];

        // Speed <= 0.001 or unordered returns with the position already written.
        const float speed = (float)(
            std::sqrt((double)vel[0] * vel[0] + (double)vel[1] * vel[1] +
                      (double)vel[2] * vel[2]));
        if (!((double)speed > COLLIDE_SPEED_EPSILON))
            return;

        const double invSpeed = 1.0 / (double)speed;
        const float dir[3] = { (float)(invSpeed * vel[0]),
                               (float)(invSpeed * vel[1]),
                               (float)(invSpeed * vel[2]) };
        // Reflection: FUN_0621a490 scales a copy of N by K; FUN_0621a460 subtracts Dir.
        const double dotDirN =
            ((double)dir[2] * n[2] + (double)dir[1] * n[1]) +
            (double)dir[0] * n[0];
        const float k = (float)(dotDirN + dotDirN);
        float reflected[3] = { k * n[0], k * n[1], k * n[2] };
        reflected[0] = reflected[0] - dir[0];
        reflected[1] = reflected[1] - dir[1];
        reflected[2] = reflected[2] - dir[2];
        const double velScale = -((double)speed * m_Reflect);
        vel[0] = (float)(velScale * reflected[0]);
        vel[1] = (float)(velScale * reflected[1]);
        vel[2] = (float)(velScale * reflected[2]);

        // The rest of the step, along the reflected velocity.
        const double residual = (1.0 - (double)t) * s;
        const float w[3] = { (float)(residual * vel[0]),
                             (float)(residual * vel[1]),
                             (float)(residual * vel[2]) };
        pos[0] = pos[0] - w[0];
        pos[1] = pos[1] - w[1];
        pos[2] = pos[2] - w[2];
    }

    // ---- CFLBeamField --------------------------------------------------------
    // No overrides: retail's Begin/Apply (LAB_0620ed20 / LAB_0620ed30) are no-ops.

    // ---- CFLDustField --------------------------------------------------------

    CFLDustField::CFLDustField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_DustPropertySet(nullptr),
          m_Radius(0.0f), m_RadiusSq(0.0f), m_UpdateDt(0.0f)
    {
        unsigned long index = 0;
        float* const beginWords = reinterpret_cast<float*>(&m_BeginXform);
        for (index = 0; index < 12; ++index)
            beginWords[index] = 0.0f;
        m_BeginXform.rotation.e[0][0] = m_BeginXform.rotation.e[1][1] = m_BeginXform.rotation.e[2][2] = 1.0f;
    }

    CFLDustField::~CFLDustField()
    {
    }

    // FUN_06212960 (node slot +0x48): operator_new(0x58).
    void CFLDustField::CreatePropertySet()
    {
        CFXDustFieldPropertySet* const set = new CFXDustFieldPropertySet();
        m_DustPropertySet = set;
        AdoptPropertySet(set);
    }

    // FUN_06212b00: as gravity's.
    Genresult DACOM_API CFLDustField::CloneNode(IDAComponent** out)
    {
        CFLDustField* const node = new CFLDustField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_DustPropertySet = m_DustPropertySet;
        *out = node;
        return GR_OK;
    }

    // LAB_06212930.
    Genresult DACOM_API CFXDustFieldPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                           INestedSingleRamp** out)
    {
        if (hash != SPHERE_EMITTER_MAX_RADIUS_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(m_RadiusRamp, out);
    }

    // LAB_062136f0: the base rows, then .data 0x06255aa8.
    int DACOM_API CFXDustFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                          void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_DustFieldPropertyRows, callback, context);
    }

    // LAB_06212c20: Dt (+0xd8) is stored before TickLifetime; R^2 (+0xa4) uses the
    // unrounded R.
    Genresult DACOM_API CFLDustField::UpdateNode(float dt)
    {
        m_UpdateDt = dt;
        TickLifetime(dt);
        const double radius = DustProps()->m_RadiusRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Radius = (float)radius;
        m_RadiusSq = (float)(radius * radius);
        return GR_OK;
    }

    // LAB_06212c70: node slot 7 (FUN_0623ffb0) into node+0xa8. Apply does not read it.
    void DACOM_API CFLDustField::BeginField(IDAComponent* appearance)
    {
        ComputeRelativeTransform(appearance, &m_BeginXform);
    }

    // LAB_06212c90 (the outer table reaches it through LAB_06213b00): the particle position
    // in the field's space; outside the radius the age becomes FLT_MAX (0x7f7fffff) and
    // retail returns -1 (<= or unordered goes on). Otherwise the age is rewritten from the
    // height and a bottom fade band (DAT_0624c370 1.0, DAT_0624c6fc 0.8, DAT_0624c6f8
    // 10.0). The DAT_062579d4 branch is never taken (no writer); g_DustAgeMinusUpdateDt
    // mirrors it.
    void DACOM_API CFLDustField::ApplyFieldToVel(float* posVel6, float* age)
    {
        CI3DMathEngine* math = Shared3DMath();
        Vector local = { 0.0f, 0.0f, 0.0f };
        math->InverseTransform(local,
                                          m_NodeWorldXform,
                                          *reinterpret_cast<const Vector*>(posVel6)); // +0x3C
        const double distSqExt = ((double)local.y * local.y +
                                  (double)local.x * local.x) +
                                 (double)local.z * local.z;
        float distSq;
        StoreAlchemyFpuFloat(distSq, distSqExt);
        if (distSqExt > m_RadiusSq)
        {
            *age = BitCast<float>(0x7F7FFFFFu);
            return;
        }
        const double height =
            1.0 - ((double)m_Radius - local.z) /
                      ((double)m_Radius + (double)m_Radius);
        double fade = 1.0;
        if (local.z < 0.0f)
        {
            const float band = m_RadiusSq * 0.8f;
            if (distSq > band)
                fade = 1.0 - ((double)distSq - band) /
                                 ((double)m_RadiusSq - band);
        }
        const double newAge = height * fade * 10.0f;
        *age = (float)newAge;
        if (g_DustAgeMinusUpdateDt != 0)
            *age = (float)(newAge - m_UpdateDt);
    }

} // namespace AlchemyImpl
