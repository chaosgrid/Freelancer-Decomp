// Internal types of the effects module: particle pools and draw context, the particle vertex,
// node property sets and their interfaces, the ALE file chunk, IGenericFx (the node interface
// of emitters, fields and appearances), the keyed ramp interfaces, and effect node records.
//
// The cross-DLL contracts are in src/include/Alchemy/Alchemy.h.
//
// Retail: alchemy.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Alchemy/Alchemy.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"

#include <cstddef>
#include <cstdint>
#include <list>

namespace AlchemyImpl
{
    // Declared at global scope in src/include/Alchemy/Alchemy.h so that DALib's exported
    // ::IAlchemy* / ::IFxRuntime* / ::IFxEffectLibrary* mean the same type as these.
    using ::ALERec16;
    using ::ALERec8;
    using ::IFxEffectArchetype;
    using ::IAlchemy;
    using ::IFxRuntime;
    using ::IFxEffectLibrary;
    using ::IFxEffect;

    // The descriptor CFXEffectLibrary::CreateEffect hands IFxEffect::Initialize: Size is 8,
    // InterfaceName is "FxEffect"; Initialize reads the members without testing either.
    struct FXEffectCreateDesc : ComponentDesc
    {
        IFxEffectArchetype* Archetype;
        IDAComponent* RootParent;
    };

    struct IGenericFx;
    class CGenericFXObjectBase;
}

namespace AlchemyImpl
{
    struct IAnimatedTransform;
    struct INestedSingleRamp;
    struct IRampColorRamp;
    struct IRampSingle;
    struct IRampColor;
    struct IFxAnimatedSingle;
}

namespace AlchemyImpl
{
    // An owning interface reference: AddRef when made from a non-null pointer or copied, Release
    // on Reset and on destruction. Not assignable.
    template <typename InterfaceType>
    struct ComReference
    {
        ComReference() : Pointer(nullptr) {}
        explicit ComReference(InterfaceType* value) : Pointer(value)
        {
            if (Pointer != nullptr)
                Pointer->AddRef();
        }
        ComReference(const ComReference& other) : ComReference(other.Pointer) {}
        ~ComReference() { Reset(); }
        ComReference& operator=(const ComReference&) = delete;

        void Reset()
        {
            if (Pointer != nullptr)
            {
                Pointer->Release();
                Pointer = nullptr;
            }
        }

        InterfaceType* Pointer;
    };

    // The owner of a library's heap map while the map is torn down: on destruction a storage
    // pointer that is still set is cleared and handed to Owner::DestroyMapStorage.
    template <typename Owner, typename Map>
    struct MapStorageOwner
    {
        MapStorageOwner(Owner* inOwner, Map* inStorage) : OwningObject(inOwner), Storage(inStorage) {}
        ~MapStorageOwner() noexcept(false)
        {
            if (Storage != nullptr)
            {
                Map* current = Storage;
                Storage = nullptr;
                OwningObject->DestroyMapStorage(current);
            }
        }
        MapStorageOwner(const MapStorageOwner&) = delete;
        MapStorageOwner& operator=(const MapStorageOwner&) = delete;

        Owner* OwningObject;
        Map* Storage;
    };

    // Runs a member function of the owner on destruction unless Dismiss was called.
    template <typename OwnerType>
    struct MemberCleanup
    {
        OwnerType* Owner;
        void (OwnerType::*Action)();
        bool Active;

        MemberCleanup(OwnerType* inOwner, void (OwnerType::*inAction)())
            : Owner(inOwner), Action(inAction), Active(true) {}
        ~MemberCleanup() noexcept(false)
        {
            if (Active)
                (Owner->*Action)();
        }
        void Dismiss() { Active = false; }
        MemberCleanup(const MemberCleanup&) = delete;
        MemberCleanup& operator=(const MemberCleanup&) = delete;
    };
}

// NodePropertySet.h includes this header and needs the declarations above.
#include "NodePropertySet.h"

