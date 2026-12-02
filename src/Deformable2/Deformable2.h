// Internal declarations of the deformable character module: skeleton, bone runtime, LOD holder,
// deformable meshes and parts, the IK event and the character instance.
//
// CDeformable is the DACOM component (IDeformable plus IEngineComponent) that EngBase attaches
// to an engine; CDeformInstance is one drawn character. Mesh data is shared through the name
// CRC cache of CDeformMesh. The public interfaces are in src/include/engine/engbase.h.
//
// Retail: Deformable2.dll.

#pragma once

#include "dacom.h"
#include "readfile.h"
#include "x86math.h"
#include "luaprofile.h"
#include "engine/engbase.h"
#include "render/IRenderPipeline.h"
#include "render/IMaterial.h"
#include "render/rendcomp.h"
#include "render/shading.h"
#include <cstddef>

// Unversioned aliases in .data -- retail accepts both the
// "1.11_"-stamped ids (Iids::Deformable, Iids::g_EngineComponent) and these bare names.
static const char* const g_IIDDeformableShort = "IDeformable";
static const char* const g_IIDEngineComponentShort = "IEngineComponent";
static const char* const g_DeformableComponentName = "Deformable";
static const char* const g_DeformableSection = "Deformable";
static const char* const g_DeformRateKey = "DeformRate";
static const char* const g_EyeMaterialName = "EyeMaterial";
static const char* const g_EyeMaterialPattern = "^eye*";
static const char* const g_FileSystemName = "FileSystem";
static const char* const g_Name3DMathEngine = "3DMathEngine";

static const int MAX_BONE_COUNT = 150;

// The 0x34 FileSystem AGGDESC (FUN_065f3e80 / FUN_065f36c0) and IFileSystem come from
// readfile.h.

// FUN_065f7c70 face group 0x24. +0x10/+0x14 min/max after FUN_065f7e00.
struct UVDeformBinding;

struct FaceGroup
{
    unsigned long m_Kind;       // +0 = 4
    unsigned long m_MaterialCRC;
    IMaterial* m_Material;
    UVDeformBinding* m_UVBinding; // +0x0C
    unsigned long m_IndexMin;
    unsigned long m_IndexMax;
    unsigned short* m_Indices;
    unsigned long m_IndexCount;
    unsigned long m_UVBoneIndex; // +0x20 FUN_065f7590: -1 none; 0 = EyeMaterial

    // FUN_065f7c70. Defined in DeformablePartArchetype.cpp.
    void Construct();

    // FUN_065f7340. Defined in DeformablePart.cpp.
    int Draw(MaterialSubmitContext* context, int startIndex);
};

static_assert(sizeof(FaceGroup) == 0x24, "face group must be 0x24");

// One row of the nine Geometry streams FUN_065f8480 zips.
struct UVDeformRecord
{
    int boneID;
    int vertexCount;
    float planeDistance;
    float boneXToU;
    float boneYToV;
    float minDu;
    float maxDu;
    float minDv;
    float maxDv;
};

static_assert(sizeof(UVDeformRecord) == 0x24, "UV-deform record must be 0x24");

struct CBoneRuntime;

// The triple LAB_065f73a0 keeps on its stack (ESP+0x1C) and hangs off a UV-deformed face
// group's +0x0C, which FUN_065f7340 hands the material as context +0x20. The draw zeroes all
// three, fills the first two per group, and copies the third into mesh +0x48 afterwards.
struct UVDeformBinding
{
    UVDeformRecord* record;   // m_UVDeform[group +0x20]
    CBoneRuntime* bone;        // m_BoneSlots[Record->boneID]
    // EyeMaterial Bind (LAB_065fff20) counts every eye texture transform it sets.
    unsigned long eyeUVTransformCount;
};

// Bone_id_chain + Bone_weight_chain pair.
struct SkinPair
{
    int boneID;
    float weight;
};

static_assert(sizeof(SkinPair) == 8, "skin pair must be 8");

struct SkinVertex
{
    int boneCount;
    SkinPair* pairs;
};

static_assert(sizeof(SkinVertex) == 8, "skin vertex must be 8");

