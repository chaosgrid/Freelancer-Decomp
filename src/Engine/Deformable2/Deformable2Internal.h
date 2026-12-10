// Internal declarations of the deformable character module: skeleton, bone runtime, LOD holder,
// deformable meshes and parts, the IK event and the character instance.
//
// CDeformable is the DACOM component (IDeformable plus IEngineComponent) that EngBase attaches
// to an engine; CDeformInstance is one drawn character. Mesh data is shared through the name
// CRC cache of CDeformMesh. The public interfaces are in src/include/EngBase/EngBase.h and src/include/Deformable2/IDeformable.h.
//
// Retail: Deformable2.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"
#include "ReadFile/ReadFile.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"
#include "EngBase/EngBase.h"
#include "Deformable2/IDeformable.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMaterial.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include <cstddef>

// Unversioned aliases: the component accepts both the "1.11_"-stamped ids (Iids::g_Deformable,
// Iids::g_EngineComponent) and these bare names.
static const char* const g_IIDDeformableShort = "IDeformable";
static const char* const g_IIDEngineComponentShort = "IEngineComponent";
static const char* const g_DeformableComponentName = "Deformable";
static const char* const g_DeformableSection = "Deformable";
static const char* const g_DeformRateKey = "DeformRate";
static const char* const g_EyeMaterialName = "EyeMaterial";
static const char* const g_EyeMaterialPattern = "^eye*";
static const char* const g_FileSystemName = "FileSystem";

static const int MAX_BONE_COUNT = 150;

// FileSystemDesc and IFileSystem come from ReadFile.h.

struct UVDeformBinding;

// One face group of a mesh: primitive kind, material, index range and indices (rebased to
// IndexMin on load).
struct FaceGroup
{
    unsigned long Kind;       // D3DPT_TRIANGLELIST
    unsigned long MaterialCRC;
    IMaterial* Material;
    UVDeformBinding* UVBinding;
    unsigned long IndexMin;
    unsigned long IndexMax;
    unsigned short* Indices;
    unsigned long IndexCount;
    unsigned long UVBoneIndex; // m_UVDeform row: -1 none; 0 for EyeMaterial groups

    // Defined in DeformablePartArchetype.cpp.
    void Construct();

    // Defined in DeformPart.cpp.
    int Draw(MaterialSubmitContext* context, int startIndex);
};

// One row of the nine UV deformation streams LoadUVDeformTables zips.
struct UVDeformRecord
{
    int BoneID;
    int VertexCount;
    float PlaneDistance;
    float BoneXToU;
    float BoneYToV;
    float MinDu;
    float MaxDu;
    float MinDv;
    float MaxDv;
};

struct CBoneRuntime;

// The binding CMeshArchetype::Draw keeps on its stack and hangs off a UV-deformed face group's
// UVBinding, which FaceGroup::Draw hands the material as the context's MaterialContext. The
// draw zeroes all three, fills the first two per group, and copies the third into
// m_EyeUVTransformCount afterwards.
struct UVDeformBinding
{
    UVDeformRecord* Record;   // m_UVDeform[group->UVBoneIndex]
    CBoneRuntime* Bone;        // m_BoneSlots[Record->BoneID]
    // CEyeMaterial::Bind counts every eye texture transform it sets.
    unsigned long EyeUVTransformCount;
};

// Bone_id_chain + Bone_weight_chain pair.
struct SkinPair
{
    int BoneID;
    float Weight;
};

struct SkinVertex
{
    int BoneCount;
    SkinPair* Pairs;
};

// Per-bone vector of vertex indices, laid out as the original's STL vector.
struct BoneVertexList
{
    unsigned char Allocator;    // the STL allocator byte
    unsigned short* Start;
    unsigned short* Finish;
    unsigned short* CapacityEnd;

    // Defined in DeformablePartArchetype.cpp.
    void Destroy();

    // Appends one index. Defined in DeformablePartArchetype.cpp.
    void PushBack(unsigned short vertexIndex);
};

