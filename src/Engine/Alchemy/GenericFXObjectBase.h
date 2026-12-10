// CGenericFXObjectBase, the base of every effect node (FxNode, emitters, fields and
// appearances): the shared COM and tree machinery, and the property set protocol. Each of the
// 19 retail node types is its own leaf class with only the state it needs.
//
// The leaves are declared in Emitters.h, Fields.h and one header per appearance leaf.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "AppearancePool.h"
#include "Shared.h"

#include <cstring>

// Concrete leaves (declared in their own family headers):
//   FxNode                                            — this file (trivial)
//   CFXSphereEmitter/CFXConeEmitter/CFXCubeEmitter        — Emitters.h
//   CFXAirField/CFXGravityField/CFXCollideField/
//     CFXRadialField/CFXTurbulenceField/
//     CFLDustField/CFLBeamField                          — Fields.h
//   CFXBasicAppearance/CFXParticleAppearance/
//     CFXRectAppearance/CFXPerpAppearance/
//     CFXMeshAppearance/CFXOrientedAppearance/
//     CFLDustAppearance/CFLBeamAppearance                — FX*Appearance.h / FL*Appearance.h
//
// Construction: ComponentFactory.cpp's CreateComponent constructs the leaf class
// by retail component name.
//
// Virtual hooks a leaf overrides (no-op by default): BeginField/ApplyFieldToVel
// (IGenericFx; the 7 field leaves, though CFLBeamField keeps the no-op as the original
// does). The emitter machinery (the emitter body and the shape samplers) lives on
// CFXEmitterBase in Emitters.h.
namespace AlchemyImpl
{
    // The appearance texture path passes ITextureLibrary a NameKey with the name "???" and
    // the descriptor's texture CRC.

    // The texture state every billboard appearance embeds. The texture CRC comes from the
    // appearance descriptor, which the descriptor's texture name property sets to the
    // name's CRC.
    // Retail: alchemy.dll, class ImpFxTexInfo.
    struct FXTextureWrapper
    {
        FXTextureWrapper();
        void ReleaseHandle();
        void SetTexture(const NameKey* key);
        void Resolve();
        void Advance(const float& dt);
        void LookupFrame(int frameIndex, float* out);

    public:
        int GetHandle() const { return m_Handle; }
        const float* GetFrame() const { return m_Frame; }
        int GetFrameCount() const { return m_FrameCount; }
        // Has the library write frame `frame` of the texture into m_Frame.
        void FetchFrame(ITextureLibrary2* library, int frame)
        {
            library->GetFrame(m_Handle, frame, reinterpret_cast<unsigned long*>(m_Frame));
        }

    private:
        unsigned long m_TexCRC;
        int m_Handle;               // the texture library's id, -1 = none
        // The texture library's GetFrame output: the frame's texture dword, then its UV
        // rect. The draw fills read [1..4] as floats and copy [0] out bitwise.
        float m_Frame[5];
        int m_FrameCount;           // the texture library's frame count
        // The "T<n>_flags" dword of a loader nothing calls; zeroed at construction and
        // never read. Its purpose is not known.
        unsigned long m_Flags;
    };

    // One case of a billboard descriptor's bool setter: the hash and the Flags bit it sets
    // or clears. Mask 0 = accepted and ignored (the beam's 0x03503B61 / 0xE2F60EEB /
    // 0x0ABE0402 return 0 at once).
    struct DescriptorFlagBit
    {
        unsigned long Hash;
        unsigned long Mask;
    };

