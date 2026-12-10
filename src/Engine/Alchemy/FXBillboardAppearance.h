// The appearance leaves' common declarations: the forwarders for float arguments, the
// billboard property classes, CFXBillboardPropertySet, CFXBillboardAppearance (the base of the
// six billboard leaves) and the helpers the appearance sources share. Each leaf has its own
// header (FXBasicAppearance.h, FXRectAppearance.h, FXPerpAppearance.h, FXOrientedAppearance.h,
// FLDustAppearance.h, FLBeamAppearance.h, FXMeshAppearance.h, FXParticleAppearance.h).
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Each appearance's properties live in its property set (AlchemyInternal.h): the six
// billboards in a CAppearanceRampDescriptor behind CFXBillboardPropertySet's table-driven
// getters, particle and mesh in their own sets. Each leaf creates its set in
// CreatePropertySet (run by InitializeFromFactory); clones share the archetype's.
//
// Particle list: each node has one list, CGenericFXObjectBase::m_InstanceListHead /
// m_InstanceListTail / m_LiveInstanceCount, filled by SpawnListParticle from SpawnParticle
// and aged by each leaf's UpdateNode. SpawnParticle takes (spawn, age, duration); the
// particle keeps Age, Duration and 1 / Duration. Basic, rect, oriented and perp draw from
// their per-type pools g_PoolBasic, g_PoolRect, g_PoolOriented and g_PoolPerp. Mesh and
// particle use a different 3-word {link, ?, pool} child pool with no count word.
//
// None of the eight overrides Release: the original's per-leaf copies are identical to
// CGenericFXObjectBase::Release. The six billboard classes compose their node transform
// with CGenericFXObjectBase::ComposeNodeTransform. Dust and beam have their own spawns.
namespace AlchemyImpl
{
    __declspec(noinline) double ForwardAppearanceSingleEval(
        INestedSingleRamp* ramp, const float& outerTime, const float& innerTime);
    __declspec(noinline) unsigned long ForwardAppearanceColorEval(
        IRampColorRamp* ramp, const float& outerTime, const float& innerTime);
    __declspec(noinline) float* ForwardAppearanceRGBEval(
        IRampColorRamp* ramp, float* out, const float& outerTime, const float& innerTime);
    __declspec(noinline) void ForwardAppearanceSinCos(const float& angle, float* output);

    // One case of a billboard set's GetPropSingleRampRamp or GetPropAnimatedSingleRamp: the
    // hash and the set field it hands out, AddRef'd.
    struct BillboardRampSlot
    {
        unsigned long Hash;
        INestedSingleRamp* CAppearanceRampDescriptor::*Field;
    };

    // What one billboard set class (basic, rect, perp, oriented, dust, beam) knows about
    // its properties; the six sets share every getter body but these tables. Filled per
    // class in FXBillboardAppearance.cpp.
    struct BillboardPropertyClass
    {
        // The Flags bit table (GetPropBool / SetPropBool).
        const DescriptorFlagBit* Flags;
        unsigned long FlagCount;
        // GetPropSingleRampRamp: first match wins; no match -> the base getter
        // (Appearance_LODCurve).
        const BillboardRampSlot* SingleRamps;
        unsigned long SingleRampCount;
        // GetPropAnimatedSingleRamp: first match wins; no match -> GR_ALE_CREATE_FAIL.
        const BillboardRampSlot* AnimatedRamps;
        unsigned long AnimatedRampCount;
        // GetPropTransform: this hash -> LocalTransform AddRef'd, any other -> the base
        // getter; 0 = the base getter only.
        unsigned long LocalTransformHash;
        // EnumerateProps: the class table walked after the base one.
        const NodePropertyRow* Rows;
    };

    // The six billboard set classes (CAppearanceRampDescriptor's layout): the original has
    // one copy of every getter per class, the same body over its own tables; the Retail
    // lines in the .cpp name basic's copy. The int getters fail and the float getters are
    // the base set's in all six.
    class CFXBillboardPropertySet final : public CAppearanceRampDescriptor
    {
    public:
        explicit CFXBillboardPropertySet(const BillboardPropertyClass* propertyClass);

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) override;
        Genresult DACOM_API SetPropPair(unsigned long hash, const unsigned long* in2) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropColorRampRamp(unsigned long hash, IRampColorRamp** out) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

    private:
        const BillboardPropertyClass* m_PropertyClass;
    };

    // The six billboard appearances: the node part. m_Descriptor is m_PropertySet typed.
    class CFXBillboardAppearance : public CGenericFXObjectBase
    {
    public:
        CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                               const BillboardPropertyClass* propertyClass);

    protected:
        void OnPropertySetChanged() override;
        // The six creators' shared body (see FXBillboardAppearance.cpp): a new set of this
        // class, filled by the class's builder, adopted.
        void AdoptBillboardSet(void (*build)(CAppearanceRampDescriptor&));

    private:
        const BillboardPropertyClass* m_PropertyClass;
    };

    // Helpers of the appearance sources that more than one of them uses; defined in
    // FXBillboardAppearance.cpp. The x87 ones are compiled with optimisation off and
    // float exceptions on (see there).
    struct AlDrawContext;
    __declspec(noinline) bool IsNonzeroParticleField(const float& value);
    __declspec(noinline) double LoadAppearanceScalar(const float& value);
    enum class PerpRectBoundsDistance
    {
        PERP_UNROUNDED_XYZ,
        RECT_ROUNDED_YZX
    };
    __declspec(noinline) void MergePerpRectBoundsSphere(float* sphere, const float* center,
        const float& radius, PerpRectBoundsDistance distanceKind);
    void CallRenderPipelineSetTexture(IRenderPipeline* pipeline, int stage, int handle);
    void CallRenderPipelineSetTransform(IRenderPipeline* pipeline, const Transform* xform);
    void FlipBasicAppearanceFrame(unsigned long flags, float* frameBlock);
    void StoreQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                          unsigned short i2, unsigned short i3);

    // The six billboard property classes (FXBillboardAppearance.cpp) and the descriptor
    // builders the creators hand to CFXBillboardAppearance::AdoptBillboardSet.
    extern const BillboardPropertyClass BASIC_CLASS;
    extern const BillboardPropertyClass RECT_CLASS;
    extern const BillboardPropertyClass PERP_CLASS;
    extern const BillboardPropertyClass ORIENTED_CLASS;
    extern const BillboardPropertyClass DUST_CLASS;
    extern const BillboardPropertyClass BEAM_CLASS;
    // The name every texture key and the TexName getter hand out.
    extern const char g_TexNameUnknown[];
    void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor);

} // namespace AlchemyImpl
