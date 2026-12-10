// The public ABI of RendComp.dll: the documented interface ids, the component names and the
// on-disk records of its meshes.
//
// Method names describe observed behavior; the slot order is unchanged. See docs/re/render.md.
//
// Retail: RendComp.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IMaterial.h"


static const char* const g_NameRenderManager = "RenderManager";
static const char* const g_NameVMesh = "VMesh";
static const char* const g_NameTriMesh = "TriMesh";
static const char* const g_NameSphereMesh = "SphereMesh";
static const char* const g_NameVMeshLibrary = "VMeshLibrary";
static const char* const g_NameVMeshWire = "VMeshWire";

// IEngineComponent is declared in src/include/EngBase/EngBase.h.

// The flags of IRenderer2::RenderInstance that g_RenderManager's RenderInstance acts on, and
// DRAW_NO_VERTEX_COPY, which only the plugins read. The plugins' RenderInstance take further
// bits (0x1000, 0x4000) that are only passed on. The client sets 0x200 too, which nothing in
// RendComp reads.
enum RenderInstanceFlag
{
    DRAW_PICK_SWITCH = 0x08,     // pick the LOD by distance (FLODSet::Pick)
    DRAW_ROTATE_OFFSET = 0x10,   // rotate the matrix offset by its own 3x3
    DRAW_CONJUGATE = 0x20,      // matrix := World * matrix * World^-1
    DRAW_MATRIX_READY = 0x40,    // the matrix is used as given
    DRAW_KEEP_CURRENT = 0x80,    // draw the current LOD
    DRAW_NO_CULL = 0x100,        // skip ICamera ClassifySphere, rank 4
    DRAW_NO_CHILDREN = 0x2000,   // do not recurse into child instances
    // Passed on to the plugins: the TriMesh plugin then draws without copying the vertices
    // into vertex memory (its part flag 0x80).
    DRAW_NO_VERTEX_COPY = 0x8000,
};

// ICamera is declared in ICamera.h.
struct ICamera;

struct IRenderer2 : IDAComponent
{

    virtual int DACOM_API QueryGeometry(ArchetypeIndex a, float lod, void* c, void* d, void* e, int* f,
                                void* g) = 0;
    virtual int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) = 0;
    virtual int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) = 0;
    virtual int DACOM_API NoOp(void* a, void* b, void* c, void* d, void* e, void* f,
                                void* g) = 0;
    virtual int DACOM_API RenderInstance(void* camera, InstanceIndex inst, float threshold, unsigned long flags,
                                const Transform* xform, void* extra) = 0;
    virtual int DACOM_API GetInstanceLODCount(InstanceIndex inst, int* out) = 0;
    virtual int DACOM_API GetInstanceCurrentLOD(InstanceIndex inst, int* out) = 0;
    virtual int DACOM_API SetInstanceLOD(InstanceIndex inst, int index) = 0;
    virtual int DACOM_API GetArchetypeLODCount(ArchetypeIndex id, int* out) = 0;
    virtual int DACOM_API GetArchetypeCurrentLOD(ArchetypeIndex id, int* out) = 0;
    virtual int DACOM_API SetArchetypeLOD(ArchetypeIndex id, int index) = 0;
    virtual int DACOM_API GetArchetypeLODRange(ArchetypeIndex id, int index, float* outA, float* outB) = 0;
    virtual int DACOM_API SetArchetypeLODRange(ArchetypeIndex id, int index, float a, float b) = 0;

    virtual int DACOM_API GetInstanceLODRange(InstanceIndex inst, int index, float* outA, float* outB) = 0;
    virtual int DACOM_API SetInstanceLODRange(InstanceIndex inst, int index, float a, float b) = 0;
    virtual int DACOM_API QueryGeometryAtLOD(ArchetypeIndex a, void* b, void* c, void* d, void* e, int* f,
                                 void* g) = 0;
    virtual int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* unused, unsigned long flags) = 0;
    virtual int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* a, void* b) = 0;
    virtual int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* unused, unsigned long* out) = 0;
    virtual int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* a, unsigned long* b) = 0;
};