// Per-vertex vector of the Point_indices slots that use the vertex.
struct VertexRemapList
{
    unsigned char Allocator;    // the STL allocator byte
    unsigned int* Start;
    unsigned int* Finish;
    unsigned int* CapacityEnd;

    // Frees the index storage. Defined in DeformablePartArchetype.cpp.
    void Destroy();
};

// DeformPart::Flags.
enum DeformPartFlag
{
    DEFORM_PART_LOD_CHANGED = 0x1, // rebuild both buffers
    DEFORM_PART_SKIN_STALE = 0x2,  // re-skin the vertex buffer
};

struct DeformPart;
struct FLODHolder;

// Shared polymorphic interface for DFM meshes and VMesh wrappers.
struct DeformVBDesc;
struct DeformIBDesc;
struct ICamera;

struct CDeformMesh
{
private:
    int m_RefCount;
    unsigned long m_NameCRC;

public:
    explicit CDeformMesh(const char* name);
    virtual int GetIndexCount();
    virtual int GetVertexCapacity();
    // Fills the part's index buffer.
    virtual unsigned char FillIndexBuffer(DeformIBDesc* ib);
    // Skins into the part's vertex buffer; force re-skins every bone.
    virtual unsigned char Skin(FLODHolder* holder, DeformVBDesc* vb, unsigned char force);
    virtual unsigned char GetBoundSphere(float* outRadius, Vector* outCenter);
    virtual unsigned char Draw(ICamera* camera, DeformPart* part) = 0;
    virtual ~CDeformMesh();

    // Defined in DeformMesh.cpp.
    void AddRef();

    // Defined in DeformMesh.cpp.
    int Release();
};

// A deformable mesh read from a part's UTF file: face groups, skinned geometry and UV
// deformation tables.
struct CMeshArchetype : CDeformMesh
{
    explicit CMeshArchetype(const char* name);
    ~CMeshArchetype() override;
    int GetIndexCount() override;
    int GetVertexCapacity() override;
    unsigned char FillIndexBuffer(DeformIBDesc* ib) override;
    unsigned char Skin(FLODHolder* holder, DeformVBDesc* vb, unsigned char force) override;
    unsigned char GetBoundSphere(float* outRadius, Vector* outCenter) override;
    unsigned char Draw(ICamera* camera, DeformPart* part) override;

private:
    // +0x0C FVF, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1 after loading
    unsigned long m_ParseTag;
    int m_PointIndexCount;        // +0x10
    unsigned long* m_PointIndices;         // +0x14
    int m_FaceGroupCount;         // +0x18
    FaceGroup* m_FaceGroups;     // +0x1C counted array
    // Read only by GetVertexCapacity, which adds it to m_PointIndexCount. Nothing writes it, so
    // it stays 0.
    unsigned long m_ExtraVertexCount; // +0x20
    int m_VertexCount;            // +0x24 Points bytes / 0xC
    void* m_Vertices;             // +0x28 count * 0x18
    SkinPair* m_SkinPairs;       // +0x2C flattened id/weight
    SkinVertex* m_SkinTable;     // +0x30 vertexCount * 8
    BoneVertexList* m_BoneVerts; // +0x34 counted 0x10, indexed by bone id
    unsigned char* m_FaceFlags;            // +0x38 byte[VertexCount]
    int m_FaceFlagCount;          // +0x3C = VertexCount
    // Per-draw skinning and UV transform counters.
    unsigned int m_SkinnedVertexCount; // +0x40
    unsigned int m_SkinnedBoneCount;   // +0x44
    unsigned long m_EyeUVTransformCount; // +0x48
    int m_UVCount;                // +0x4C  UV0 bytes >> 3
    void* m_UVData;               // +0x50  count * 8
    unsigned long* m_UVIndices;            // +0x54  UV0_indices
    int m_UVDeformCount;          // +0x58 LoadUVDeformTables rows
    UVDeformRecord* m_UVDeform;  // +0x5C count * 0x24
    // +0x60 the allocator byte of the remap vector; the ctor stores the low byte of name in it.
    unsigned char m_RemapAllocator;
    VertexRemapList* m_RemapStart;    // +0x64 BuildVertexRemap
    VertexRemapList* m_RemapFinish;   // +0x68
    VertexRemapList* m_RemapCapacity; // +0x6C
    // +0x70 the loading LOD index < DeformPartDesc::LODLimit: bones are skinned; else they stay
    // identity.
    unsigned char m_Skinned;
    unsigned char m_SphereReady;  // +0x71 GetBoundSphere cache
    Vector m_SphereCenter;        // +0x74
    float m_SphereRadius;         // +0x80