    class CGenericFXObjectBase : public IGenericFx
    {
        // IntegratePool and ApplyFieldsToPool (AppearancePool.cpp) walk the instance
        // list and IntegratePool drops m_LiveInstanceCount on expiry.
        friend void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, const float& dt);
        friend void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);

    public:
        CGenericFXObjectBase(const char* primaryIID, const char* factoryName);
        virtual ~CGenericFXObjectBase() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // CloneNode: each leaf class overrides it with its own clone.
        // The shared node-base compose. The mesh appearance overrides it (compose, then
        // pose its meshes).
        Genresult DACOM_API ComposeNodeTransform(void* unused, const Transform* parent) override;
        // Per-node update: the virtual TickLifetime(dt). CFLBeamAppearance and the three
        // emitters override it.
        Genresult DACOM_API UpdateNode(float dt) override;
        // The per-node draw; this default returns GR_OK. The appearances override it with
        // their draw.
        Genresult DACOM_API DrawOrEnqueue() override { return GR_OK; }
        // The sign bit of the node flags.
        Genresult DACOM_API IsNodeDead() override
        {
            return (Genresult)(m_NodeFlags >> 31);
        }
        // The node flags.
        Genresult DACOM_API GetNodeFlags(unsigned long* out) override
        {
            *out = m_NodeFlags;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override
        {
            m_NodeFlags = flags;
            return GR_OK;
        }
        IDAComponent* DACOM_API GetAttachParent() override { return m_AttachParent; }
        IDAComponent* DACOM_API GetFirstChild() override { return m_FirstChild; }
        IDAComponent* DACOM_API GetPrevSibling() override { return m_PrevSibling; }
        IDAComponent* DACOM_API GetNextSibling() override { return m_NextSibling; }
        // The GetSortKey constant of each node family; LinkNodeTree orders siblings by it.
        enum SortKey : int
        {
            SORT_KEY_APPEARANCE = 0x64,
            SORT_KEY_FIELD = 0xc8,
            SORT_KEY_EMITTER = 0x12c,
            SORT_KEY_FX_NODE = 0x190,
        };
        // One constant per family. There are no family base classes here, so the family tags
        // (m_IsAppearanceNode, m_IsFieldNode, m_IsEmitterNode) select it.
        int DACOM_API GetSortKey() override
        {
            if (m_IsAppearanceNode != 0)
                return SORT_KEY_APPEARANCE;
            if (m_IsFieldNode != 0)
                return SORT_KEY_FIELD;
            if (m_IsEmitterNode != 0)
                return SORT_KEY_EMITTER;
            return SORT_KEY_FX_NODE;
        }
        Genresult DACOM_API SetNodeTransform(unsigned long index, const Transform* source) override;
        Genresult DACOM_API GetNodeTransform(unsigned long index, Transform** outSlot) override;
        // m_Age += dt; sets NODE_FLAG_LIFETIME_OVER once m_Age > m_Duration (strictly).
        Genresult DACOM_API TickLifetime(float dt) override;
        Genresult DACOM_API SetParent(IDAComponent* parent) override
        {
            m_AttachParent = parent;
            return GR_OK;
        }
        Genresult DACOM_API SetFirstChild(IDAComponent* child) override
        {
            m_FirstChild = child;
            return GR_OK;
        }
        Genresult DACOM_API SetPrevSibling(IDAComponent* prev) override
        {
            m_PrevSibling = prev;
            return GR_OK;
        }
        Genresult DACOM_API SetNextSibling(IDAComponent* next) override
        {
            m_NextSibling = next;
            return GR_OK;
        }
        // Get / set of m_AppearanceOuterTime, m_Age and m_Duration; see the block comment
        // in IGenericFx (AlchemyInternal.h).
        Genresult DACOM_API GetNodeOuterTime(float* out) override
        {
            *out = m_AppearanceOuterTime;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeOuterTime(float outerTime) override
        {
            m_AppearanceOuterTime = outerTime;
            return GR_OK;
        }
        Genresult DACOM_API GetNodeAge(float* out) override
        {
            *out = m_Age;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeAge(float age) override
        {
            m_Age = age;
            return GR_OK;
        }

        // Declared at the end of IGenericFx.
        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        Genresult DACOM_API GetSubtreeDuration(float* outSeconds) override
        {
            *outSeconds = m_Duration;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeDuration(float value) override
        {
            m_Duration = value;
            return GR_OK;
        }
        // The factory name.
        const char* DACOM_API GetFXFactoryName() override { return m_PropertySet->GetNodeClassName().Buffer; }
        // Forwarded to the property set (Node_Name hash, buffer, assign). The name belongs to the shared set, so a clone renames its
        // archetype too.
        Genresult DACOM_API GetInstanceNameHash(unsigned long* out) override
        {
            return m_PropertySet->GetInstanceNameHash(out);
        }
        Genresult DACOM_API GetInstanceName(const char** out) override
        {
            return m_PropertySet->GetInstanceName(out);
        }
        Genresult DACOM_API SetInstanceName(const char* name) override
        {
            return m_PropertySet->SetInstanceName(name);
        }
        // The property set, AddRef'd.
        Genresult DACOM_API GetPropertySet(IFxNodePropertySet** out) override
        {
            *out = m_PropertySet;
            m_PropertySet->AddRef();
            return GR_OK;
        }
        Genresult DACOM_API GetNodeLODInput(float* out) override
        {
            *out = m_LODInput;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeLODInput(float lodInput) override
        {
            m_LODInput = lodInput;
            return GR_OK;
        }
        // For every node that has no sphere: GR_NOT_IMPLEMENTED, nothing written. Every
        // appearance overrides it.
        Genresult DACOM_API GetBoundingSphere(float* /*OutSphere*/) override
        {
            return GR_NOT_IMPLEMENTED;
        }
        // The family tags.
        Genresult DACOM_API GetIsAppearance(unsigned char* out) override
        {
            *out = m_IsAppearanceNode;
            return GR_OK;
        }
        Genresult DACOM_API GetIsEmitter(unsigned char* out) override
        {
            *out = m_IsEmitterNode;
            return GR_OK;
        }
        Genresult DACOM_API GetIsField(unsigned char* out) override
        {
            *out = m_IsFieldNode;
            return GR_OK;
        }
        Genresult DACOM_API EndField() override { return GR_OK; }
        Genresult DACOM_API FillBatchedGeometry() override { return GR_OK; }
        // Batch begin / end-and-draw. The four batched appearance kinds override them. Every
        // other appearance reaches these defaults, which return GR_OK with no side effect,
        // as FillBatchedGeometry's default above does.
        Genresult DACOM_API BeginBatchedDraw(unsigned long /*Verts*/,
                                             unsigned long /*Indices*/) override
        {
            return GR_OK;
        }
        Genresult DACOM_API EndBatchedDraw() override { return GR_OK; }
        // Every original body returns GR_NOT_IMPLEMENTED.
        Genresult DACOM_API Pad42() override { return GR_NOT_IMPLEMENTED; }
        // Removes field from the field array; the original's erase is broken (see the
        // definition).
        Genresult DACOM_API RemoveField(IDAComponent* field) override;
        // Begins every associated field.
        Genresult DACOM_API BeginFields() override;
        // Will a particle spawned with (spawn, age, duration) survive this frame's fields?
        Genresult DACOM_API TestParticleSpawn(const ParticleSpawn* spawn, float age, float duration) override;
        // The spawn. Every appearance has its own body and overrides it; this default
        // spawns nothing.
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* /*Spawn*/, float /*Age*/,
                                          float /*Duration*/) override
        {
            return GR_OK;
        }
        // Ends every associated field (EndField).
        Genresult DACOM_API EndFields() override;
        // Increment / decrement m_EmitterRefCount. In the original only appearances have
        // these methods.
        Genresult DACOM_API AddEmitterRef() override
        {
            ++m_EmitterRefCount;
            return GR_OK;
        }
        Genresult DACOM_API ReleaseEmitterRef() override
        {
            --m_EmitterRefCount;
            return GR_OK;
        }

        Genresult DACOM_API GetLiveInstanceCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API SetLiveInstanceCount(unsigned long count) override
        {
            m_LiveInstanceCount = count;
            return GR_OK;
        }

        // The node's property set. Never null once the node went through InitializeFromFactory or InitNodeFromArchetype. The property
        // protocol is the set's (IFxNodePropertySet, NodePropertySet.h); each node class's
        // CreatePropertySet builds its own set class.
        CFXNodePropertySet* NodePropertySet() const { return m_PropertySet; }

        // Called by every node factory after construction: create this class's property
        // set (CreatePropertySet), give it the class name (the creation descriptor's
        // InterfaceName, hashed), then m_Duration = the set's life span. A null descriptor
        // FDUMPs "you should set DACOMDESC for create FxNode" and skips the name.
        Genresult InitializeFromFactory(const ComponentDesc* desc);

        // One slot; last wins. No emit.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;

        // AddRef, insert at the end of the field array, Release. A null field is stored
        // too. BeginFields walks every entry.
        Genresult DACOM_API AssociateField(IDAComponent* field) override;

        IDAComponent* DACOM_API GetAssociatedField() override;
        Genresult DACOM_API GetAssociatedFieldCount(unsigned long* out) override
        {
            *out = m_FieldCount;
            return GR_OK;
        }
        Genresult DACOM_API GetAssociatedFieldAt(unsigned long index, IDAComponent** out) override;
        // The field-update loops borrow an array entry directly.
        unsigned long BorrowAssociatedFieldCount() const { return m_FieldCount; }
        // The shift-erase ApplyFieldsToPool uses when a field's IsNodeDead reports it
        // dead. Not part of IGenericFx.
        IDAComponent** EraseAssociatedField(IDAComponent** position);
        // The field list assignment of InitAppearanceFromArchetype (a vector<ComPtr>
        // assignment in the original).
        void CopyAssociatedFieldsFrom(CGenericFXObjectBase* source);
        const CAppearanceRampDescriptor* DACOM_API GetAppearanceRampDescriptor() override
        {
            return m_Descriptor;
        }

        // The same storage as Get/SetNodeOuterTime.
        float DACOM_API GetAppearanceOuterTime() override { return m_AppearanceOuterTime; }
        Genresult DACOM_API SetAppearanceOuterTime(float time) override
        {
            m_AppearanceOuterTime = time;
            return GR_OK;
        }

        // The billboard blend pair is the constant {D3DBLEND_SRCALPHA, D3DBLEND_ONE} every
        // descriptor builder writes; no property overrides it.

        // The field leaves (Fields.h) override these; CFLBeamField keeps the
        // no-op, as retail's does.
        void DACOM_API BeginField(IDAComponent* /*Appearance*/) override {}
        void DACOM_API ApplyFieldToVel(float* /*PosVel6*/, float* /*Age*/) override {}

        // Read-only head of this instance's particle list.
        const PooledParticle* GetFirstInstanceParticle() const { return m_InstanceListHead; }

        void SetBatchPrev(IGenericFx* value) { m_BatchPrev = value; }

    private:
        // The batch-list links (prev, next) the batch list writes and walks. See BatchList
        // (AlDrawContext.h).
        IGenericFx* m_BatchPrev = nullptr;
    public:
        IGenericFx* BatchNext = nullptr;

        // The node-base half of every class's archetype copy: m_Duration = the archetype's
        // Node_LifeSpan; the own property set is Released and the archetype's copied and
        // AddRef'd, so the clone shares the archetype's property set. The billboard set
        // cache (m_Descriptor) follows it, as every appearance clone constructor copies it.
        void InitNodeFromArchetype(CGenericFXObjectBase* archetype);

        // The appearance copy base all eight appearance clones call: InitNodeFromArchetype,
        // then the field list assigned from the archetype's (CopyAssociatedFieldsFrom).
        void InitAppearanceFromArchetype(CGenericFXObjectBase* archetype);

        // Shared by every node class: *out = GeneralInverse(other's composed transform) *
        // this node's composed transform, i.e. this node expressed in other's space;
        // other's GetNodeTransform(0) is called. Not part of IGenericFx: every known caller
        // (the emitter body, the gravity field's Begin, ...) calls it directly.
        Genresult ComputeRelativeTransform(IDAComponent* other, Transform* out);

        // The property set's Node_Transform (the set constructor's default
        // CFXAnimatedTransform, filled in place by ReadAnimatedTransform when the .ale has
        // the property). No reference is added.
        virtual IAnimatedTransform* FindNodeAnimatedTransform() const { return m_PropertySet->GetTransform(); }

    protected:
        // Create this class's property set. The base body is CFLBeamField's (a base set);
        // every other class, FxNode included, overrides it with its own creator.
        virtual void CreatePropertySet();
        // Store a freshly created set the way every creator does (Release the old one,
        // store and AddRef the new, Release the creation reference) and cache it
        // (OnPropertySetChanged).
        void AdoptPropertySet(CFXNodePropertySet* set);
        // Updates the typed pointer a leaf keeps next to m_PropertySet; called whenever
        // m_PropertySet changes.
        virtual void OnPropertySetChanged();

        // The particle list is m_InstanceListHead / m_InstanceListTail / the leaf's pool /
        // m_LiveInstanceCount. These helpers are the list operations the four billboard
        // appearances (basic, rect, perp, oriented) share; the original compiles a copy
        // per class.
        //
        // SpawnListParticle returns the new particle (the list tail) so perp can seed its
        // axis.
        PooledParticle* SpawnListParticle(AppearancePool* pool, const ParticleSpawn* spawn, const float& age,
                                           const float& duration);
        PooledParticle* EraseListParticle(AppearancePool* pool, PooledParticle* particle);
        void EvictOldestListParticle(AppearancePool* pool);

        void ReleaseAssociatedFields();
        void DestroyListAppearance(AppearancePool* pool);
        void ReleaseRectFields();
        void DetachRectList();
        void ReleaseRectPropertySet();
        unsigned long ResolveLiveInstanceCount() const;

        unsigned long m_RefCount;

        // The node flags, zero at construction:
        //   NODE_FLAG_LIFETIME_OVER -- set by TickLifetime once m_Age > m_Duration,
        //   NODE_FLAG_SKIP_NODE_ANIM -- skip the Node_Transform animation (read by
        //          ComposeNodeTransform),
        //   NODE_FLAG_LOCAL_XFORM_SET -- the local transform was set from outside
        //          (SetNodeTransform index 1),
        //   NODE_FLAG_WORLD_XFORM_SET -- the world transform was set from outside
        //          (SetNodeTransform index 0); the next compose clears it and keeps the value.
        // NODE_FLAG_DEAD, the sign bit, means "dead" (IsNodeDead); the emitter body tests it
        // on itself.
        unsigned long m_NodeFlags;

        const char* m_PrimaryIID;
        const char* m_FactoryName;
        // One pointer holding one reference. Null until InitializeFromFactory or
        // InitNodeFromArchetype.
        CFXNodePropertySet* m_PropertySet;
        IDAComponent* m_AssociatedAppearance;
        IDAComponent** m_AssociatedFields;
        unsigned long m_FieldCount;
        unsigned long m_FieldCapacity;
        IDAComponent* m_AttachParent;
        IDAComponent* m_FirstChild;
        IDAComponent* m_PrevSibling;
        IDAComponent* m_NextSibling;
        unsigned long m_LiveInstanceCount;

        // The raw (local) transform, identity at construction. The compose overwrites it
        // with the evaluated Node_Transform while NODE_FLAG_LOCAL_XFORM_SET is clear;
        // SetNodeTransform(1) sets it and the flag.
        Transform m_NodeLocalXform;
        // The composed (world) transform, identity at construction. Written by
        // ComposeNodeTransform and by SetNodeTransform(0); read through GetNodeTransform(0)
        // and by every emitter / appearance / bounds consumer.
        Transform m_NodeWorldXform;

        // 1.0f at construction; GetNodeLODInput / SetNodeLODInput.
        float m_LODInput;
        // The family tags, zero at construction; one of them is set (see
        // IGenericFx::GetIsAppearance). The appearance and field tags are set in this
        // class's constructor from m_PrimaryIID (the original sets them in the shared
        // appearance initialisation and in each field constructor); CFXEmitterBase sets
        // m_IsEmitterNode.
        unsigned char m_IsAppearanceNode;
        unsigned char m_IsEmitterNode;
        unsigned char m_IsFieldNode;
        // How many emitters feed this appearance (AddEmitterRef / ReleaseEmitterRef). Zero
        // at construction like the rest of the appearance members.
        long m_EmitterRefCount;

        // This instance's own live-particle list, threaded through PooledParticle::Next/Prev;
        // separate from the pool's own used/free links.
        PooledParticle* m_InstanceListHead;
        PooledParticle* m_InstanceListTail;

        // The constructor seeds m_Age = 0 and m_Duration = 100.0f; InitializeFromFactory /
        // InitNodeFromArchetype then copy Node_LifeSpan (default 3.0f) into m_Duration.
        float m_Age;
        float m_Duration;

        // The ramp Eval outer time every property evaluation passes (the emitter
        // properties, the compose, the mesh pose). Zero at construction; written by
        // SetNodeOuterTime, which the effect calls on every node.
        float m_AppearanceOuterTime;

        // The appearance's texture state, released in every appearance destructor. It lives
        // on the shared base here; a node that never resolves a texture keeps handle -1,
        // for which ReleaseHandle is a no-op.
        FXTextureWrapper m_Texture;

        // The billboard set, i.e. m_PropertySet typed, for
        // the six billboard appearances; nullptr for every other node. Set by
        // OnPropertySetChanged of those six leaves.
        CAppearanceRampDescriptor* m_Descriptor;
    };

    // FxNode. A plain node has no field/emitter/appearance behaviour, so every inherited
    // hook is the original's. (The "FxNodePropertySet" component is not a node: its
    // factory builds FxNode's own property set, CFXNodeOwnPropertySet; see
    // ComponentFactory.cpp.)
    class CFXNode final : public CGenericFXObjectBase
    {
    public:
        CFXNode(const char* primaryIID, const char* factoryName)
            : CGenericFXObjectBase(primaryIID, factoryName)
        {
        }

        int DACOM_API GetSortKey() override { return SORT_KEY_FX_NODE; }

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        // A new CFXNodeOwnPropertySet, then the adoption tail (AdoptPropertySet).
        void CreatePropertySet() override;
    };

} // namespace AlchemyImpl
