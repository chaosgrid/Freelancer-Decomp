// The appearance leaves' common declarations: the forwarders for float arguments, the
// billboard property classes, CFXBillboardPropertySet, CFXBillboardAppearance (the base of the
// six billboard leaves) and the helpers the appearance sources share. Each leaf has its own
// header (FXBasicAppearance.h, FXRectAppearance.h, FXPerpAppearance.h, FXOrientedAppearance.h,
// FLDustAppearance.h, FLBeamAppearance.h, FXMeshAppearance.h, FXParticleAppearance.h).
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Each appearance's properties live in its retail property set (AlchemyInternal.h): the six
// billboards in an CAppearanceRampDescriptor behind CFXBillboardAppearance's table-driven
// slots, particle and mesh in their own sets. Each leaf creates its set in
// CreatePropertySet (node slot +0x48, run by InitializeFromFactory); clones share the
// archetype's (FUN_0623fc30).
//
// Particle list: each node has one list, CGenericFXObjectBase::m_InstanceListHead/Tail_/
// m_LiveInstanceCount (node+0xd8/+0xdc, pool +0xe0, count +0xe4), filled by
// SpawnListParticle from SpawnParticle (IGenericFx slot 47, +0xBC; rect: FUN_0623b410 ->
// FUN_0623a2e0) and aged by each leaf's UpdateNode. SpawnParticle is
// (Spawn, Age, Duration): retail RET 0x10, Age lands at item+0x24 and Duration at +0x28
// (1/Duration at +0x2c). Basic/rect/oriented/perp draw from their per-type pools
// g_PoolBasic/Rect/Oriented/Perp (DAT_06257a04/b68/a9c/b14). Mesh and particle use a
// different 3-word {link, ?, pool} child pool with no count word.
//
// None of the 8 overrides Release: retail's per-leaf copies (e.g. FUN_06218630 basic,
// FUN_0623a190 rect) are identical to CGenericFXObjectBase::Release.
//
// The six billboard classes' node vtables (PTR_FUN_0624b658/c040/cac8/e160/e858/ee90, at
// outer+0xc) hold the node-base compose FUN_062401a0 at +0x60, but nothing dispatches that
// slot: each outer IGenericFx +0x10 thunk (basic 06218d80, rect 0623ac10, oriented
// 0622e990, beam 0620de10, perp 062356c0, dust 06212200) adds 0xc and jumps straight to
// FUN_062401a0, which is CGenericFXObjectBase::ComposeNodeTransform here.
// Retail list ops for the four list leaves: ctors FUN_06238050 (rect) / 06215d80 (basic) /
// 0622bb10 (oriented) / 06232950 (perp); erase FUN_06239f80 / 06239f00; age FUN_06238780 ->
// FUN_0623a4a0 (dispatched on the node sub-object at outer+0xC, vtable PTR_FUN_0624eee8).
// Dust and beam have their own unrelated slot-47 spawns.
namespace AlchemyImpl
{
    __declspec(noinline) double ForwardAppearanceSingleEval(
        INestedSingleRamp* ramp, const float& outerTime, const float& innerTime);
    __declspec(noinline) unsigned long ForwardAppearanceColorEval(
        IRampColorRamp* ramp, const float& outerTime, const float& innerTime);
    __declspec(noinline) float* ForwardAppearanceRGBEval(
        IRampColorRamp* ramp, float* out, const float& outerTime, const float& innerTime);
    __declspec(noinline) void ForwardAppearanceSinCos(const float& angle, float* output);

    // One case of a billboard set's kind 0x200 (+0x3c) or 0x202 (+0x40) getter: the hash
    // and the set field it hands out, AddRef'd.
    struct BillboardRampSlot
    {
        unsigned long Hash;
        INestedSingleRamp* CAppearanceRampDescriptor::*Field;
    };

    // What one billboard set class (basic, rect, perp, oriented, dust, beam) knows about
    // its properties; the six sets share every slot body but these tables. Filled per
    // class in FXBillboardAppearance.cpp from the listing.
    struct BillboardPropertyClass
    {
        // +0x04 / +0x08: the Flags (+0x60) bit table (CFXBillboardPropertySet::GetPropBool).
        const DescriptorFlagBit* Flags;
        unsigned long FlagCount;
        // +0x3c: first match wins; no match -> FUN_06244330 (Appearance_LODCurve).
        const BillboardRampSlot* SingleRamps;
        unsigned long SingleRampCount;
        // +0x40: first match wins; no match -> -8.
        const BillboardRampSlot* AnimatedRamps;
        unsigned long AnimatedRampCount;
        // +0x50: this hash -> LocalTransform (+0x8c) AddRef'd, any other -> FUN_0623fb50;
        // 0 = the class's +0x50 is FUN_0623fb50 itself.
        unsigned long LocalTransformHash;
        // +0x54: the class table walked after the base one (FUN_06244320).
        const NodePropertyRow* Rows;
    };

    // The six billboard set classes (CAppearanceRampDescriptor's layout): each retail set
    // class's slots are the same bodies over its own tables (e.g. basic, outer 0x0624cd20 /
    // inner 0x0624cac8: +0x04 FUN_06215930, +0x08 FUN_06215a00, +0x1c FUN_06218b60, +0x20
    // FUN_06218b90, +0x30 FUN_06218c60, +0x34 FUN_06218c90, +0x38 FUN_06218bf0, +0x3c
    // FUN_06215b50, +0x40 FUN_06215900, +0x50 FUN_0623fb50, +0x54 FUN_06218cd0; the outer
    // +0x24 / +0x28 / +0x3c / +0x40 / +0x44 are own `MOV EAX,-8` bodies). Int (inner
    // +0x0c / +0x10) is -8 and float (+0x14 / +0x18) the base set's in all six.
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

    // The six billboard appearances: the node part. Descriptor_ is m_PropertySet typed.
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
    // DAT_06255804: the name every texture key and the TexName getter hand out.
    extern const char g_TexNameUnknown[];
    void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor);

} // namespace AlchemyImpl