    struct LayoutCheck;
    // GetMeshStats sums the vertex and per-draw counters.
    friend struct CDeformable;

public:
    void SetSkinned(unsigned char value) { m_Skinned = value; }

    // Defined in DeformPart.cpp.
    void BuildVertexRemap();
    // Defined in DeformPart.cpp.
    void BindUVBoneIDsToFaceGroups();

    // Defined in DeformablePartArchetype.cpp.
    void FillStreamDesc(RpVertexSrcDesc* out);

    // Defined in DeformablePartArchetype.cpp.
    bool LoadGeometry(IFileSystem* fs);

    // Defined in DeformablePartArchetype.cpp.
    bool LoadUVDeformTables(IFileSystem* fs);

    // Defined in DeformablePartArchetype.cpp.
    bool LoadTables(FLODHolder* holder, IFileSystem* fs);

    // Defined in DeformablePartArchetype.cpp.
    bool LoadFaceGroups(IFileSystem* fs);

    // The tail of LoadTables. Defined in DeformablePartArchetype.cpp.
    void BuildBoneVertexLists(FLODHolder* holder, IFileSystem* fs);
};

static_assert(sizeof(CMeshArchetype) == 0x84, "mesh archetype must be 0x84");
struct CMeshArchetype::LayoutCheck
{
    static_assert(offsetof(CMeshArchetype, m_ExtraVertexCount) == 0x20, "never-written field +20");
    static_assert(offsetof(CMeshArchetype, m_SkinPairs) == 0x2C, "skin pairs +2C");
    static_assert(offsetof(CMeshArchetype, m_SkinTable) == 0x30, "skin table +30");
    static_assert(offsetof(CMeshArchetype, m_BoneVerts) == 0x34, "bone vertex lists +34");
    static_assert(offsetof(CMeshArchetype, m_FaceFlags) == 0x38, "face flags +38");
    static_assert(offsetof(CMeshArchetype, m_FaceFlagCount) == 0x3C, "face flag count +3C");
    static_assert(offsetof(CMeshArchetype, m_UVCount) == 0x4C, "UV0 count +4C");
    static_assert(offsetof(CMeshArchetype, m_UVIndices) == 0x54, "UV0_indices +54");
    static_assert(offsetof(CMeshArchetype, m_UVDeformCount) == 0x58, "UV-deform count +58");
    static_assert(offsetof(CMeshArchetype, m_RemapStart) == 0x64, "vertex remap +64");
    static_assert(offsetof(CMeshArchetype, m_SphereReady) == 0x71, "sphere cache flag +71");
    static_assert(offsetof(CMeshArchetype, m_SphereCenter) == 0x74, "sphere center +74");
    static_assert(offsetof(CMeshArchetype, m_SphereRadius) == 0x80, "sphere radius +80");
};

// Lets a VMesh part serve as a deformable mesh.
struct CVmeshWrapper : CDeformMesh
{
    CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part);
    ~CVmeshWrapper() override;
    unsigned char Draw(ICamera* camera, DeformPart* part) override;

private:
    ArchetypeIndex m_EngineHandle; // the engine archetype handle
    // Referenced from the constructor on: what the engine's component query answers for the
    // VMesh library IID on the archetype -- RendComp's VMesh part answers that IID with its
    // IVMeshPart face, whose Draw CVmeshWrapper::Draw calls.
    IVMeshPart* m_VMeshPart;
};

