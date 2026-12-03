// The public ABI of RendComp.dll: the documented interface ids, the component names and the
// on-disk records of its meshes.
//
// Method names describe observed behavior; the slot order is unchanged. See docs/re/render.md.
//
// Retail: RendComp.dll.

#pragma once

// RendComp.dll — documented IIDs and on-disk records (docs/re/render.md).
// Method names describe observed behavior; slot order is unchanged.

#include "DACOM/DACOM.h"
#include "Render/IMaterial.h"
#include "LuaProfile/LuaProfile.h"
#include "Render/IMesh.h"
#include "EngBase/EngBase.h"


static const char* const g_NameRenderManager = "RenderManager";
static const char* const g_NameVMesh = "VMesh";
static const char* const g_NameTriMesh = "TriMesh";
static const char* const g_NameSphereMesh = "SphereMesh";
static const char* const g_NameVMeshLibrary = "VMeshLibrary";
static const char* const g_NameVMeshWire = "VMeshWire";

// IEngineComponent is declared in src/include/EngBase/EngBase.h.

// The Flags of IRenderer2::RenderInstance that g_RenderManager::RenderInstance (LAB_06c32a80)
// acts on; the plugins' RenderInstance take further bits (0x200, 0x1000, 0x4000, 0x8000) that
// are only passed on.
enum RenderInstanceFlag
{
    DRAW_PICK_SWITCH = 0x08,     // pick the LOD by distance (FUN_06c32040)
    DRAW_ROTATE_OFFSET = 0x10,   // rotate the matrix offset by its own 3x3
    DRAW_CONJUGATE = 0x20,      // matrix := World * matrix * World^-1
    DRAW_MATRIX_READY = 0x40,    // the matrix is used as given
    DRAW_KEEP_CURRENT = 0x80,    // draw the current LOD
    DRAW_NO_CULL = 0x100,        // skip ICamera ClassifySphere, rank 4
    DRAW_NO_CHILDREN = 0x2000,   // do not recurse into child instances
};

// ICamera is declared in ICamera.h (slot 16 +0x40 GetViewTransform is what RendComp reads).
struct ICamera;

struct IRenderer2 : IDAComponent
{

    virtual int DACOM_API QueryGeometry(ArchetypeIndex a, float lod, void* c, void* d, void* e, int* f,
                                void* g) = 0; // slot 3
    virtual int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) = 0; // slot 4
    virtual int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) = 0; // slot 5
    virtual int DACOM_API NoOp(void* a, void* b, void* c, void* d, void* e, void* f,
                                void* g) = 0; // slot 6
    virtual int DACOM_API RenderInstance(void* camera, InstanceIndex inst, float threshold, unsigned long flags,
                                const Transform* xform, void* extra) = 0; // slot 7
    virtual int DACOM_API GetInstanceLODCount(InstanceIndex inst, int* out) = 0; // slot 8
    virtual int DACOM_API GetInstanceCurrentLOD(InstanceIndex inst, int* out) = 0; // slot 9
    virtual int DACOM_API SetInstanceLOD(InstanceIndex inst, int index) = 0; // slot 10
    virtual int DACOM_API GetArchetypeLODCount(ArchetypeIndex id, int* out) = 0; // slot 11
    virtual int DACOM_API GetArchetypeCurrentLOD(ArchetypeIndex id, int* out) = 0; // slot 12
    virtual int DACOM_API SetArchetypeLOD(ArchetypeIndex id, int index) = 0; // slot 13
    virtual int DACOM_API GetArchetypeLODRange(ArchetypeIndex id, int index, float* outA, float* outB) = 0; // slot 14
    virtual int DACOM_API SetArchetypeLODRange(ArchetypeIndex id, int index, float a, float b) = 0; // slot 15

    virtual int DACOM_API GetInstanceLODRange(InstanceIndex inst, int index, float* outA, float* outB) = 0; // slot 16
    virtual int DACOM_API SetInstanceLODRange(InstanceIndex inst, int index, float a, float b) = 0; // slot 17
    virtual int DACOM_API QueryGeometryAtLOD(ArchetypeIndex a, void* b, void* c, void* d, void* e, int* f,
                                 void* g) = 0; // slot 18
    virtual int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* unused, unsigned long flags) = 0; // slot 19
    virtual int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* a, void* b) = 0; // slot 20
    virtual int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* unused, unsigned long* out) = 0; // slot 21
    virtual int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* a, unsigned long* b) = 0; // slot 22
};