// FUN_065f89e0 / FUN_065f96b0: per-bone std::vector<ushort> of vertex indices.
struct BoneVertexList
{
    unsigned char m_Allocator;    // +0x00 the STL allocator byte
    unsigned char Pad01[3];
    unsigned short* m_Start;
    unsigned short* m_Finish;
    unsigned short* m_CapacityEnd;

    // FUN_065f9430. Defined in DeformablePartArchetype.cpp.
    void Destroy();

    // FUN_065f96b0 (thiscall) is the vector's insert(pos, n, value); its only caller passes
    // (m_Finish, 1, &value), so the port's member appends one index. Defined in
    // DeformablePartArchetype.cpp.
    void PushBack(unsigned short vertexIndex);
};

static_assert(sizeof(BoneVertexList) == 0x10, "bone vertex list must be 0x10");

// FUN_065f75f0: per-vertex vector<uint> of Point_indices slots (mesh+0x64).
struct VertexRemapList
{
    unsigned char Pad00[4];
    unsigned int* m_Start;
    unsigned int* m_Finish;
    unsigned int* m_CapacityEnd;

    // FUN_065f9ba0 (thiscall), the scalar deleting destructor with flags 0. Defined in
    // DeformablePartArchetype.cpp.
    void Destroy();
};

static_assert(sizeof(VertexRemapList) == 0x10, "vertex remap list must be 0x10");

// DeformPart::Flags.
enum DeformPartFlag
{
    DEFORM_PART_LOD_CHANGED = 0x1, // rebuild both buffers (FUN_065f6930)
    DEFORM_PART_SKIN_STALE = 0x2,  // re-skin the vertex buffer (FUN_065f69c0)
};

struct DeformPart;
struct FLODHolder;

// Shared polymorphic interface for DFM meshes and VMesh wrappers.
struct DeformVBDesc;
struct DeformIBDesc;
struct ICamera;

struct CDeformMesh
{
    int m_RefCount;           // +0x04
    unsigned long m_NameCRC;  // +0x08

    explicit CDeformMesh(const char* name);
    virtual int GetIndexCount();                                              // 0 +0x00
    virtual int GetVertexCapacity();                                          // 1 +0x04
    // 2 +0x08 -- the part's index-buffer descriptor (&part+0x24).
    virtual unsigned char FillIndexBuffer(DeformIBDesc* ib);
    // 3 +0x0C -- (part+0 holder, &part+0x14, a flag byte). FUN_065f69d0 pushes the flag as a
    // whole dword but LAB_065f6bf0 reads only its low byte.
    virtual unsigned char Skin(FLODHolder* holder, DeformVBDesc* vb, unsigned char force);
    virtual unsigned char GetBoundSphere(float* outRadius, Vector* outCenter); // 4 +0x10
    virtual unsigned char Draw(ICamera* camera, DeformPart* part) = 0;       // 5 +0x14
    virtual ~CDeformMesh();                                                   // 6 +0x18

    // FUN_065f28e0. Defined in DeformableMesh.cpp.
    void AddRef();

    // FUN_065f28f0. Defined in DeformableMesh.cpp.
    int Release();
};