namespace AlchemyImpl
{
    // The six billboard appearance sets (basic, rect, perp, oriented, dust, beam) share
    // CAppearanceRampDescriptor. Each class maps its own hashes onto its fields
    // (FXBillboardAppearance.cpp; SizeRamp is BasicApp_Alpha in the basic set, LocalTransform
    // is used by oriented and beam); the ramp kinds differ per class.
    // CAppearanceRampDescriptor::Flags: the bits the bool properties of the six billboard
    // classes set (the flag tables of FXBillboardAppearance.cpp); the names are the property
    // names. A bit is only meaningful in the classes whose table lists it.
    enum AppearanceFlag : unsigned long
    {
        APP_FLAG_TRI_TEXTURE = 0x1,                  // BasicApp_TriTexture (basic)
        APP_FLAG_CENTER_ON_POS = 0x1,                 // RectApp_CenterOnPos (rect)
        APP_FLAG_QUAD_TEXTURE = 0x2,                 // BasicApp_QuadTexture (basic, beam)
        APP_FLAG_MOTION_BLUR = 0x4,                  // BasicApp_MotionBlur (basic, rect)
        APP_FLAG_USE_COMMON_TEX_FRAME = 0x8,           // BasicApp_UseCommonTexFrame
        APP_FLAG_VIEWING_ANGLE_FADE = 0x10,           // RectApp_ViewingAngleFade (rect, perp)
        APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE = 0x40,   // RectApp_ViewingAngleFade (oriented)
        APP_FLAG_BEAM_DUPE_FIRST_PARTICLE = 0x100,     // BeamApp_DupeFirstParticle
        APP_FLAG_BEAM_DISABLE_PLACE_HOLDER = 0x200,    // BeamApp_DisablePlaceHolder
        APP_FLAG_BEAM_LINE_APPEARANCE = 0x400,        // BeamApp_LineAppearance
        APP_FLAG_FLIP_TEX_U = 0x1000,                 // BasicApp_FlipTexU
        APP_FLAG_FLIP_TEX_V = 0x2000                  // BasicApp_FlipTexV
    };

    // CFXParticleAppearancePropertySet::m_Flags.
    enum ParticleAppearanceFlag : unsigned long
    {
        PARTICLE_FLAG_USE_DYNAMIC_ROTATION = 0x1, // ParticleApp_UseDynamicRotation
        PARTICLE_FLAG_SMOOTH_ROTATION = 0x2      // ParticleApp_SmoothRotation
    };

    class CAppearanceRampDescriptor : public CFXAppearancePropertySet
    {
    public:
        CAppearanceRampDescriptor();
        ~CAppearanceRampDescriptor() override;

        unsigned long Flags;
        // BasicApp_TexName: the set stores only DACOM_CRC::GetCRC32(name) (in all six
        // billboard sets); the getter hands out "???".
        unsigned long TextureCRC;
        // BasicApp_BlendInfo: {5, 2} (D3DBLEND_SRCALPHA, D3DBLEND_ONE) from every
        // builder; no property overrides it.
        unsigned long BlendInfo[2];
        INestedSingleRamp* SizeRamp;
        IRampColorRamp* ColorRamp;
        INestedSingleRamp* PrimarySizeRamp;
        INestedSingleRamp* TexFrameRamp;
        INestedSingleRamp* AxisOverrideRamp;
        INestedSingleRamp* FrameRamp;
        INestedSingleRamp* CommonTexFrameRamp;
        IAnimatedTransform* LocalTransform;
    };

    // CFXParticleAppearance's set: two hashed strings that start as "", ParticleApp_LifeName
    // and ParticleApp_DeathName, and the flags, zero at first: ParticleApp_UseDynamicRotation
    // bit 0, ParticleApp_SmoothRotation bit 1.
    class CFXParticleAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXParticleAppearancePropertySet();

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

    public:
        const FXHashedName& GetLifeName() const { return m_LifeName; }
        const FXHashedName& GetDeathName() const { return m_DeathName; }
        unsigned long GetFlags() const { return m_Flags; }