// The EyeMaterial classes live in EyeMaterial.h/.cpp.

// Shared between the Deformable2 source files and EyeMaterial.cpp (module-internal, not exported).
extern IEngine* g_Engine;
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in);

// Shared implementation and its concrete DACOM aggregate wrapper.
struct CDeformable : IDeformable, IEngineComponent
{
    CDeformable();
    ~CDeformable();

    Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* forwardSink, void* defaultScript,
                                void* arg5) override;
    Genresult DACOM_API CreateUnused(void* a, void* b, void* c, void* d, void* e, void* f,
                                       void* g) override;
    Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts, void* forwardSink, void* defaultScript,
                                      void* arg5) override;
    Genresult DACOM_API Destroy(void* instance) override;
    Genresult DACOM_API Play(void* instance, int* out, void* name, void* extra, void* argC,
                              void* argD, void* argE, void* argF, void* argG, void* argH,
                              void* script) override;
    Genresult DACOM_API PlayAlt(void* instance, int* out, void* name, void* extra, void* argC,
                                  void* argD, void* argE, void* argF, void* argG, void* argH,
                                  InstanceIndex joint) override;
    Genresult DACOM_API DestroyAll(void* instance) override;
    Genresult DACOM_API DestroyHandle(void* instance, int handle) override;
    Genresult DACOM_API StartAim(void* instance, void** out, unsigned char* aimDesc,
                                  void* blendDuration) override;
    Genresult DACOM_API StopAim(void* instance, void* node) override;
    Genresult DACOM_API Unused13(void* a) override;
    Genresult DACOM_API Unused14(void* a) override;
    Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) override;
    Genresult DACOM_API Draw(void* instance, void* camera, void* unusedB, void* renderArg,
                              int* outLOD, unsigned int flags) override;
    Genresult DACOM_API Unused17(void* a, void* b, void* c, void* d) override;
    Genresult DACOM_API GetFirstBone(void* instance, int* out) override;
    Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) override;
    Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) override;
    Genresult DACOM_API Unused21(void* a, void* b) override;
    Genresult DACOM_API Unused22(void* a, void* b) override;
    Genresult DACOM_API Unused23(void* a, void* b) override;
    Genresult DACOM_API SetHeight(void* instance, float height) override;
    Genresult DACOM_API Unused25(void* a, void* b, void* c, void* d) override;
    Genresult DACOM_API GetListCount(void* instance, int* out) override;
    Genresult DACOM_API CopyList(void* instance, int* out) override;
    Genresult DACOM_API Unused28(void* a, void* b) override;
    Genresult DACOM_API Unused29(void* a, void* b, void* c, void* d, void* e, void* f, void* g,
                                  void* h, void* i) override;
    Genresult DACOM_API Unused30(void* a, void* b) override;
    Genresult DACOM_API Unused31(void* a, void* b) override;
    Genresult DACOM_API Unused32(void* a, void* b) override;
    Genresult DACOM_API Unused33(void* a, void* b, void* c) override;
    Genresult DACOM_API Unused34(void* a, void* b, void* c, void* d) override;
    Genresult DACOM_API GetOffset(void* instance, float* out) override;
    Genresult DACOM_API WalkHardpoints(void* instance, void* userFn, void* userData) override;
    Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) override;
    Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius, Vector* outCenter) override;
    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;
    int DACOM_API DestroyInstance(InstanceIndex instance) override;
    int DACOM_API UpdateInstance(InstanceIndex instance, void* arg2) override;
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    int DACOM_API Notify(void* arg1) override;
};

// Nondelegating unknown owned by the concrete aggregate.
struct CDeformableObject;

