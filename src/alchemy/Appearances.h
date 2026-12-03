// The eight generic appearance leaves (CFXBasicAppearance, CFXParticleAppearance,
// CFXRectAppearance, CFXPerpAppearance, CFXMeshAppearance, CFXOrientedAppearance,
// CFLDustAppearance, CFLBeamAppearance): their property sets, particle lists and spawn records.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Each appearance's properties live in its retail property set (alchemy_types.h): the six
// billboards in an CAppearanceRampDescriptor behind CFXBillboardAppearance's table-driven
// slots, particle and mesh in their own sets. Each leaf creates its set in
// CreatePropertySet (node slot +0x48, run by InitializeFromFactory); clones share the
// archetype's (FUN_0623fc30).
//
// Particle list: each node has one list, CGenericFXObjectBase::m_InstanceListHead/Tail_/
// m_LiveInstanceCount (node+0xd8/+0xdc, pool +0xe0, count +0xe4), filled by
// SpawnListParticle from SpawnParticle (IGenericFx slot 47, +0xBC; rect: FUN_0623b410 ->
// FUN_0623a2e0) and aged by each leaf's UpdateNode. SpawnParticle is
// (Six, Age, Duration): retail RET 0x10, Age lands at item+0x24 and Duration at +0x28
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
        unsigned long hash;
        INestedSingleRamp* CAppearanceRampDescriptor::*field;
    };

    // What one billboard set class (basic, rect, perp, oriented, dust, beam) knows about
    // its properties; the six sets share every slot body but these tables. Filled per
    // class in alchemy_appearances.cpp from the listing.
    struct BillboardPropertyClass
    {
        // +0x04 / +0x08: the Flags (+0x60) bit table (CFXBillboardPropertySet::GetPropBool).
        const DescriptorFlagBit* flags;
        unsigned long flagCount;
        // +0x3c: first match wins; no match -> FUN_06244330 (Appearance_LODCurve).
        const BillboardRampSlot* singleRamps;
        unsigned long singleRampCount;
        // +0x40: first match wins; no match -> -8.
        const BillboardRampSlot* animatedRamps;
        unsigned long animatedRampCount;
        // +0x50: this hash -> m_LocalTransform (+0x8c) AddRef'd, any other -> FUN_0623fb50;
        // 0 = the class's +0x50 is FUN_0623fb50 itself.
        unsigned long localTransformHash;
        // +0x54: the class table walked after the base one (FUN_06244320).
        const NodePropertyRow* rows;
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
        // The six creators' shared body (see alchemy_appearances.cpp): a new set of this
        // class, filled by the class's builder, adopted.
        void AdoptBillboardSet(void (*build)(CAppearanceRampDescriptor&));

    private:
        const BillboardPropertyClass* m_PropertyClass;
    };

    // Set FUN_06215570 (create FUN_06215e80), tables in alchemy_appearances.cpp.
    //
    // List-driven (see file header): particles live on the node's one
    // m_InstanceListHead/Tail_ list; GetBoundingSphere is FUN_06216090.
    class CFXBasicAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXBasicAppearance(const char* primaryIID, const char* factoryName);
        ~CFXBasicAppearance() override;

        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;

        // FUN_06217640: draw now, or queue on batch list 0 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0xA4, LAB_062194b0 -> LAB_06217a60: the batch flush's per-appearance fill.
        Genresult DACOM_API FillBatchedGeometry() override;
        // Outer +0x9C FUN_06219390 / +0xA0 FUN_062193b0: batch begin, and end-and-draw.
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;

        // Outer +0x14 (FUN_06216420), +0x8C (FUN_06216090). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // Outer +0xD0 LAB_06219520 / +0xD4 LAB_06219540.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06215d80 (outer thunk 06218df0).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06215e80: the set FUN_06215570.
        void CreatePropertySet() override;

    private:
        // FUN_06216550 (descriptor flag 2 set) and FUN_06216f20 (clear): one camera-space
        // quad / triangle per particle of this appearance's list into the open draw context.
        void FillQuadGeometry();
        void FillTriangleGeometry();
    };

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
        // CFXParticleAppearancePropertySet's (alchemy_types.h).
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

    // Set FUN_06237840 (create FUN_06238150).
    //
    // List-driven (see file header). GetBoundingSphere is FUN_06238280, the side-length
    // member of the billboard bounds family (see CFXBasicAppearance::GetBoundingSphere): the
    // radius is the larger side ramp (+0x7c / +0x80, B > C ? B : C) times the
    // +0x78 ramp times the m_EffectScaleRamp value.
    class CFXRectAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXRectAppearance(const char* primaryIID, const char* factoryName);
        ~CFXRectAppearance() noexcept(false) override;

        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;

        // FUN_062388b0: draw now, or queue on batch list 1 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x9C LAB_0623b140, +0xA0 FUN_0623b1a0, +0xA4 FUN_0623b2a0 (-> FUN_06238a70).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        // Outer +0x14 (FUN_06238780), +0x8C (FUN_06238280). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // FUN_0623b2c0, outer +0xA8: fixed unsupported result, no side effects.
        Genresult DACOM_API Pad42() override { return (Genresult)0xfffffff9; }

        // Outer +0xD0 LAB_0623b2f0 / +0xD4 LAB_0623b310.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06238050 (outer thunk 0623ac80).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06238150: the set FUN_06237840.
        void CreatePropertySet() override;

    private:
        // FUN_06238a70: one node-local quad per particle into the open draw context.
        void FillGeometry();
    };

    // Set FUN_062323a0 (create FUN_06232b00).
    //
    // List-driven (see file header); GetBoundingSphere is FUN_06232cc0.
    // DrawOrEnqueue is IGenericFx +0x18 (outer thunk FUN_06235700 @0624e9e8), reached
    // from the IAlchemy draw walk LAB_06201910; the batcher gate is DAT_06257919
    // (g_Defaults.useMaterialBatcher).
    class CFXPerpAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXPerpAppearance(const char* primaryIID, const char* factoryName);
        ~CFXPerpAppearance() override;

        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;
        // FUN_06233170: draw now, or queue on batch list 2 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x9C FUN_06235a40, +0xA0 FUN_06235a60, +0xA4 FUN_06235b40 (-> FUN_06233330).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;

        // Outer +0x14 (FUN_06233040), +0x8C (FUN_06232cc0). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // Outer +0xD0 LAB_06235b90 / +0xD4 LAB_06235bb0.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06232a00 (outer thunk 06235730).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06232b00: the set FUN_062323a0.
        void CreatePropertySet() override;

    private:
        // FUN_06233330: one node-local quad per particle into the open draw context.
        void FillGeometry();
    };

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
        Genresult DACOM_API EmitOne(const float* six, float age,
                                    float duration) override;
        // Outer +0xBC is FUN_06227330, the this+0xc thunk into FUN_06224c20 (EmitOne).
        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override
        {
            return EmitOne(six, age, duration);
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
        // CFXMeshAppearancePropertySet's (alchemy_types.h).
        void CreatePropertySet() override;

    private:
        CFXMeshAppearancePropertySet* MeshProps() const
        {
            return m_MeshPropertySet;
        }

        CFXMeshAppearancePropertySet* m_MeshPropertySet; // inner +0xc0, non-owning cache.
    };

    // Set FUN_0622b3e0 (create FUN_0622bcc0).
    //
    // List-driven (see file header); GetBoundingSphere is FUN_0622bed0. Like all five
    // copies it uses no FSQRT: the distance is the 0x5f3759df reciprocal square root
    // FUN_06206b30 times LenSq.
    class CFXOrientedAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXOrientedAppearance(const char* primaryIID, const char* factoryName);
        ~CFXOrientedAppearance() override;

        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;

        // FUN_0622c500: one function that draws every particle of the node immediately
        // (oriented has no material-batcher branch -- the four FUN_06201c70 call sites
        // are basic/rect/perp/beam). See the .cpp.
        Genresult DACOM_API DrawOrEnqueue() override;
        // Outer +0x14 (FUN_0622c3d0), +0x8C (FUN_0622bed0 via FUN_0622eca0). See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_0622bbc0 (outer thunk 0622ea00).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_0622bcc0: the set FUN_0622b3e0.
        void CreatePropertySet() override;
    };

    // CFLDustAppearance: the outer ctor installs PTR_LAB_0624c1b8 (0x0620f651) with the
    // node vtable PTR_FUN_0624c098 at outer+0xc (node ctor FUN_0620f4e0). Outer +0x14
    // FUN_06212220 -> node FUN_0620fb70 (update), outer +0x18 FUN_06212240 -> node +0x10
    // FUN_0620fcb0 (draw), outer +0xBC FUN_06212700 (spawn), outer +0xD0 / +0xD4
    // FUN_062125e0 / FUN_06212600 (count * 4 / count * 6).
    // Node fields beyond the shared list layout (node+0xd8 head, +0xdc tail, +0xe0 pool,
    // +0xe4 count, +0xe8 descriptor), all set by FUN_0620f4e0:
    //   +0xec  12 floats, the view transform of the last draw (ctor: identity);
    //   +0x11c the last update's Dt (ctor: 0.05, 0x3d4ccccd);
    //   +0x120 the camera position of the last draw, +0x12c its view-space step length
    //          (ctor: 0).
    // Particles carry their previous view-space position at +0x30 (pool stride 0x3C).
    class CFLDustAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLDustAppearance(const char* primaryIID, const char* factoryName);

        // Outer +0x14 -> FUN_0620fb70, the per-node update. See the .cpp.
        Genresult DACOM_API UpdateNode(float dt) override;
        // Outer +0x8C -> FUN_0620f830 (thunk 06212510). See the .cpp.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;
        // Outer +0xBC FUN_06212700, the spawn. See the .cpp.
        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;
        // Outer +0x18 -> FUN_0620fcb0: draws every particle at once, in view space (no
        // batcher branch). See the .cpp.
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;

        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_0620f600 (outer thunk 06212270).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_0620f6b0: the set FUN_0620ef80.
        void CreatePropertySet() override;

    private:
        Transform m_ViewXform;    // node+0xec
        float m_LastDt;           // node+0x11c
        Vector m_LastCameraPos;   // node+0x120
        float m_LastCameraStep;   // node+0x12c
    };

    // Set FUN_06204670 (create FUN_06205000).
    //
    // FUN_0620e430 (+0xBC), node twin LAB_062055a0: evict the pool's oldest used
    // item when full, allocate/fill through FUN_0620be90, prepend to the owning
    // node's list, then toggle the ribbon parity byte. This list is the same one
    // used by update and draw; there is no separate private particle list.
    //
    // Draw: FUN_06205620 (batch list 3), outer +0x9C/+0xA0/+0xA4 through the
    // node vtable PTR_FUN_0624b6b0 (+0x4c LAB_062069c0, +0x50 LAB_062069e0,
    // +0x54 LAB_06206a20), draw state FUN_06206850, counts +0x7c LAB_06206a30 /
    // +0x80 LAB_06206a70. See the .cpp.
    // Outer +0x64 on this vtable (PTR_LAB_0624b7d0 + 0x64 = LAB_0620e080,
    // `FLD [ESP+8]; FSTP [outer+0x90]`) is the node Age store: the appearance
    // node sits at outer+0xC, so outer+0x90 = node+0x84. The shared inline
    // SetNodeAge covers it.
    class CFLBeamAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLBeamAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const float* six, float age, float duration) override;

        // FUN_0620de30: the per-node update on outer +0x14, run every frame by the
        // IAlchemy UpdateNodes walk. `*(outer+0x90) += Dt` is Age_.
        Genresult DACOM_API UpdateNode(float dt) override;
        // Outer +0x8C FUN_0620e1b0 (`ADD [ESP+4],0xc; JMP`) -> FUN_062050c0. See the .cpp.
        Genresult DACOM_API GetBoundingSphere(float* outSphere) override;

        // FUN_06205620: draw now, or queue on batch list 3 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // LAB_062069c0 / LAB_062069e0 / LAB_06206a20 (-> FUN_06205720).
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;
        // LAB_06206a30 / LAB_06206a70: 5 verts / 0x18 indices per particle, one more
        // unit when descriptor flag 0x100 is set.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        // FUN_06204ef0 (outer thunk 0620df10).
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // Node slot +0x48 FUN_06205000: the set FUN_06204670.
        void CreatePropertySet() override;

    private:
        // FUN_06205720's stack struct at [ESP+0x6c], handed to FUN_06205f00 / FUN_06206020
        // as ECX: the previous ring's four vertex indices (Idx[0] == 0xffff until the first
        // ring), the ring counter, the node, the ribbon basis MulTransform(camera vt+0x10,
        // node+0x4c) and the previous ring's centre.
        struct BeamRingState
        {
            unsigned short idx[4];  // +0x00
            long counter;           // +0x08
            CFLBeamAppearance* node; // +0x0c
            Transform xform;        // +0x10
            float prevPos[3];       // +0x40
        };

        // FUN_06206850: blend, texture, fill mode (scoped) and the node's view transform.
        void ApplyDrawState();
        // FUN_06205720: the ribbon over the particle list (newest first).
        void FillRibbon();
        // FUN_06205f00: half width, {R, G, B, A} and the ring's V for particle P.
        void EvalRingParams(const BeamRingState& state, const PooledParticle* p, float* outHalfWidth,
                            float* outRGBA, float* outV);
        // The callers' packing of that {R, G, B, A} into a diffuse colour.
        static unsigned long PackRingColor(const float* rgba);
        // FUN_06206020: one ring of four vertices at Pos, joined to the previous ring.
        void EmitRing(BeamRingState& state, const PooledParticle* p, const float* pos);
        // The join both of them inline once Idx[0] != 0xffff: flag 2 -> a centre vertex and
        // eight triangles (FUN_06208b00 order), else two quads (FUN_06208b50 order).
        void JoinRing(const BeamRingState& state, const float* pos, unsigned long diffuse,
                      const unsigned short* newIdx);

        // node+0xe1: cleared by the node ctor FUN_06204e30, flipped by every spawn
        // (FUN_0620e430 / 0x06205606); FUN_06205f00 / FUN_06206020 pick V0 or V1 by
        // comparing it with the ring counter's low bit.
        bool m_RibbonParity;
    };

} // namespace AlchemyImpl