struct IRenderComponent : IDAComponent
{
    virtual int DACOM_API Claim(IFileSystem* file) = 0;
    virtual int DACOM_API CloneHandle(void* handle) = 0;
    virtual int DACOM_API DestroyHandle(void* handle) = 0;
    virtual int DACOM_API QueryHandle(void* handle, const char* iid, void** out) = 0;
    virtual int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) = 0;
    virtual int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* handle) = 0;
    virtual int DACOM_API UpdateMeshInstance(InstanceIndex instID, void* arg) = 0;
    virtual int DACOM_API QueryMeshInstance(InstanceIndex instID, void* handle, const char* iid, void** out) = 0;
    virtual int DACOM_API UpdateMeshInstances(void* instID) = 0;
    virtual int DACOM_API QueryGeometry(void* handle, int mode, void* a, void* b, void* c, int* d,
                                 void* e) = 0;
    virtual int DACOM_API GetBounds(void* handle, float lod, float* out) = 0;
    virtual int DACOM_API GetCentroid(void* handle, float lod, void* out) = 0;
    virtual int DACOM_API SplitByPlane(void* handle, float* a, void* b, void** c, void** d, void* e,
                                 void* f) = 0;
    virtual int DACOM_API RenderInstance(ICamera* camera, void* handle, InstanceIndex inst, unsigned long flags,
                                 const Transform* xform, void* extra) = 0;
    virtual int DACOM_API BindMeshInstance(InstanceIndex inst, void* handle) = 0;
};

// IMesh — see Render/IMesh.h (shared with FLMaterialsInternal.h).

struct IMatHookUp : IDAComponent
{
    virtual int DACOM_API HookUpMaterials() = 0;
};

struct IRenderableMesh : IDAComponent
{
    virtual int DACOM_API GetVertexCount(int* out) = 0;
    virtual int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) = 0;
    virtual int DACOM_API GetIndexCount(int* out) = 0;
    virtual int DACOM_API CopyIndices(unsigned short** dest, int count) = 0;
};

struct VmeshRef;
struct VmeshDataHeader;

// VMesh archetype facet queried as Iids::g_VMeshLibrary.
// The library component exposes a different facet for the same IID.
struct IVMeshPart : IDAComponent
{
    // Draw every facegroup of the part.
    virtual bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                const Transform* xform, IMaterial* override) = 0;
    // Make the group VB/IB current; fills a VB listing {VB, FVF, base vertex} and an IB scratch
    // {IB, start index}.
    virtual bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) = 0;
    virtual VmeshRef* DACOM_API GetRef() = 0;
    virtual VmeshDataHeader* DACOM_API GetHeader() = 0;     // 0 without data
};

struct ISphereMesh : IDAComponent
{
    virtual int DACOM_API SetLODDistanceScale(float value) = 0;
    virtual int DACOM_API GetLODDistanceScale(float* out) = 0;
    virtual int DACOM_API NoOp05(void* arg) = 0;
    virtual int DACOM_API NoOp06(void* arg) = 0;
    virtual int DACOM_API SetMaxTessellationLevel(int value) = 0;
    virtual int DACOM_API GetMaxTessellationLevel(int* out) = 0;
    virtual int DACOM_API SetRadius(float value) = 0;
    virtual int DACOM_API GetRadius(float* out) = 0;
    virtual int DACOM_API RequestRebuild(void* arg) = 0;
    virtual int DACOM_API GetMaterialCount(int* outCount) = 0;
    virtual int DACOM_API SetMaterial(int index, IMaterial* material) = 0;
    virtual int DACOM_API GetMaterial(int index, IMaterial** out) = 0;
};

struct ITriMeshAnim : IDAComponent
{
    virtual void AdvanceUVAnimation(float dt) = 0;
};