// FUN_065f8b00 on calloc(1, 0x84). Vtable PTR_LAB_0660135c.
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

    unsigned long m_ParseTag;     // +0x0C FVF (0x112 after UTF)
    int m_PointIndexCount;        // +0x10
    unsigned long* m_PointIndices;         // +0x14
    int m_FaceGroupCount;         // +0x18
    FaceGroup* m_FaceGroups;     // +0x1C counted body
    // Read only by slot 1 (LAB_065f8b60, added to +0x10). Nothing in deformable2.dll writes it,
    // so it stays 0 from the calloc of FUN_065f26f0.
    unsigned long m_ExtraVertexCount; // +0x20 extra vertices added to the capacity by slot 1 (LAB_065f8b60); never
                                    // written, so 0 from the calloc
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
    int m_UVDeformCount;          // +0x58 FUN_065f8480 rows
    UVDeformRecord* m_UVDeform;  // +0x5C count * 0x24
    // +0x60 the allocator byte of the remap vector; the ctor stores the low byte of Name in it.
    unsigned char m_RemapAllocator;
    unsigned char Pad61[3];
    VertexRemapList* m_RemapStart;    // +0x64 FUN_065f75f0
    VertexRemapList* m_RemapFinish;   // +0x68
    VertexRemapList* m_RemapCapacity; // +0x6C
    // +0x70 LodIndex < DeformPartDesc::lodLimit: bones are skinned; else they stay identity.
    unsigned char m_Skinned;
    unsigned char m_SphereReady;  // +0x71 LAB_065f8d00 cache
    unsigned char Pad72[2];
    Vector m_SphereCenter;        // +0x74
    float m_SphereRadius;         // +0x80

    // FUN_065f90c0. Defined in DeformablePartArchetype.cpp.
    void FillStreamDesc(RpVertexSrcDesc* out);

    // FUN_065f7e80. Defined in DeformablePartArchetype.cpp.
    bool LoadGeometry(IFileSystem* fs);

    // FUN_065f8480. Defined in DeformablePartArchetype.cpp.
    bool LoadUVDeformTables(IFileSystem* fs);

    // FUN_065f89e0. Defined in DeformablePartArchetype.cpp.
    bool LoadTables(FLODHolder* holder, IFileSystem* fs);

    // FUN_065f7760 (thiscall). Defined in DeformablePartArchetype.cpp.
    bool LoadFaceGroups(IFileSystem* fs);

    // The tail of FUN_065f89e0 (LoadTables), which retail inlines. Defined in
    // DeformablePartArchetype.cpp.
    void BuildBoneVertexLists(FLODHolder* holder, IFileSystem* fs);
};

static_assert(sizeof(CMeshArchetype) == 0x84, "mesh archetype must be 0x84");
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

// FUN_065fdcc0 IVMeshLibrary wrapper 0x14. Vtable PTR_LAB_066013dc.
struct CVmeshWrapper : CDeformMesh
{
    CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part);
    ~CVmeshWrapper() override;
    unsigned char Draw(ICamera* camera, DeformPart* part) override;

    ArchetypeIndex m_EngineHandle; // +0x0C IEngine +0x30 archetype handle
    // +0x10 AddRef'd in the ctor: what IEngine +0x48 answers for "1.11_IVMeshLibrary" on the
    // archetype -- RendComp's VMesh part answers that IID with its IVMeshPart face
    // (FVMeshPart::QueryInterface, LAB_06c31d10), and LAB_065fdd10 calls its +0x0C Draw.
    IVMeshPart* m_VMeshPart;
};

static_assert(sizeof(CVmeshWrapper) == 0x14, "VMesh wrapper must be 0x14");

// The EyeMaterial classes (LAB_065fe070 operator new(0x78)) live in EyeMaterial.h/.cpp.

// Shared between the Deformable2 source files and EyeMaterial.cpp (module-internal, not exported).
extern IEngine* g_Engine;                                        // DAT_06603134
char* FormatDeformMessage(char* buffer, const char* format, ...); // FUN_065f28b0
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in); // FUN_065f7120
void FillFileDesc(FileSystemDesc* desc, const char* path);      // FUN_065f3e80

// Aggregate descriptor used to create the Deformable component.
struct AggDesc18
{
    unsigned long size;
    const char* nameAt4;
    IDAComponent* outer;
    void** innerOut;
    unsigned long Pad10;
    IDAComponent* systemAt14;
};

// Factory FUN_065f2250: operator_new(0xC). CreateInstance stays on derived types.
struct CDeformableFactory : IComponentFactory
{
    unsigned long m_RefCount;
    const char* m_Name;

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// Shared implementation and its concrete DACOM aggregate wrapper.
struct CDeformable : IDeformable, IEngineComponent
{
    CDeformable();  // FUN_065f1810
    ~CDeformable(); // FUN_065f18d0

    Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* arg3, void* arg4,
                                void* arg5) override;
    Genresult DACOM_API CreateUnused(void* a, void* b, void* c, void* d, void* e, void* f,
                                       void* g) override;
    Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts, void* arg3, void* arg4,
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
                                  void* arg3) override;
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
    int DACOM_API CreateArchetype(ArchetypeIndex arg1, IFileSystem* arg2) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex arg1, ArchetypeIndex arg2) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex arg1) override;
    int DACOM_API QueryArchetype(ArchetypeIndex arg1, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex arg1, ArchetypeIndex arg2) override;
    int DACOM_API DestroyInstance(InstanceIndex arg1) override;
    int DACOM_API UpdateInstance(InstanceIndex arg1, void* arg2) override;
    int DACOM_API QueryInstance(InstanceIndex arg1, const char* iid, void** out) override;
    int DACOM_API Notify(void* arg1) override;
};