    private:
        FXHashedName m_LifeName;
        FXHashedName m_DeathName;
        unsigned long m_Flags;
    };

    // CFXMeshAppearance's set: MeshApp_MeshId (int, 0), MeshApp_MeshName (hashed string, ""),
    // MeshApp_UseParticleTransform (byte, 0) and MeshApp_ParticleTransform (a default
    // FxAnimatedTransform).
    class CFXMeshAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXMeshAppearancePropertySet();
        ~CFXMeshAppearancePropertySet() override;

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        unsigned long MeshID;
        FXHashedName MeshName;
        unsigned char UseParticleTransform;
        IAnimatedTransform* ParticleTransform;
    };

    // Owning effect record: its node reference has observable copy/assignment calls.
    struct FXEffectNodeRec
    {
        IDAComponent* Node;
        // The archetype rec16's first dword (ALERec16::a). 0 = node made through
        // IAlchemy::CreateNodeByHash, non-zero = "FxNode" group. CFXEffectObject::Initialize
        // gates the child-duration pass on Kind == 1.
        unsigned long Kind;
        unsigned long ID;
        unsigned long Parent;

        FXEffectNodeRec(IDAComponent* initialNode, unsigned long initialKind,
                         unsigned long initialID, unsigned long initialParent)
            : Node(initialNode)
        {
            // The reference is stored before the AddRef.
            if (Node != nullptr)
                Node->AddRef();
            Kind = initialKind;
            ID = initialID;
            Parent = initialParent;
        }

        FXEffectNodeRec(const FXEffectNodeRec& other) : Node(other.Node)
        {
            // The scalar fields are read after the AddRef call.
            if (Node != nullptr)
                Node->AddRef();
            Kind = other.Kind;
            ID = other.ID;
            Parent = other.Parent;
        }

        FXEffectNodeRec& operator=(const FXEffectNodeRec& other)
        {
            // As in the original: no self-assignment guard, and release before acquire.
            if (Node != nullptr)
            {
                Node->Release();
                Node = nullptr;
            }
            Node = other.Node;
            if (Node != nullptr)
                Node->AddRef();
            Kind = other.Kind;
            ID = other.ID;
            Parent = other.Parent;
            return *this;
        }

        ~FXEffectNodeRec() noexcept(false)
        {
            // Cleared only after Release returns.
            if (Node != nullptr)
            {
                Node->Release();
                Node = nullptr;
            }
        }
    };

    // No QI: the caller supplies its live FileSystem interface.
    struct ALEChunk
    {
    public:
        void SetFilesys(IFileSystem* value) { m_Filesys = value; }

    private:
        IFileSystem* m_Filesys;
        unsigned long m_Handle;

    public:
        ALEChunk() : m_Filesys(nullptr), m_Handle(0xFFFFFFFF) {}
        ~ALEChunk() { CloseChunk(); }

        int OpenNode(const char* name);

        void CreateNode(const char* name);

        bool OpenChunk(IFileSystem* fs, const char* name, unsigned char write);

        void CloseChunk();

        int ReadBytes(void* buffer, unsigned long size);

        int WriteBytes(const void* buffer, unsigned long size);

        // uint16 length + bytes; odd length gets 1 pad byte. < 0 on failure.
        int ReadString(char* buffer, unsigned long maxChars);

        // uint16 (strlen+1 or 0) + bytes + odd pad.
        int WriteString(const char* text);
    };

    // IGenericFx::GetNodeFlags / SetNodeFlags (the node flags).
    enum FXNodeFlag : unsigned long
    {
        NODE_FLAG_LIFETIME_OVER = 0x1,   // TickLifetime: age > duration
        NODE_FLAG_SKIP_NODE_ANIM = 0x2,   // skip the Node_Transform animation in the compose
        NODE_FLAG_LOCAL_XFORM_SET = 0x4,  // the raw transform was set from outside
        NODE_FLAG_WORLD_XFORM_SET = 0x8,  // the composed transform was set from outside
        NODE_FLAG_DEAD = 0x80000000    // IsNodeDead
    };

    // The start values of one particle, as an emitter hands them to its appearance.
    struct ParticleSpawn
    {
        Vector Pos;
        Vector Vel;
    };

    // The node interface (IFxNode) returned by QI. The property protocol (IFxNodePropertySet,
    // reached through GetPropertySet) is not on this interface: see CFXNodePropertySet
    // (NodePropertySet.h) and CGenericFXObjectBase's GetProp* / SetProp* (GenericFXObjectBase.h).
    struct IGenericFx : IDAComponent
    {
        // Clone this node: a new object of the class, the class's copy base and the class's
        // set cache. The property set is shared with this node, not created. Caller: the
        // node library's CreateByHash.
        virtual Genresult DACOM_API CloneNode(IDAComponent** out) = 0;
        // The node-transform compose: the shared node-base body or a class override (the
        // mesh). The callers, CAlchemy::ComposeNodeTransforms and
        // PropagateNodeChainTransform, pass (a, &g_NodeWalkXform); the shared body never
        // reads the first argument.
        virtual Genresult DACOM_API ComposeNodeTransform(void* unused,
                                                         const Transform* parent) = 0;
        // The per-node update. The shared default is TickLifetime. Overrides: the mesh,
        // CFLBeamAppearance, and the cone, cube and sphere emitters (each ends in the shared
        // emitter body). Caller: CAlchemy::UpdateNodes, every frame from IFxEffect::Update.
        virtual Genresult DACOM_API UpdateNode(float dt) = 0;
        // The per-node draw (CAlchemy::DrawNodes). The shared default returns 0; each
        // appearance has its own draw, and the particle appearance's returns 0.
        virtual Genresult DACOM_API DrawOrEnqueue() = 0;
        // The sign bit of the node flags, i.e. "this node is dead". Identical on every node
        // class. Callers test the low byte of the result: the effect walks skip a dead node,
        // the emitter body drops a dead appearance.
        virtual Genresult DACOM_API IsNodeDead() = 0;
        // The node flags. CAlchemy's update walk reads bit 0 (lifetime expired) through it.
        virtual Genresult DACOM_API GetNodeFlags(unsigned long* out) = 0;
        // The emitters override it: when the new flags are negative they first tell a bound
        // appearance to drop its emitter count (ReleaseEmitterRef).
        virtual Genresult DACOM_API SetNodeFlags(unsigned long flags) = 0;
        virtual IDAComponent* DACOM_API GetAttachParent() = 0;
        virtual IDAComponent* DACOM_API GetFirstChild() = 0;
        virtual IDAComponent* DACOM_API GetPrevSibling() = 0;
        virtual IDAComponent* DACOM_API GetNextSibling() = 0;
        virtual int DACOM_API GetSortKey() = 0;
        // The node-transform cache accessors, shared node-base bodies:
        //   index 0 = the composed world transform (set ORs NODE_FLAG_WORLD_XFORM_SET, which
        //             makes the next compose keep it instead of recomputing),
        //   index 1 = the raw local transform (set ORs NODE_FLAG_LOCAL_XFORM_SET),
        //   any other index -> 0xfffffffe, nothing written.
        // The setter copies 12 floats in; the getter hands out the slot's address.
        virtual Genresult DACOM_API SetNodeTransform(unsigned long index,
                                                     const Transform* source) = 0;
        virtual Genresult DACOM_API GetNodeTransform(unsigned long index,
                                                     Transform** outSlot) = 0;
        // Shared by every node class: age += dt; flag bit 0 once age > duration, strictly.
        // It belongs to the node sub-object, which the port folds into this interface; at
        // this position the original's outer interface has
        // CGenericFXObjectBase::ComputeRelativeTransform. Nothing outside a node calls it
        // through the interface.
        virtual Genresult DACOM_API TickLifetime(float dt) = 0;
        virtual Genresult DACOM_API SetParent(IDAComponent* parent) = 0;
        virtual Genresult DACOM_API SetFirstChild(IDAComponent* child) = 0;
        virtual Genresult DACOM_API SetPrevSibling(IDAComponent* prev) = 0;
        virtual Genresult DACOM_API SetNextSibling(IDAComponent* next) = 0;
        // Three float get/set pairs on the node block, identical on every node class: the
        // ramp "outer" time every property evaluation passes first, the age and the
        // duration. The setters take the float by value; CFXEffectObject's SetOuterTime,
        // SetAge and SetLODInput forward their value to every node (SetNodeOuterTime,
        // SetNodeAge, SetNodeLODInput).
        virtual Genresult DACOM_API GetNodeOuterTime(float* out) = 0;
        virtual Genresult DACOM_API SetNodeOuterTime(float outerTime) = 0;
        virtual Genresult DACOM_API GetNodeAge(float* out) = 0;
        virtual Genresult DACOM_API SetNodeAge(float age) = 0;
        // The node's duration. Both callers pass one out-argument and read it afterwards.
        virtual Genresult DACOM_API GetSubtreeDuration(float* outSeconds) = 0;
        // Stores the duration. Callers pass FLT_MAX (CAlchemy::BindInitFXNode) or the
        // accumulator of the GetSubtreeDuration loop (CFXEffectObject::Initialize).
        virtual Genresult DACOM_API SetNodeDuration(float value) = 0;
        // The factory name of the node's property set. The beam fill compares it against
        // "CFLBeamField".
        virtual const char* DACOM_API GetFXFactoryName() = 0;
        // The node's instance name. Every node class forwards them to its property set.
        // Readers: FindNode (GetInstanceNameHash) and the node library's Insert
        // (GetInstanceName).
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetInstanceName(const char** out) = 0;
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;
        // The node's property set (the set's outer), AddRef'd. The same body in all fifteen
        // node classes. Callers: the .ale reader and writer.
        virtual Genresult DACOM_API GetPropertySet(IFxNodePropertySet** out) = 0;
        // A float of the node block, 1.0 after the node-base initialisation. The only known
        // reader is the emitter body, which evaluates Emitter_LODCurve at (outer time, this
        // value), hence the name. The setter is reached from IFxEffect::SetLODInput.
        virtual Genresult DACOM_API GetNodeLODInput(float* out) = 0;
        virtual Genresult DACOM_API SetNodeLODInput(float lodInput) = 0;
        // Writes the sphere as four floats: centre x, y, z, then the radius. Every appearance
        // body writes all four; CFXEffectObject merges the spheres of its nodes.
        virtual Genresult DACOM_API GetBoundingSphere(float* outSphere) = 0;
        // "Is an appearance / emitter / field": three bytes of the node block. The node-base
        // initialisation zeroes all three; the shared appearance init, the three emitter
        // constructors and the seven field constructors each set one. IFxEffect::IsFinished
        // and DestroyNodes select them with the flag bits 4/1/2.
        virtual Genresult DACOM_API GetIsAppearance(unsigned char* out) = 0;
        virtual Genresult DACOM_API GetIsEmitter(unsigned char* out) = 0;
        virtual Genresult DACOM_API GetIsField(unsigned char* out) = 0;
        virtual Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) = 0;
        // On a field: the closing call of a field pass, after BeginField and the
        // per-particle ApplyFieldToVel. Every field's body returns 0 (gravity, air, radial,
        // beam field). Callers: EndFields and the appearances' field walks.
        virtual Genresult DACOM_API EndField() = 0;
        // On an appearance: fill this appearance's particles into the draw context the batch
        // flush (FlushAppearanceBatches) has already begun; called for every appearance in a
        // batch list, between the head's BeginBatchedDraw and EndBatchedDraw.
        // CFXBasicAppearance increments g_DrawCounters[3], then picks one of two fills by
        // APP_FLAG_QUAD_TEXTURE.
        virtual Genresult DACOM_API FillBatchedGeometry() = 0;
        // On an appearance all eight bodies return GR_NOT_IMPLEMENTED and alchemy.dll has no
        // caller. Its purpose is not known.
        virtual Genresult DACOM_API Pad42() = 0;
        virtual Genresult DACOM_API AssociateField(IDAComponent* field) = 0;
        // Erase one entry of the associated-field vector.
        virtual Genresult DACOM_API RemoveField(IDAComponent* field) = 0;
        // On every appearance: BeginField on every associated field. Bracketed with
        // EndFields around the emitter's spawn loop.
        virtual Genresult DACOM_API BeginFields() = 0;
        // The emitter samplers call it with the same (spawn, age, duration) they then pass
        // to SpawnParticle, and skip SpawnParticle when it returns negative.
        virtual Genresult DACOM_API TestParticleSpawn(const ParticleSpawn* spawn, float age,
                                                      float duration) = 0;
        // The spawn. age and duration land in the particle record, so the caller can seed a
        // non-zero initial age.
        virtual Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age,
                                                  float duration) = 0;
        // The closing half of the BeginFields pass: EndField on every associated field.
        virtual Genresult DACOM_API EndFields() = 0;
        // Increment / decrement the appearance's emitter count, identical on all eight
        // appearance classes. The emitter increments it when it binds the appearance
        // (AssociateAppearance) and decrements it when the emitter dies (SetNodeFlags); the
        // appearance update only lets the appearance expire once this count and its
        // particle list are both empty.
        virtual Genresult DACOM_API AddEmitterRef() = 0;
        virtual Genresult DACOM_API ReleaseEmitterRef() = 0;
        virtual Genresult DACOM_API GetLiveInstanceCount(unsigned long* out) = 0;
        // Each appearance has its own body.
        virtual Genresult DACOM_API GetQueuedVertCount(unsigned long* out) = 0;
        // Each appearance has its own body.
        virtual Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) = 0;
        // The associated fields: count and indexed getter. On success the getter writes the
        // field and AddRefs it; an invalid index reports -1 without changing out.
        virtual Genresult DACOM_API GetAssociatedFieldCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetAssociatedFieldAt(unsigned long index,
                                                        IDAComponent** out) = 0;
        // The original has no setter for the live instance count on this interface.
        virtual Genresult DACOM_API SetLiveInstanceCount(unsigned long count) = 0;
        // In the original a field's Begin sits where this interface has AssociateAppearance;
        // here it has a method of its own. appearance is the appearance whose particles this
        // field is about to act on. The Begin bodies that need a transform (gravity, air, radial,
        // collide) take this field's transform relative to it through
        // CGenericFXObjectBase::ComputeRelativeTransform.
        virtual void DACOM_API BeginField(IDAComponent* appearance) = 0;
        // The per-particle apply of a field pass, with the particle's position and velocity
        // (six floats) and its age. In the original it sits where this interface has
        // FillBatchedGeometry.
        virtual void DACOM_API ApplyFieldToVel(float* posVel6, float* age) = 0;
        virtual IDAComponent* DACOM_API GetAssociatedField() = 0;
        // Not in the original interface: the billboard property set the draws read, the
        // node's shared CAppearanceRampDescriptor. Only the six billboard appearances have
        // one; every other node returns nullptr. No reference is added.
        virtual const CAppearanceRampDescriptor* DACOM_API GetAppearanceRampDescriptor() = 0;

        // Not in the original interface: the "OuterTime" every appearance ramp Eval passes
        // first; the same storage as Get/SetNodeOuterTime.
        virtual float DACOM_API GetAppearanceOuterTime() = 0;
        virtual Genresult DACOM_API SetAppearanceOuterTime(float time) = 0;

        // The original has this method, with three bodies, but where it sits in the
        // interface is not known; the position here is arbitrary.
        virtual Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                            float duration) = 0;

        // In the original these sit on the four batched appearances (basic, rect, perp,
        // beam) at the positions where emitters and fields have AssociateAppearance /
        // BeginField, so the appearance meaning is kept here (the order is not an ABI
        // constraint: no retail DLL is loaded). FlushAppearanceBatches calls them on the
        // head of each list: begin with the list's summed vertex and index counts, then
        // FillBatchedGeometry on every member, then end-and-draw.
        // BeginBatchedDraw is AlDrawContext::Begin(4, verts, indices) folded to 0 / -1 in
        // all four bodies. EndBatchedDraw differs per kind.
        virtual Genresult DACOM_API BeginBatchedDraw(unsigned long verts,
                                                     unsigned long indices) = 0;
        virtual Genresult DACOM_API EndBatchedDraw() = 0;
    };

    // ---- Keyed ramps ----------------------------------------------------------------------
    // Five keyed-ramp classes, each with its own key type. Every one embeds the same key
    // container: {Data, LastIndex (count - 1, -1 when empty), Capacity}, holding 8-byte
    // {float Time; T Value} keys sorted by Time; AddKey inserts after keys of equal time.
    //   "FxRampSingle"         IRampSingle          T = float
    //   "FxRampColor"          IRampColor           T = 0x00RRGGBB
    //   "FxRampSingleRamp"     IRampSingleRamp      T = IRampSingle*
    //   "FxRampColorRamp"      IRampColorRamp       T = IRampColor*
    //   "FxAnimatedSingleRamp" IAnimatedSingleRamp  T = IFxAnimatedSingle*
    // The method order is the original's, kept for comparison (no retail DLL is loaded).
    // The float evaluators return the x87 result unrounded (the process runs at 53-bit
    // precision) and callers keep computing on it, so those methods return double. Every
    // method is DACOM_API, since caller and callee are both ours. The concrete classes are
    // in Ramp.h.

    // A keyed float ramp ("FxRampSingle").
    struct IRampSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampSingle* other) = 0;
        virtual int DACOM_API AddKey(float time, const float* value) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // FxRampColor: the FxRampSingle shape with a packed 0x00RRGGBB value (bytes: B, G, R,
    // then a zero top byte).
    struct IRampColor : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampColor* other) = 0;
        virtual int DACOM_API AddKey(float time, const float* rgb) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual float* DACOM_API EvalRGB(float* out, float time) = 0;
        virtual unsigned long DACOM_API EvalPacked(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyRGB(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyRGB(int index, const float* rgb) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual int DACOM_API AddKeyPacked(float time, const unsigned long* packed) = 0;
        virtual Genresult DACOM_API GetKeyPacked(int index, unsigned long* out) = 0;
        virtual Genresult DACOM_API SetKeyPacked(int index,
                                                 const unsigned long* packed) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // The method shape FxRampSingleRamp and FxAnimatedSingleRamp share (a base the original
    // does not name): keys of {float Time; child*}. The two differ only in the child class
    // and in the child method Eval calls (IRampSingle::Eval or IFxAnimatedSingle::Eval).
    // The appearance descriptors hold either kind in the same field (the perp set builds
    // TexFrameRamp and the rect set CommonTexFrameRamp with the same builder), and the draw
    // fills only call Eval on them, so the field type is this base. The child travels as
    // IDAComponent*; each class casts it to its own child type.
    struct INestedSingleRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(INestedSingleRamp* other) = 0;
        virtual int DACOM_API AddKey(float time, IDAComponent* child) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float outerTime, float innerTime) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        // AddRefs the child.
        virtual Genresult DACOM_API GetKeyValue(int index, IDAComponent** out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, IDAComponent* child) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;
    };

    // FxRampSingleRamp: a ramp of IRampSingle children; GetKeyFactoryName gives
    // "FxRampSingle".
    struct IRampSingleRamp : INestedSingleRamp
    {
    };

    // FxAnimatedSingleRamp: a ramp of IFxAnimatedSingle children; GetKeyFactoryName gives
    // "FxAnimatedSingle".
    struct IAnimatedSingleRamp : INestedSingleRamp
    {
    };

    // FxRampColorRamp: the FxRampSingleRamp shape with IRampColor* children. Two
    // evaluators: EvalRGB blends the children's RGB floats, EvalPacked blends their packed
    // colours (weighting by innerTime, see the class).
    struct IRampColorRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IRampColorRamp* other) = 0;
        virtual int DACOM_API AddKey(float time, IRampColor* child) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual float* DACOM_API EvalRGB(float* out, float outerTime,
                                         float innerTime) = 0;
        virtual unsigned long DACOM_API EvalPacked(float outerTime, float innerTime) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        // AddRefs the child.
        virtual Genresult DACOM_API GetKeyValue(int index, IRampColor** out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, IRampColor* child) = 0;
        virtual unsigned long DACOM_API GetMode() = 0;
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;
    };

    // The loop type of an FxAnimatedSingle track (CFXAnimatedSingle::Track::Eval): the low
    // nibble is the behaviour before the first key, the high nibble the behaviour after the
    // last one.
    // Repeat wraps the time, RepeatOffset also adds the first-to-last value difference per
    // wrap, Oscillate mirrors every other wrap, Linear extends the end slope; 0 holds the
    // end value.
    enum AnimatedSingleLoop : unsigned long
    {
        LOOP_BEFORE_MASK = 0xF,
        LOOP_BEFORE_REPEAT = 0x1,
        LOOP_BEFORE_REPEAT_OFFSET = 0x2,
        LOOP_BEFORE_OSCILLATE = 0x3,
        LOOP_BEFORE_LINEAR = 0x4,
        LOOP_AFTER_MASK = 0xF0,
        LOOP_AFTER_REPEAT = 0x10,
        LOOP_AFTER_REPEAT_OFFSET = 0x20,
        LOOP_AFTER_OSCILLATE = 0x30,
        LOOP_AFTER_LINEAR = 0x40
    };

    // IAnimatedTransform::GetChannelFlags: one bit per child ramp (0..2 translate X/Y/Z,
    // 3..5 rotate X/Y/Z, 6..8 scale X/Y/Z), set while the channel is left at its identity
    // value (CFXAnimatedTransform::Evaluate skips the group whose bits are all set).
    enum AnimatedTransformChannel : unsigned long
    {
        CHANNEL_TRANSLATE_MASK = 0x7,
        CHANNEL_ROTATE_MASK = 0x38,
        CHANNEL_SCALE_MASK = 0x1C0,
        CHANNEL_ALL_IDENTITY = 0x1FF
    };

    // An animated float ("1.11_IAnimatedSingle"): a weight (the value while no key exists,
    // 1.0f at construction) and a lazily allocated key track (the loop type, then 16-byte
    // keys {float Value; float Time; float inSlope; float outSlope} sorted by Time). The
    // "value triple" the key methods take and return is {Value, inSlope, outSlope}. The
    // method order is the original's, without its scalar deleting destructor.
    struct IFxAnimatedSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) = 0;
        virtual int DACOM_API GetKeyCount() = 0;
        virtual Genresult DACOM_API SetWeight(float weight) = 0;
        virtual Genresult DACOM_API GetWeight(float* out) = 0;
        virtual int DACOM_API AddKey(float time, const float* value) = 0;
        virtual Genresult DACOM_API RemoveKey(int index) = 0;
        virtual double DACOM_API Eval(float time) = 0;
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0;
        // "Failed to set non-zero loop type", an FDUMP of the node-library reader, names
        // this method.
        virtual Genresult DACOM_API SetLoopType(unsigned long loopType) = 0;
        virtual Genresult DACOM_API GetLoopType(unsigned long* out) = 0;
        // Recomputes every key's slopes for a mode 0..6 and zeroes the loop type.
        virtual Genresult DACOM_API ComputeSlopes(unsigned long mode) = 0;
        // The original has its scalar deleting destructor before Initialize; here Release
        // deletes directly, so Initialize comes one place earlier.
        virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    };

    // IAnimatedTransform ("1.11_IAnimatedTransform"): composes an animated
    // Translate(3)+Rotate(3)+Scale(3) into a 3x4 transform (out12[0..8] rows, out12[9..11]
    // translation). The concrete class is CFXAnimatedTransform (Ramp.h/.cpp): packed modes
    // (3 nibbles, default 0x435), channel flags (bit i = channel i still at its default;
    // 0x1FF = IsIdentity) and nine FxAnimatedSingleRamp children ([0..2] Translate X/Y/Z,
    // [3..5] Rotate X/Y/Z in degrees, [6..8] Scale X/Y/Z) with the defaults
    // {0,0,0, 0,0,0, 1,1,1}. SetPackedModes does not mask its inputs, as in the original.
    struct IAnimatedTransform : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;
        virtual Genresult DACOM_API CopyFrom(IAnimatedTransform* other) = 0;
        virtual Genresult DACOM_API GetChild(unsigned long index,
                                             IDAComponent** out) = 0;
        virtual Genresult DACOM_API UpdateChannelFlags() = 0;
        virtual Genresult DACOM_API GetChannelFlags(unsigned long* out) = 0;
        virtual unsigned char DACOM_API IsIdentity() = 0;
        virtual Genresult DACOM_API SetPackedModes(unsigned long a, unsigned long b,
                                                   unsigned long c) = 0;
        virtual Genresult DACOM_API GetPackedModes(unsigned long* a, unsigned long* b,
                                                   unsigned long* c) = 0;
        virtual void DACOM_API Evaluate(float timeA, float timeB,
                                        Transform* out) = 0;
        // A shared one-argument "return 0" filler.
        virtual Genresult DACOM_API Slot0x30(unsigned long arg) = 0;
    };

    struct IFxEffect;

} // namespace AlchemyImpl