struct IRenderComponent : IDAComponent
{
    virtual int DACOM_API Claim(IFileSystem* file) = 0;
    virtual int DACOM_API CloneHandle(void* handle) = 0; // slot 4
    virtual int DACOM_API DestroyHandle(void* handle) = 0;
    virtual int DACOM_API QueryHandle(void* handle, const char* iid, void** out) = 0; // slot 6
    virtual int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) = 0; // slot 7
    virtual int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* handle) = 0; // slot 8
    virtual int DACOM_API UpdateMeshInstance(InstanceIndex instID, void* arg) = 0; // slot 9
    virtual int DACOM_API QueryMeshInstance(InstanceIndex instID, void* handle, const char* iid, void** out) = 0; // slot 10
    virtual int DACOM_API UpdateMeshInstances(void* instID) = 0; // slot 11
    virtual int DACOM_API QueryGeometry(void* handle, int mode, void* a, void* b, void* c, int* d,
                                 void* e) = 0; // slot 12
    virtual int DACOM_API GetBounds(void* handle, float lod, float* out) = 0; // slot 13
    virtual int DACOM_API GetCentroid(void* handle, float lod, void* out) = 0; // slot 14
    virtual int DACOM_API SplitByPlane(void* handle, float* a, void* b, void** c, void** d, void* e,
                                 void* f) = 0; // slot 15
    virtual int DACOM_API RenderInstance(ICamera* camera, void* handle, InstanceIndex inst, unsigned long flags,
                                 const Transform* xform, void* extra) = 0; // slot 16
    virtual int DACOM_API BindMeshInstance(InstanceIndex inst, void* handle) = 0; // slot 17
};

// IMesh — see Render/IMesh.h (shared with FLMaterialsInternal.h).

struct IMatHookUp : IDAComponent
{
    virtual int DACOM_API HookUpMaterials() = 0; // slot 3
};

struct IRenderableMesh : IDAComponent
{
    virtual int DACOM_API GetVertexCount(int* out) = 0; // slot 3
    virtual int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) = 0; // slot 4
    virtual int DACOM_API GetIndexCount(int* out) = 0; // slot 5
    virtual int DACOM_API CopyIndices(unsigned short** dest, int count) = 0; // slot 6
};

struct VmeshRef;
struct VmeshDataHeader;

// VMesh archetype facet queried as Iids::g_VMeshLibrary.
// The library component exposes a different facet for the same IID.
struct IVMeshPart : IDAComponent
{
    // +0x0C LAB_06c319e0 (RET 0x14): draw every facegroup of the part.
    virtual bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                const Transform* xform, IMaterial* override) = 0;
    // +0x10 FUN_06c31950 (RET 8): make the group VB/IB current; fills a 12-byte VB listing
    // {VB, FVF, base vertex} and an 8-byte IB scratch {IB, start index}.
    virtual bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) = 0;
    virtual VmeshRef* DACOM_API GetRef() = 0;               // +0x14 FUN_06c30900
    virtual VmeshDataHeader* DACOM_API GetHeader() = 0;     // +0x18 FUN_06c30910 (0 w/o data)
};

struct ISphereMesh : IDAComponent
{
    virtual int DACOM_API SetLODDistanceScale(float value) = 0; // slot 3
    virtual int DACOM_API GetLODDistanceScale(float* out) = 0; // slot 4
    virtual int DACOM_API NoOp05(void* arg) = 0; // slot 5
    virtual int DACOM_API NoOp06(void* arg) = 0; // slot 6
    virtual int DACOM_API SetMaxTessellationLevel(int value) = 0; // slot 7
    virtual int DACOM_API GetMaxTessellationLevel(int* out) = 0; // slot 8
    virtual int DACOM_API SetRadius(float value) = 0; // slot 9
    virtual int DACOM_API GetRadius(float* out) = 0; // slot 10
    virtual int DACOM_API RequestRebuild(void* arg) = 0; // slot 11
    virtual int DACOM_API GetMaterialCount(int* outCount) = 0; // slot 12
    virtual int DACOM_API SetMaterial(int index, IMaterial* material) = 0; // slot 13
    virtual int DACOM_API GetMaterial(int index, IMaterial** out) = 0; // slot 14
};