// Nondelegating unknown owned by the concrete aggregate.
struct CDeformableObject;

struct CDeformableInner : IDAComponent
{
    unsigned long m_RefCount;    // +0x04 (object +0x10)
    CDeformableObject* m_Owner;  // +0x08 (object +0x14)

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// Component FUN_065f22f0: operator_new(0x18). IDeformable @ +0, IEngineComponent @ +4.
struct CDeformableObject : CDeformable
{
    IDAComponent* m_Controlling; // +0x08 descriptor outer or the inner unknown
    CDeformableInner m_Inner;  // +0x0C

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // FUN_065f1900 (thiscall). Defined in Deformable.cpp.
    Genresult ApplyCreateInstanceInit(AggDesc18* desc);
};

// FUN_065f36c0 ctor: 150 * 0x34 + header. FUN_065f13e0 identity at bone+4.
struct BoneSlot
{
    int parent;
    Transform boneToRoot;
};

static_assert(sizeof(BoneSlot) == 0x34, "bone slot must be 0x34");

struct Skeleton
{
    float m_Scale;
    int m_BoneCount;
    BoneSlot m_Bones[150];
    ArchetypeIndex m_EngineHandle;
    int m_RefCount;

    // FUN_065f10c0. Defined in Deformable.cpp.
    void DestroyHandles();

    // FUN_065f1100. Defined in Deformable.cpp.
    bool Load(const char* name, IFileSystem* fs);

    // FUN_065f1420 (thiscall). Defined in Deformable.cpp.
    int Release();

    // FUN_065f1410 (thiscall). Defined in Deformable.cpp.
    void AddRef();
};

static_assert(sizeof(Skeleton) == 0x1E88, "skeleton must be 0x1e88");
static_assert(offsetof(Skeleton, m_EngineHandle) == 0x1E80, "skel handle +1e80");

// CBoneRuntime::Flags. Bit 0 is set from the skeleton slot (not named yet).
enum BoneFlag
{
    BONE_FLAG_POSE_CHANGED = 0x2, // a set_* call or joint_changed marked the pose; the skinning pass clears it
};

// Engine instance callbacks: local pose, dirty flags and computed world pose.
struct CBoneRuntime : IEngineInstance
{
    InstanceIndex m_Instance;   // +0x04 engine instance (slot 0), -1 until bound
    BoneSlot* m_Source;        // +0x08 &Skeleton->Bones[i]
    Transform m_LocalTransform; // +0x0C rotation followed by position
    unsigned char m_Flags;
    unsigned char m_FlagPadding[3];
    Transform m_WorldMatrix;    // +0x40

    // The per-slot body of the FUN_065f1550 construct loop.
    CBoneRuntime();

    void DACOM_API InitializeInstance(long inst) override;                           // LAB_065f1690
    void DACOM_API CreateInstance(long inst) override;                               // FUN_065f16a0
    void DACOM_API DestroyInstance(long inst) override;                              // FUN_065f16a0
    void DACOM_API SetPosition(long inst, Vector const& pos) override;               // LAB_065f16b0
    Vector const& DACOM_API GetPosition(long inst) const override;                   // LAB_065f16e0
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;         // LAB_065f16f0
    Matrix const& DACOM_API GetOrientation(long inst) const override;                // LAB_065f1720
    void DACOM_API SetTransform(long inst, Transform const& xform) override;         // LAB_065f1730
    Transform const& DACOM_API GetTransform(long inst) const override;               // LAB_065f1720
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;             // LAB_065f1760
    void DACOM_API SetCenteredRadius(long inst, float radius,
                                       Vector const& center) override;                // LAB_065f1780
    void DACOM_API SetInstanceFlags(long inst, unsigned long instFlags) override;   // LAB_065f1790
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;             // LAB_065f17a0
    bool DACOM_API JointChanged(long inst) override;                                 // LAB_065f17b0