struct CDeformableInner : IDAComponent
{
private:
    unsigned long m_RefCount;
    CDeformableObject* m_Owner;

public:
    // The live inner unknown: one reference, pointing at its object.
    void Init(CDeformableObject* owner)
    {
        m_RefCount = 1;
        m_Owner = owner;
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// The Deformable component object the factory creates. IDeformable at +0, IEngineComponent at +4.
struct CDeformableObject : CDeformable
{
private:
    IDAComponent* m_Controlling; // +0x08 descriptor outer or the inner unknown
    CDeformableInner m_Inner;  // +0x0C

    // The factory wires the inner unknown and the controlling unknown.
    friend struct CDeformableComponentFactory;
    struct LayoutCheck;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // Defined in Deformable.cpp.
    Genresult ApplyCreateInstanceInit(EngineComponentDesc* desc);
};

// One bone of a skeleton: Archetype holds the bone's engine archetype handle, BoneToRoot its
// bone-to-root transform.
struct BoneSlot
{
    int Archetype;
    Transform BoneToRoot;
};

struct Skeleton
{
    float Scale;
    int BoneCount;
    BoneSlot Bones[150];
    ArchetypeIndex EngineHandle;
    int RefCount;

    // Defined in Deformable.cpp.
    void DestroyHandles();

    // Defined in Deformable.cpp.
    bool Load(const char* name, IFileSystem* fs);

    // Defined in Deformable.cpp.
    int Release();

    // Defined in Deformable.cpp.
    void AddRef();
};

// CBoneRuntime::Flags. Bit 0 is set for the root slot and for the bones AttachSkeleton creates
// itself; the Set* calls mark the pose changed only when it is set. It has no name.
enum BoneFlag
{
    // A Set* call or JointChanged marked the pose; the skinning pass clears it.
    BONE_FLAG_POSE_CHANGED = 0x2,
};

// Engine instance callbacks: local pose, dirty flags and computed world pose.
struct CBoneRuntime : IEngineInstance
{
    InstanceIndex Instance;   // engine instance, INVALID_INSTANCE_INDEX until bound
    BoneSlot* Source;        // &Skeleton->Bones[i]
    Transform LocalTransform; // rotation followed by position
    unsigned char Flags;
    unsigned char FlagPadding[3];
    Transform WorldMatrix;

    void ResetWorldMatrix() { TransformSetIdentity(WorldMatrix); }

    // The per-slot body of the AttachSkeleton construct loop.
    CBoneRuntime();

    void DACOM_API InitializeInstance(long inst) override;
    void DACOM_API CreateInstance(long inst) override;
    void DACOM_API DestroyInstance(long inst) override;
    void DACOM_API SetPosition(long inst, Vector const& pos) override;
    Vector const& DACOM_API GetPosition(long inst) const override;
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;
    Matrix const& DACOM_API GetOrientation(long inst) const override;
    void DACOM_API SetTransform(long inst, Transform const& xform) override;
    Transform const& DACOM_API GetTransform(long inst) const override;
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;
    void DACOM_API SetCenteredRadius(long inst, float radius,
                                       Vector const& center) override;
    void DACOM_API SetInstanceFlags(long inst, unsigned long instFlags) override;
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;
    bool DACOM_API JointChanged(long inst) override;

    // Defined in Deformable.cpp.
    void ComposeWorldMatrix(const Transform* inverseRoot);
};

// The reference-counted skeleton and bone runtime slots a part's meshes share.
struct FLODHolder
{
private:
    Skeleton* m_Skeleton;
    CBoneRuntime* m_BoneSlots;
    int m_BindCursor;              // LinkBoneByArchetype walk (also the bound slot count after binding)
    int m_RefCount;

public:
    Skeleton* GetSkeleton() const { return m_Skeleton; }
    CBoneRuntime* GetBoneSlots() const { return m_BoneSlots; }
    int GetBindCursor() const { return m_BindCursor; }

    // The empty holder with one reference.
    void Init()
    {
        m_Skeleton = nullptr;
        m_BoneSlots = nullptr;
        m_BindCursor = 0;
        m_RefCount = 1;
    }

    unsigned char AttachSkeleton(Skeleton* skel);

    // Defined in Deformable.cpp.
    CBoneRuntime* BindOneBoneRuntime(int index, InstanceIndex boneInst);

    // Defined in Deformable.cpp.
    bool LinkBoneByArchetype(InstanceIndex boneInst, int archetype);

    // Defined in Deformable.cpp.
    void AddRef();

    // Defined in Deformable.cpp.
    int Release();

    // Defined in Deformable.cpp.
    void DestroyBody();
};

// The 12-stride Golub SVD of the IK Jacobian (at most 4 joints of 3 rows).
static const int SVD_MAX_DIM = 12;
static const int SVD_MAX_ITER = 30;
static const int IK_MAX_JOINTS = 4;

struct SvdMatrix
{
private:
    float m_Cell[SVD_MAX_DIM][SVD_MAX_DIM]; // +0x00 stride 0xC
    int m_RowCount;       // +0x240
    int m_ColCount;       // +0x244

    struct LayoutCheck;

public:
    int GetRowCount() const { return m_RowCount; }
    int GetColCount() const { return m_ColCount; }
    void SetSize(int rows, int cols)
    {
        m_RowCount = rows;
        m_ColCount = cols;
    }

    // Matrix products and updates (DeformIK.cpp).
    void ScaleColumns(const float* w, SvdMatrix* out) const;
    void MulABt(const SvdMatrix* right, SvdMatrix* out) const;
    void MulAB(const SvdMatrix* right, SvdMatrix* out) const;
    void MulVec(const struct IkVec* vec, struct IkVec* out) const;
    void Damp(float damp);

    // Defined in DeformIK.cpp.
    unsigned char SvdCmp(float* a, float* w, float* v);

    // Defined in DeformIK.cpp.
    void PseudoInverse(SvdMatrix* out);

    // Defined in DeformIK.cpp.
    void Transpose(SvdMatrix* out) const;
};

static_assert(sizeof(SvdMatrix) == 0x248, "SVD matrix must be 0x248");
struct SvdMatrix::LayoutCheck
{
    static_assert(offsetof(SvdMatrix, m_RowCount) == 0x240, "SVD rows +240");
    static_assert(offsetof(SvdMatrix, m_ColCount) == 0x244, "SVD cols +244");
};

// A node of the instance's mixed list: with Active 0, Event holds an animation handle; with
// Active 1, a CIkEvent.
struct IkListNode
{
    unsigned char Active; // 0 animation (PlayAnim); 1 IK (AllocAimEvent)
    struct CIkEvent* Event; // handle or CIkEvent*
    float StartHeight; // the root height PlayAnim played at
    IkListNode* Prev;
    IkListNode* Next;
};

// The invalid aim handle, and the Event value of an animation node with no playback.
IkListNode* const INVALID_AIM_NODE = reinterpret_cast<IkListNode*>((ptrdiff_t)-1);
CIkEvent* const NO_IK_PLAYBACK = reinterpret_cast<CIkEvent*>((ptrdiff_t)-1);

// CIkEvent::StateFlags.
enum IkStateFlag
{
    IK_STATE_STOPPED = 0x1,    // set by StopAimNode: Apply returns the current joint rotation
    IK_STATE_SPHERE_AXIS = 0x2, // the DLS solve takes the sphere-axis variant (SolveDlsAlt)
};

struct IkApplyGate;

// IK event owns its typed channels and serves as their owner callback.
struct CIkEvent : IChannelOwner
{
    CIkEvent() {}            // AllocAimEvent sets the fields
    ~CIkEvent();
    CIkEvent(const CIkEvent&) = delete;
    CIkEvent& operator=(const CIkEvent&) = delete;

    int DACOM_API Apply(float* sampled, unsigned long channelKey, void* bindDesc,
                        float time) override;

private:
    IkListNode* m_Owner;
    int* m_JointIDs;
    Matrix* m_BindMats;        // one per joint
    int m_StartJoint;
    int m_EndJoint;
    void** m_Channels;
    Quaternion* m_Quats;       // one per joint
    Vector* m_TargetPosition;         // DeformAimDesc::TargetPos
    Matrix* m_TargetOrientation;         // DeformAimDesc::TargetOrient
    // DeformAimDesc::Flags: bit 0 m_TargetPosition is a point (else a direction), 0x20 / 0x40
    // position / orientation target, 0x80 no rest pull and no joint-limit clamp.
    unsigned long m_AimFlags;
    unsigned char* m_LockBytes;
    int m_LockCount;           // DeformAimDesc::LockCount; the locked joint ids follow the descriptor
    unsigned char m_StateFlags; // IkStateFlag bits
    float m_Damping;           // DeformAimDesc::Damping, the DLS damping factor
    int m_ApplyTick;           // Apply calls this round; solves on 0, wraps at m_JointCount
    int m_JointCount;

    // CDeformInstance::AllocAimEvent sets up the event's fields;
    // StopAimNode and SweepExpiredList drive its stopped flag.
    friend struct CDeformInstance;

public:
    int* GetJointIDs() const { return m_JointIDs; }
    Matrix* GetBindMats() const { return m_BindMats; }
    int GetStartJoint() const { return m_StartJoint; }
    Quaternion* GetQuats() const { return m_Quats; }
    unsigned long GetAimFlags() const { return m_AimFlags; }
    unsigned char* GetLockBytes() const { return m_LockBytes; }
    float GetDamping() const { return m_Damping; }

    // Defined in DeformIK.cpp.
    void SolveDls();

    // Defined in DeformIK.cpp.
    void SolveDlsAlt();

    // Defined in DeformIK.cpp.
    bool SetJointCount(unsigned int jointCount);

    // The single-joint path of Apply. Defined in DeformIK.cpp.
    void SolveSingleJoint(IkApplyGate* gate, const EngineJointBlock* bone);
};

// Apply's bind descriptor argument: EngBase's bind descriptor of the typed channel. +0x00 skip
// DLS (the channel kind, 0 = joint); +0x0C the joint the solve reads.
struct IkApplyGate
{
    int SkipFlag;
    void* Sink;           // +0x04 the channel's sink (PlayScript's), not read here
    void* SinkContext;    // +0x08 the sink's context, not read here
    int Joint;    // +0x0C
};

static_assert(offsetof(IkApplyGate, Joint) == 0x0C, "IK apply gate +C");

// Material-context VB listing followed by its allocation capacity.
struct DeformVBDesc
{
    VBListing Listing;
    int Capacity;
};

// The part's dynamic index buffer: {handle, lock offset, capacity}; Scratch is the index buffer
// scratch the material context points at.
struct DeformIBDesc
{
    IBScratch Scratch;
    int Capacity;
};

// One drawable part of a character: its LOD holder, one mesh per LOD and its vertex and index
// buffers.
struct DeformPart
{
    FLODHolder* LOD;
    CDeformMesh* Current;
    CDeformMesh** Meshes;        // counted array (BindMeshes)
    int MeshCount;
    int LODIndex;
    DeformVBDesc VB;
    DeformIBDesc IB;
    // DeformPartFlag bits; Construct sets DEFORM_PART_LOD_CHANGED and DrawLive clears both after
    // a draw.
    unsigned char Flags;

    unsigned char BindMeshes(FLODHolder* holder, CDeformMesh** inMeshes, int count);
    void Reset();

    // Defined in DeformPart.cpp.
    bool SelectLOD(int lodIndex);

    // Defined in DeformPart.cpp.
    void MarkSkinDirty();

    // Defined in DeformPart.cpp.
    void Construct();

    // Defined in DeformPart.cpp.
    unsigned char BoundSphere(float* outRadius, Vector* outCenter);

    // Defined in DeformPart.cpp.
    unsigned char DrawLive(ICamera* camera, void* /*Unused*/);
};

// Callback of CDeformInstance::WalkHardpoints: bone instance, hardpoint name, user data.
typedef void(__cdecl* HardpointUserFn)(InstanceIndex, char const*, void*);

// Playback notifications forward to the caller-provided channel sink.
struct CDeformInstance : IChannelSink
{
    int PartCount;
    DeformPart* PartArray;  // counted array
    IkListNode* ListHead;
    IkListNode* ListTail;
    int ListCount;
    IChannelSink* ForwardSink;  // Create's forwardSink: the sink the notifications go on to
    void* DefaultScript;        // Create's defaultScript: the script of a Play without one
    float BaseHeight;           // SetHeight; added to the pose Y
    float RootHeightOffset;     // SweepExpiredList: root bone Y - BaseHeight
    // Time left until the next re-skin; starts at a random phase of g_DeformRate.
    float RateCookie;

private:
    // List primitives (DeformInstance.cpp).
    void UnlinkListNode(IkListNode* node);
    void LinkListNode(IkListNode* node);
    void DeleteListNode(IkListNode* node);

public:

    void DACOM_API OnKeys(unsigned long channelKey, void* context,
                          ChannelKeyBatch* batch) override;
    void DACOM_API OnOpaqueNotification(void* a, void* b) override;
    void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                          void* context) override;

    // Defined in DeformInstance.cpp.
    void DestroyAllList();

    // `this` is not read. Defined in DeformInstance.cpp.
    void StopAimNode(IkListNode* node);

    // Defined in DeformInstance.cpp.
    void DestroyListByHandle(int handle);

    // Defined in DeformInstance.cpp.
    void SweepExpiredList();

    // Defined in DeformInstance.cpp.
    IkListNode* AllocAimEvent(const unsigned char* desc, void* blendDuration);

    // Defined in DeformInstance.cpp.
    void ConstructBody();

    // Defined in DeformInstance.cpp.
    bool ConnectParts(DeformPartTable* parts, void* forwardSink, void* defaultScript);

    // Defined in DeformInstance.cpp.
    void Teardown();

    // Defined in DeformInstance.cpp.
    void DrawParts(void* /*Unused*/, ICamera* camera, int* outLOD, void* renderArg,
                   unsigned long flags);

    // Defined in DeformInstance.cpp.
    int PlayAnim(void* name, void* extra, void* argC, void* argD, void* argE, void* argF,
                 void* argG, void* argH, void* scriptOrNull);

    // Defined in DeformInstance.cpp.
    int PlayAnimChain(void* name, void* extra, void* argC, void* argD, void* argE, void* argF,
                      void* argG, void* argH, InstanceIndex joint);

    // Defined in DeformInstance.cpp.
    unsigned char WalkHardpoints(HardpointUserFn userFn, void* userData);
};

static_assert(sizeof(CDeformableObject) == 0x18, "component must be 0x18");
struct CDeformableObject::LayoutCheck
{
    static_assert(offsetof(CDeformableObject, m_Controlling) == 0x08, "deformable Controlling +8");
    static_assert(offsetof(CDeformableObject, m_Inner) == 0x0C, "deformable inner +C");
};

// ---- File-scope helpers shared between the Deformable2 source files -----------------------

// Deformable.cpp
extern IMaterialLibrary* g_MaterialLibrary;
extern IRenderPipeline* g_Pipeline;
extern IAnimation2* g_Animation;
extern IChannel* g_Channel;
extern IRenderer2* g_Renderer;
extern IRPVertexBuffer* g_VertexBuffer;
extern IRPIndexBuffer* g_IndexBuffer;
extern float g_DeformRate;

// DeformablePartArchetype.cpp
extern const char* const g_ParentNode;

// VmeshWrapper.cpp
int FsFindFirst(IFileSystem* fs, const char* pattern, WIN32_FIND_DATAA* findData);
int FsFindNext(IFileSystem* fs, int finder, WIN32_FIND_DATAA* findData);
void FsFindClose(IFileSystem* fs, int finder);
CI3DMathEngine* AcquireMathEngine();

// DeformMesh.cpp
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            unsigned char skinned);

// DeformInstance.cpp
void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat);
InstanceIndex FirstBoneInstance(CDeformInstance* instance);
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);
void WriteVec3(float* dest, float x, float y, float z);
void ScaleVec3(float* out, const float* in, float scale);
void SubVec3(float* out, const float* a, const float* b);