struct ITriMeshAnim : IDAComponent
{
    virtual void AdvanceUVAnimation(float dt) = 0; // slot 3
};

// IVMeshLibrary lives at object+4 (DALib / MaterialLib::Load). 5 slots.
struct IVMeshLibrary : IDAComponent
{
    virtual void* DACOM_API Load(IFileSystem* file, int lodFilter) = 0;    // +0x0C
    virtual void DACOM_API Unload(void* handle) = 0;                // +0x10
};

// IVMeshWire — see Render/IMesh.h (shared with FLMaterialsInternal.h).

// VMeshData leaf header. Facegroups (0xC each) follow at +0x10, then Indices ushorts, then the
// vertices (stride from Fvf). +0x01..+0x03 are unread (do not invent).
#pragma pack(push, 1)
struct VmeshDataHeader
{
    unsigned char flags;        // +0x00 bit0 set = facegroup-relative indices (FUN_06c2d5a0);
                                //        clear = "mesh in old format" (FUN_06c2dd20 refuses it)
    unsigned char unread01[3];  // +0x01..+0x03 unread
    unsigned long primitiveType; // +0x04 IMaterial::Submit PrimType (LAB_06c319e0), IMesh GetFaceGroupPrimitiveType
    unsigned short faceGroups;  // +0x08
    unsigned short indices;     // +0x0A
    unsigned short fvf;         // +0x0C
    unsigned short vertices;    // +0x0E
};

// VMeshRef record 0x3C. +0x00 unread. +0x04 is the VMeshData CRC (LAB_06c317b0).
struct VmeshRef
{
    unsigned long unread00;     // +0x00 unread
    unsigned long crc;          // +0x04 VMeshData key (LAB_06c317b0)
    unsigned short vertexStart; // +0x08 FUN_06c31500 / FUN_06c31950
    unsigned short vertexCount; // +0x0A
    unsigned short indexStart;  // +0x0C FUN_06c31950 / LAB_06c319e0
    unsigned short indexCount;  // +0x0E IRenderableMesh GetIndexCount / CopyIndices (LAB_06c30f70 / LAB_06c30f10)
    unsigned short facegroupStart; // +0x10
    unsigned short facegroupCount; // +0x12
    unsigned long bounds[6];    // +0x14 bounding box, copied out whole by FUN_06c310a0 (IRenderComponent GetBounds)
    Vector center;              // +0x2C (FUN_06c310c0 / FUN_06c310f0)
    float radius;               // +0x38 (FUN_06c310c0 / SetInstanceExtent)
};

// Facegroup 0xC (header +0x10 + 12 * index).
struct VmeshFacegroup
{
    unsigned long materialCRC;  // +0x00 IMaterialLibrary FindMaterialByCRC key (LAB_06c317b0)
    unsigned short vertexBegin; // +0x04 added onto each index (FUN_06c2d5a0), Submit Start
    unsigned short vertexEnd;   // +0x06 Submit Count = End - Begin + 1 (LAB_06c319e0)
    unsigned short indexCount;  // +0x08
    unsigned short unread0A;    // +0x0A
};

// VWireData header 0x10 before the index array. +0x00/+0x02 unread.
struct VwireDataHeader
{
    unsigned short unread00;    // +0x00
    unsigned short unread02;    // +0x02
    unsigned long crc;          // +0x04 VMeshData key (FUN_06c2f7e0 / FUN_06c2f820)
    unsigned short ibBias;      // +0x08 added to VMeshData+0x14 for select_ib (FUN_06c2f820)
    unsigned short remapCount;  // +0x0A unread in RendComp (the exe part cache reads it)
    unsigned short count;       // +0x0C index count: CopyIndices and the draw count
    unsigned short numVertices; // +0x0E IRPDraw numVertices
};
#pragma pack(pop)

static_assert(sizeof(VmeshDataHeader) == 0x10, "VMeshData header 0x10");

static_assert(sizeof(VmeshRef) == 0x3C, "VMeshRef 0x3C");
static_assert(sizeof(VmeshFacegroup) == 0xC, "facegroup 0xC");
static_assert(sizeof(VwireDataHeader) == 0x10, "VWireData header 0x10");