    // FUN_065f1030. Defined in Deformable.cpp.
    void ComposeWorldMatrix(const Transform* inverseRoot);
};

static_assert(sizeof(CBoneRuntime) == 0x70, "bone runtime must be 0x70");
static_assert(offsetof(CBoneRuntime, m_LocalTransform) == 0x0C, "bone local transform +0c");
static_assert(offsetof(CBoneRuntime, m_Flags) == 0x3C, "bone flag byte +3c");
static_assert(offsetof(CBoneRuntime, m_WorldMatrix) == 0x40, "bone world matrix +40");

// FUN_065f1550 LOD/skel holder 0x10.
struct FLODHolder
{
    Skeleton* m_Skeleton;
    CBoneRuntime* m_BoneSlots;
    int m_BindCursor;              // +8 FUN_065f14f0 walk (also slot count after bind)
    int m_RefCount;

    unsigned char AttachSkeleton(Skeleton* skel); // FUN_065f1550

    // FUN_065f14a0. Defined in Deformable.cpp.
    CBoneRuntime* BindOneBoneRuntime(int index, InstanceIndex boneInst);

    // FUN_065f14f0. Defined in Deformable.cpp.
    bool LinkBoneByParent(InstanceIndex boneInst, int parent);

    // FUN_065f17d0 (thiscall). Defined in Deformable.cpp.
    void AddRef();

    // FUN_065f17e0 (thiscall). Defined in Deformable.cpp.
    int Release();

    // FUN_065f1470 (thiscall). Defined in Deformable.cpp.
    void DestroyBody();
};

static_assert(sizeof(FLODHolder) == 0x10, "LOD holder must be 0x10");

// FUN_065f9f00 / FUN_065fadb0: 12-stride Golub SVD (IK Jacobian ≤ 4×3).
static const int SVD_MAX_DIM = 12;
static const int SVD_MAX_ITER = 30;
static const int IK_MAX_JOINTS = 4;

struct SvdMatrix
{
    float m_Cell[SVD_MAX_DIM][SVD_MAX_DIM]; // +0x00 stride 0xC
    int m_RowCount;       // +0x240 this+0x240
    int m_ColCount;       // +0x244 this+0x244

    // FUN_065f9f00. Defined in DeformIK.cpp.
    unsigned char SvdCmp(float* a, float* w, float* v);

    // FUN_065fadb0. Defined in DeformIK.cpp.
    void PseudoInverse(SvdMatrix* out);

    // FUN_065f9d70. Defined in DeformIK.cpp.
    void Transpose(SvdMatrix* out) const;
};

static_assert(sizeof(SvdMatrix) == 0x248, "SVD matrix must be 0x248");
static_assert(offsetof(SvdMatrix, m_RowCount) == 0x240, "SVD rows +240");
static_assert(offsetof(SvdMatrix, m_ColCount) == 0x244, "SVD cols +244");

// FUN_065f5400 list node 0x14. FUN_065fb030 IK event 0x44.
// Mixed list @ instance+0x0C: Active==0 animation handle @+4; Active!=0 CIkEvent*.
struct IkListNode
{
    unsigned char active; // +0 = 0 anim (FUN_065f41d0); 1 IK (FUN_065f5400)
    unsigned char Pad01[3];
    struct CIkEvent* event; // +4 handle or CIkEvent*
    float startHeight; // +8 the root height FUN_065f41d0 played at
    IkListNode* prev; // +0xC
    IkListNode* next; // +0x10
};

static_assert(sizeof(IkListNode) == 0x14, "IK list node must be 0x14");
static_assert(offsetof(IkListNode, startHeight) == 0x08, "list node start height +8");

// CIkEvent::StateFlags.
enum IkStateFlag
{
    IK_STATE_STOPPED = 0x1,    // FUN_065f5950: Apply returns the current joint rotation
    IK_STATE_SPHERE_AXIS = 0x2, // the DLS solve takes the sphere-axis variant (SolveDlsAlt)
};

struct IkApplyGate;

// IK event owns its typed channels and serves as their owner callback.
struct CIkEvent : IChannelOwner
{
    CIkEvent() {}            // the inlined constructor's field writes stay at the call site
    ~CIkEvent();             // FUN_065fbf40
    CIkEvent(const CIkEvent&) = delete;
    CIkEvent& operator=(const CIkEvent&) = delete;