// The g_VMeshLibrary loading face (DALib / MaterialLib::Load).
struct IVMeshLibrary : IDAComponent
{
    virtual void* DACOM_API Load(IFileSystem* file, int lodFilter) = 0;
    virtual void DACOM_API Unload(void* handle) = 0;
};

// IVMeshWire — see Render/IMesh.h (shared with FLMaterialsInternal.h).

// VMeshData leaf header. Facegroups (0xC each) follow at +0x10, then Indices ushorts, then the
// vertices (stride from Fvf). +0x01..+0x03 are unread.
#pragma pack(push, 1)
struct VmeshDataHeader
{
    // +0x00 bit0 set = facegroup-relative indices (VmeshGroup::EnsureIB);
    // clear = "mesh in old format" (VMeshDataLoad refuses it)
    unsigned char Flags;
    unsigned char Unread01[3];  // +0x01..+0x03 unread
    unsigned long PrimitiveType; // +0x04 IMaterial::Submit PrimType, IMesh GetFaceGroupPrimitiveType
    unsigned short FaceGroups;  // +0x08
    unsigned short Indices;     // +0x0A
    unsigned short Fvf;         // +0x0C
    unsigned short Vertices;    // +0x0E
};

// VMeshRef record 0x3C. +0x00 unread. +0x04 is the VMeshData CRC.
struct VmeshRef
{
    unsigned long Unread00;     // +0x00 unread
    unsigned long CRC;          // +0x04 VMeshData key (CFVMeshPart::HookUp)
    unsigned short VertexStart; // +0x08 VMeshFillChannelRecord / CFVMeshPart::Prepare
    unsigned short VertexCount; // +0x0A
    unsigned short IndexStart;  // +0x0C CFVMeshPart::Prepare / Draw
    unsigned short IndexCount;  // +0x0E IRenderableMesh GetIndexCount / CopyIndices
    unsigned short FacegroupStart; // +0x10
    unsigned short FacegroupCount; // +0x12
    unsigned long Bounds[6];    // +0x14 bounding box, copied out whole by IRenderComponent GetBounds
    Vector Center;              // +0x2C (CreateMeshInstance / GetCentroid)
    float Radius;               // +0x38 (CreateMeshInstance / SetInstanceExtent)
};

// Facegroup 0xC (header +0x10 + 12 * index).
struct VmeshFacegroup
{
    unsigned long MaterialCRC;  // +0x00 IMaterialLibrary FindMaterialByCRC key (CFVMeshPart::HookUp)
    unsigned short VertexBegin; // +0x04 added onto each index (VmeshGroup::EnsureIB), Submit Start
    unsigned short VertexEnd;   // +0x06 Submit Count = End - Begin + 1 (CFVMeshPart::Draw)
    unsigned short IndexCount;  // +0x08
    unsigned short Unread0A;    // +0x0A
};

// VWireData header 0x10 before the index array. +0x00/+0x02 unread.
struct VwireDataHeader
{
    unsigned short Unread00;    // +0x00
    unsigned short Unread02;    // +0x02
    unsigned long CRC;          // +0x04 VMeshData key (GetMeshData / Draw)
    unsigned short IBBias;      // +0x08 added to VmeshData::BaseVertex for SelectIB (Draw)
    unsigned short RemapCount;  // +0x0A unread in RendComp (the exe part cache reads it)
    unsigned short Count;       // +0x0C index count: CopyIndices and the draw count
    unsigned short NumVertices; // +0x0E IRPDraw numVertices
};
#pragma pack(pop)

static_assert(sizeof(VmeshDataHeader) == 0x10, "VMeshData header 0x10");

static_assert(sizeof(VmeshRef) == 0x3C, "VMeshRef 0x3C");
static_assert(sizeof(VmeshFacegroup) == 0xC, "facegroup 0xC");
static_assert(sizeof(VwireDataHeader) == 0x10, "VWireData header 0x10");