    // LAB_065fb540 (vtable +0x00).
    int DACOM_API Apply(float* sampled, unsigned long channelKey, void* bindDesc,
                        float time) override;

    IkListNode* m_Owner;      // +0x04
    int* m_JointIDs;           // +0x08
    Matrix* m_BindMats;        // +0x0C count * 0x24
    int m_StartJoint;          // +0x10
    int m_EndJoint;            // +0x14
    void** m_Channels;         // +0x18
    Quaternion* m_Quats;       // +0x1C count * 0x10
    Vector* m_TargetA;         // +0x20 desc+0x10
    Matrix* m_TargetB;         // +0x24 desc+0x14
    // +0x28 desc+0x0C: bit 0 m_TargetA is a point (else a direction), 0x20 / 0x40 position /
    // orientation target, 0x80 no rest pull and no joint-limit clamp.
    unsigned long m_AimFlags;
    unsigned char* m_LockBytes;// +0x2C
    int m_LockCount;           // +0x30 desc+0x1C, locked joint ids at desc+0x20
    unsigned char m_StateFlags; // +0x34 bit 0 stopped (FUN_065f5950), bit 1 sphere axis (DLS alt)
    unsigned char Pad35[3];
    float m_Damping;           // +0x38 desc+0x18, the DLS damping factor
    int m_ApplyTick;           // +0x3C Apply calls this round; solves on 0, wraps at JointCount
    int m_JointCount;          // +0x40 FUN_065fb030

    // FUN_065fc000. Defined in DeformIK.cpp.
    void SolveDls();

    // FUN_065fce60. Defined in DeformIK.cpp.
    void SolveDlsAlt();

    // FUN_065fb030 (thiscall). Defined in DeformIK.cpp.
    bool SetJointCount(unsigned int jointCount);

    // The single-joint path of Apply (LAB_065fb540), which retail inlines. Defined in DeformIK.cpp.
    void SolveSingleJoint(IkApplyGate* gate, const EngineJointBlock* bone);
};

static_assert(sizeof(CIkEvent) == 0x44, "IK event must be 0x44");
static_assert(offsetof(CIkEvent, m_JointIDs) == 0x08, "IK joints +8");
static_assert(offsetof(CIkEvent, m_AimFlags) == 0x28, "IK aim flags +28");
static_assert(offsetof(CIkEvent, m_StateFlags) == 0x34, "IK state flags +34");
static_assert(offsetof(CIkEvent, m_Damping) == 0x38, "IK damping +38");
static_assert(offsetof(CIkEvent, m_JointCount) == 0x40, "IK joint count +40");

// LAB_065fb540 arg4: +0 skip DLS; +0xC joint for +0xC4/+0xD4.
struct IkApplyGate
{
    int skipFlag;
    unsigned char Pad04[8];
    int joint;    // +0x0C
};

static_assert(offsetof(IkApplyGate, joint) == 0x0C, "IK apply gate +C");

struct IkMathDesc
{
    unsigned long size;
    const char* name;
    void* extra;
};

static_assert(sizeof(IkMathDesc) == 0xC, "3DMathEngine desc must be 0xC");

// Material-context VB listing followed by its allocation capacity.
struct DeformVBDesc
{
    VBListing listing;
    int capacity;
};

// The part's dynamic index buffer (part +0x24): {Handle, lock offset, capacity}; the first
// eight bytes are the IB scratch the material context points at (ctx+0x18).
struct DeformIBDesc
{
    IBScratch scratch;
    int capacity;
};

static_assert(sizeof(DeformVBDesc) == 0x10, "part VB descriptor is 0x10");
static_assert(sizeof(DeformIBDesc) == 0xC, "part IB descriptor is 0xC");

// FUN_065f6720 constructs it (13 zero dwords, then byte +0x30 |= 1).
struct DeformPart
{
    FLODHolder* m_LOD;             // +0x00
    CDeformMesh* m_Current;        // +0x04
    CDeformMesh** m_Meshes;        // +0x08 counted body (FUN_065f67f0)
    int m_MeshCount;               // +0x0C
    int m_LODIndex;                // +0x10
    DeformVBDesc m_VB;            // +0x14
    DeformIBDesc m_IB;            // +0x24
    // Bit 0: the LOD changed (FUN_065f6930) -- rebuild both buffers; bit 1: the skin is
    // stale (FUN_065f69c0). FUN_065f69d0 clears both after a draw.
    unsigned char m_Flags;         // +0x30 = 1
    unsigned char Pad31[3];

    unsigned char BindMeshes(FLODHolder* holder, CDeformMesh** inMeshes, int count); // FUN_065f67f0
    void Reset(); // FUN_065f6760

    // FUN_065f6930. Defined in DeformablePart.cpp.
    bool SelectLOD(int lodIndex);

    // FUN_065f69c0. Defined in DeformablePart.cpp.
    void MarkSkinDirty();

    // FUN_065f6720. Defined in DeformablePart.cpp.
    void Construct();

    // FUN_065f68c0. Defined in DeformablePart.cpp.
    unsigned char BoundSphere(float* outRadius, Vector* outCenter);

    // FUN_065f69d0. Defined in DeformablePart.cpp.
    unsigned char DrawLive(ICamera* camera, void* /*Unused*/);
};

static_assert(offsetof(DeformPart, m_VB) == 0x14, "part VB descriptor +0x14");
static_assert(offsetof(DeformPart, m_IB) == 0x24, "part IB descriptor +0x24");
static_assert(offsetof(DeformPart, m_Flags) == 0x30, "part flags +0x30");
static_assert(sizeof(DeformPart) == 0x34, "part is 0x34");

// Callback of CDeformInstance::WalkHardpoints: bone instance, hardpoint name, user data.
typedef void(__cdecl* HardpointUserFn)(InstanceIndex, char const*, void*);

// Playback notifications forward to the caller-provided channel sink.
struct CDeformInstance : IChannelSink
{
    // +0x00 vtable PTR_FUN_06601308 (3 slots)
    int m_PartCount;           // +0x04
    DeformPart* m_PartArray;  // +0x08 counted array body (header at -4)
    IkListNode* m_ListHead;          // +0x0C
    IkListNode* m_ListTail;          // +0x10
    int m_ListCount;           // +0x14
    IChannelSink* m_ForwardSink;  // +0x18 Create arg3: the sink the notifications go on to
    void* m_DefaultScript;        // +0x1C Create arg4: the script of a Play without one
    float m_BaseHeight;           // +0x20 SetHeight (FUN_065f50b0); added to the pose Y
    float m_RootHeightOffset;     // +0x24 FUN_065f4de0: root bone Y (bone+0x34) - m_BaseHeight
    float m_RateCookie;        // +0x28 DAT_0660314c / rand phase

    void DACOM_API OnKeys(unsigned long channelKey, void* context,
                          ChannelKeyBatch* batch) override;                 // FUN_065f5210
    void DACOM_API OnOpaqueNotification(void* a, void* b) override; // LAB_065f5290
    void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                          void* context) override;                           // LAB_065f52b0

    // FUN_065f4c80. Defined in DeformableObject.cpp.
    void DestroyAllList();

    // FUN_065f5950 (thiscall; `this` is not read). Defined in DeformableObject.cpp.
    void StopAimNode(IkListNode* node);

    // FUN_065f4d30. Defined in DeformableObject.cpp.
    void DestroyListByHandle(int handle);

    // FUN_065f4de0. Defined in DeformableObject.cpp.
    void SweepExpiredList();

    // FUN_065f5400. Defined in DeformableObject.cpp.
    IkListNode* AllocAimEvent(const unsigned char* desc, void* playExtra);

    // FUN_065f3650. Defined in DeformableObject.cpp.
    void ConstructBody();

    // FUN_065f36c0. Defined in DeformableObject.cpp.
    bool ConnectParts(DeformPartTable* parts, void* arg3, void* arg4);

    // FUN_065f3ed0. Defined in DeformableObject.cpp.
    void Teardown();

    // FUN_065f4070. Defined in DeformableObject.cpp.
    void DrawParts(void* /*Unused*/, ICamera* camera, int* outLOD, void* renderArg,
                   unsigned long flags);

    // FUN_065f41d0. Defined in DeformableObject.cpp.
    int PlayAnim(void* name, void* extra, void* argC, void* argD, void* argE, void* argF,
                 void* argG, void* argH, void* scriptOrNull);

    // FUN_065f4660. Defined in DeformableObject.cpp.
    int PlayAnimChain(void* name, void* extra, void* argC, void* argD, void* argE, void* argF,
                      void* argG, void* argH, InstanceIndex joint);

    // FUN_065f59d0. Defined in DeformableObject.cpp.
    unsigned char WalkHardpoints(HardpointUserFn userFn, void* userData);
};

static_assert(sizeof(CDeformableFactory) == 0x0C, "factory must be 0xC");
static_assert(sizeof(CDeformableObject) == 0x18, "component must be 0x18");
static_assert(offsetof(CDeformableObject, m_Controlling) == 0x08, "deformable Controlling +8");
static_assert(offsetof(CDeformableObject, m_Inner) == 0x0C, "deformable inner +C");
static_assert(sizeof(CDeformableInner) == 0x0C, "deformable inner is 0xC (ref +0x10, owner +0x14)");
static_assert(sizeof(DeformPart) == 0x34, "part must be 0x34");
static_assert(offsetof(DeformPart, m_Meshes) == 0x08, "part meshes +8");
static_assert(offsetof(DeformPart, m_MeshCount) == 0x0C, "part mesh count +C");
static_assert(offsetof(DeformPart, m_VB) + offsetof(DeformVBDesc, listing) +
                      offsetof(VBListing, vertexBuffer) == 0x14, "part VB handle +14");
static_assert(offsetof(DeformPart, m_VB) + offsetof(DeformVBDesc, listing) +
                      offsetof(VBListing, fvf) == 0x18, "part VB FVF +18");
static_assert(offsetof(DeformPart, m_VB) + offsetof(DeformVBDesc, listing) +
                      offsetof(VBListing, baseVertex) == 0x1C, "part VB lock offset +1C");
static_assert(offsetof(DeformPart, m_VB) + offsetof(DeformVBDesc, capacity) == 0x20,
              "part vertex capacity +20");
static_assert(offsetof(DeformPart, m_IB) + offsetof(DeformIBDesc, scratch) +
                      offsetof(IBScratch, indexBuffer) == 0x24, "part IB handle +24");
static_assert(offsetof(DeformPart, m_IB) + offsetof(DeformIBDesc, scratch) +
                      offsetof(IBScratch, bias) == 0x28, "part IB lock offset +28");
static_assert(offsetof(DeformPart, m_IB) + offsetof(DeformIBDesc, capacity) == 0x2C,
              "part index capacity +2C");
static_assert(offsetof(DeformPart, m_Flags) == 0x30, "part flags +30");
static_assert(sizeof(CDeformInstance) == 0x2C, "create instance must be 0x2C");
static_assert(offsetof(CDeformInstance, m_ListHead) == 0x0C, "instance list head +0c");
static_assert(offsetof(CDeformInstance, m_ListTail) == 0x10, "instance list tail +10");
static_assert(offsetof(CDeformInstance, m_BaseHeight) == 0x20, "instance base height +20");
static_assert(offsetof(CDeformInstance, m_RootHeightOffset) == 0x24, "instance root height offset +24");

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

// Deformable2Helpers.cpp
int FsFindFirst(IFileSystem* fs, const char* pattern, WIN32_FIND_DATAA* findData);
int FsFindNext(IFileSystem* fs, int finder, WIN32_FIND_DATAA* findData);
void FsFindClose(IFileSystem* fs, int finder);
CI3DMathEngine* AcquireMathEngine();

// DeformablePart.cpp
void BuildVertexRemap(CMeshArchetype* arch);
void BindUVBoneIDsToFaceGroups(CMeshArchetype* arch);

// DeformableMesh.cpp
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            unsigned char skinned);

// DeformableObject.cpp
void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat);
InstanceIndex FirstBoneInstance(CDeformInstance* instance);
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);
void WriteVec3(float* dest, float x, float y, float z);
void ScaleVec3(float* out, const float* in, float scale);
void SubVec3(float* out, const float* a, const float* b);

