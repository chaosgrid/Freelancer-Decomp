// Internal declarations of the renderer module: the render plugin and LOD set records, the
// shared VMesh data, group and key types, the retail FDUMP source paths, and the shared helper
// and global declarations (render pipeline, material library, math engine accessors).
//
// The g_TriMesh types are in g_TriMesh.h. The public interfaces are in src/include/render/rendcomp.h.
//
// Retail: RendComp.dll.

#pragma once

#include "render/rendcomp.h"
#include "render/slots.h"
#include "engine/engbase.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"
#include "readfile.h"
#include "x86math.h"

#include <cstddef>
#include <vector>

static const char* const g_FdumpFmtError = "%s(%d) : ERROR:General:%s";
static const char* const g_FdumpFmtWarning = "%s(%d) : WARNING:General:%s";
static const char* const g_FdumpFmtNotice = "%s(%d) : NOTICE:General:%s";
// Retail __FILE__ strings, each passed as FDUMP's file argument by the functions of its source file.
// .data 06c37048: the g_TriMesh plugin dtor FUN_06c21080.
static const char* const g_FileTriMesh =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\TriMesh\\TriMesh.cpp";
// .data 06c371b8: the g_TriMesh loader FUN_06c23fd0.
static const char* const g_FileTriMeshArchetype =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\TriMesh\\TriMeshArchetype.cpp";
// .data 06c37a38: every g_RenderManager FDUMP.
static const char* const g_FileRenderMgr =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\RenderMgr.cpp";
// .data 06c37550 / 06c37650 / 06c376c8 / 06c37778:
static const char* const g_FileVMeshData =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshData.cpp";
static const char* const g_FileVMeshLibrary =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshLibrary.cpp";
static const char* const g_FileVMeshWire =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshWire.cpp";
static const char* const g_FileVMPartArch =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMPartArch.cpp";
// rendcomp.dll .data 06c37450 (the sphere archetype load FUN_06c2aa50).
static const char* const g_FileSphereMeshArchetype =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\SphereMesh\\SphereMeshArchetype.cpp";

static const unsigned long REGISTER_PRIORITY = 0x80000000;
static const unsigned long HANDLE_FAIL = 0xFFFFFFFF;
static const float DEFAULT_LOD_DISTANCE = 1000000.0f;

// The base of the six RendComp factories, 0xC bytes {vptr, RefCount, Name}; the registrars in
// RendComp.cpp allocate each with operator new(0xC). Every factory has its own four-slot table:
// slots 0-2 are these three functions in all of them (LAB_06c221d0 QueryInterface, LAB_06c306b0
// AddRef, FUN_06c2a3a0 Release), slot 3 is the factory's own CreateInstance.
struct CDacomFactory : IComponentFactory
{
    CDacomFactory() : m_RefCount(0), m_Name(nullptr) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount;
    const char* m_Name;
};

// Table 06c367e8, registered inline in DllMain FUN_06c34080. CreateInstance in g_RenderManager.cpp.
struct CRenderManagerFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, FUN_06c34b90
};

// Table 06c360b0, registrar FUN_06c21a90. CreateInstance in TriMeshPlugin.cpp.
struct CTriMeshFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, LAB_06c22210
};

// Table 06c3629c, registrar FUN_06c2a000. CreateInstance in SphereMeshPlugin.cpp.
struct CSphereMeshFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, LAB_06c2a3d0
};

// Table 06c36414, registrar FUN_06c2dae0. CreateInstance in VMeshPlugin.cpp.
struct CVMeshPluginFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, LAB_06c2db50
};

// Table 06c364ac, registrar FUN_06c2ecf0. CreateInstance in g_VMeshLibrary.cpp.
struct CVMeshLibraryFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, LAB_06c2ed50
};

// Table 06c36520, registrar FUN_06c2f490. CreateInstance in g_VMeshWire.cpp.
struct CVMeshWireFactory final : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // slot 3, LAB_06c2f4e0
};

static_assert(sizeof(CDacomFactory) == 0xC, "RendComp factory 0xC");
static_assert(sizeof(CRenderManagerFactory) == 0xC && sizeof(CTriMeshFactory) == 0xC &&
                  sizeof(CSphereMeshFactory) == 0xC && sizeof(CVMeshPluginFactory) == 0xC &&
                  sizeof(CVMeshLibraryFactory) == 0xC && sizeof(CVMeshWireFactory) == 0xC,
              "every RendComp factory is the 0xC base");

// The 0x10 descriptor g_RenderManager's plugin loader (FUN_06c33a10) hands DACOM CreateInstance
// for every [g_RenderManager] name. The VMesh factory
// (LAB_06c2db50) requires exactly this size, and FUN_06c2d720 requires +8 and +0xC non-null.
struct RenderPluginDesc
{
    unsigned long size;         // +0x00 0x10
    const char* name;           // +0x04 the [g_RenderManager] line, cut at the first tab/space/';'
    IDAComponent* parent;       // +0x08 g_RenderManager +0x28 (the system container)
    IEngine* engine;            // +0x0C DAT_06c37d4c
};

static_assert(sizeof(RenderPluginDesc) == 0x10, "render plugin AGGDESC 0x10");

struct PluginNode
{
    PluginNode* next;
    PluginNode* prev;
    IRenderComponent* plugin;
};

// One LOD of a render archetype, retail 8 bytes {handle, plugin}: the entry ctor FUN_06c31e40
// seeds {-1, 0}, FUN_06c32020 / FUN_06c32000 write the two fields, FUN_06c31ff0 indexes them.
// The plugin pointer is a raw copy of the g_RenderManager plugin list value (no AddRef).
struct FLODEntry
{
    void* handle;             // +0x00
    IRenderComponent* plugin; // +0x04
};

// The value of g_RenderManager's archetype map (retail node+0x10, ctor FUN_06c31e60 zeroes it).
// Retail keeps two raw new[] arrays; the port keeps vectors with the same sizes: Entries holds
// LodCount entries, Switch LodCount + 1 switch distances (FUN_06c31f30).
struct FLODSet
{
    std::vector<FLODEntry> m_Entries; // +0x00
    int m_LODCount;                   // +0x04
    int m_CurrentLOD;                 // +0x08
    unsigned char m_Flag;            // +0x0C bit 0 of Set/GetArchetypeRootLODSelection
    std::vector<float> m_Switch;      // +0x10 Get/SetArchetypeLODRange, FUN_06c32040

    FLODSet() : m_LODCount(0), m_CurrentLOD(0), m_Flag(0) {}

    void Resize(int count);
    void Assign(const FLODSet& src);
    FLODEntry* Pick(float distance);
};

             // FUN_06c31f30
   // FUN_06c31eb0
    // FUN_06c32040

struct VmeshGroup;

// VMeshData, 0x38 bytes: operator new(0x38) + ctor FUN_06c2df60 in FUN_06c2dd20.
struct VmeshData
{
    unsigned long m_CRC;          // +0x00 DACOM_CRC::GetCRC32(Name)
    char* m_Name;                 // +0x04 _strdup of the .vms directory name (case kept)
    IMaterial** m_Materials;      // +0x08 one per facegroup, zeroed (FUN_06c2dd20)
    void* m_VertexBuffer;         // +0x0C the group's VB (FUN_06c2d4a0)
    unsigned long m_Fvf;          // +0x10 the group's FVF
    unsigned long m_BaseVertex;   // +0x14 first vertex of this mesh inside the group VB
    void* m_IndexBuffer;          // +0x18 the group's IB (FUN_06c2d5a0)
    unsigned long m_StartIndex;   // +0x1C first index of this mesh inside the group IB
    VmeshData* m_Next;           // +0x20 group list
    VmeshData* m_Prev;           // +0x24
    VmeshGroup* m_Group;         // +0x28
    int m_RefCount;               // +0x2C
    float m_SizeKib;              // +0x30 leaf size * (1/1024), "Memory_VMeshData" LogEvent
    VmeshDataHeader* m_Header;   // +0x34 the whole VMeshData leaf, owned

    int Release();

    // FUN_06c2df60. Defined in VMeshData.cpp.
    VmeshData* Construct(const char* name, unsigned long size);

    // FUN_06c2df00. Defined in VMeshData.cpp.
    void Destruct();
};

// Shared-buffer group, 0x28 bytes: operator new(0x28) + ten zero stores (LAB_06c2ee30).
struct VmeshGroup
{
    unsigned long m_VertexTotal;  // +0x00 sum of member Header->Vertices
    unsigned long m_IndexTotal;   // +0x04 sum of member Header->Indices
    unsigned long m_Fvf;          // +0x08 0 until the first member is added
    unsigned long m_Field0C;      // +0x0C TODO: zeroed at construction, no reader in the VMesh code
    unsigned long m_Field10;      // +0x10 TODO: zeroed at construction, no reader in the VMesh code
    void* m_VertexBuffer;         // +0x14
    void* m_IndexBuffer;          // +0x18
    VmeshData* m_First;          // +0x1C
    VmeshData* m_Last;           // +0x20
    int m_Count;                  // +0x24

    int EnsureVB();
    void DestroyVB();
    void DestroyIB();

    // FUN_06c2d460. Defined in g_VMeshLibrary.cpp.
    void ReleaseBuffers();

    // FUN_06c2d330. Defined in g_VMeshLibrary.cpp.
    bool Add(VmeshData* data);

                               // FUN_06c2dff0
                           // FUN_06c2d4a0
    int EnsureIB(unsigned long baseVertex);
};

// The {name, crc} pair FUN_06c2e720 takes; only +4 is read.
struct VmeshKey
{
    const char* name;
    unsigned long crc;
};

static_assert(offsetof(VmeshData, m_Group) == 0x28, "VMeshData+0x28 group");
static_assert(offsetof(VmeshData, m_Header) == 0x34, "VMeshData+0x34 header");
static_assert(sizeof(VmeshData) == 0x38, "VMeshData 0x38");
static_assert(sizeof(VmeshGroup) == 0x28, "VMesh group 0x28");

// FDUMP(Flags, "%s(%d) : <severity>:General:%s", File, Line, Message) exactly as retail pushes it.
void RendCompFdumpAt(int flags, const char* file, int line, const char* message);

void ReleaseIf(IDAComponent* object);

// FUN_06c34e60: DACOM_Acquire, then ICOManager +0xC CreateInstance({0xC, "3DMathEngine", 0},
// &Out), and Out is returned. No cache and no checks. Every retail caller caches the result in
// its own global and calls this only while that global is null -- MathEngineCached(Slot).
CI3DMathEngine* AcquireMathEngine();

// The four per-caller caches (.data, zero-initialised).
extern CI3DMathEngine* g_MathTriMeshDraw; // DAT_06c37cc0: g_TriMesh draw FUN_06c294f0 (4 sites)
extern CI3DMathEngine* g_MathSphere;      // DAT_06c37cc8: sphere draw (9 sites)
extern CI3DMathEngine* g_MathVMesh;       // DAT_06c37d44: VMesh draw LAB_06c319e0 (4 sites)
extern CI3DMathEngine* g_MathRenderMgr;   // DAT_06c37d48: g_RenderManager (6 sites)

// The inline pattern at every call site: `if (Cache == 0) Cache = FUN_06c34e60(); use Cache`.
inline CI3DMathEngine* MathEngineCached(CI3DMathEngine*& cache)
{
    if (cache == nullptr)
        cache = AcquireMathEngine();
    return cache;
}

// Materials use the shared vertex/index submission records.

void PipelineApplySubmit(ICamera* camera, InstanceIndex inst, const void* extraXform,
                         const Transform** outCameraView, const Transform** outWorld); // FUN_06c294f0 part
void VectorNegate3(const Vector* src, Vector* dest);                     // FUN_06c33090
Matrix* TransposeXform3X3(const Transform* src, Matrix* dest);             // FUN_06c330b0
Vector* TransformPoint3(Vector* dest, const Transform* xform, const Vector* point); // FUN_06c33100

// VMeshData layer (src/RendComp/VMeshData.cpp).
VmeshData* VMeshDataLoad(IFileSystem* file, const char* name);   // FUN_06c2dd20
VmeshData* VMeshDataFind(const VmeshKey* key);                  // FUN_06c2e720
int VMeshDataAddRef(VmeshData* data);                            // FUN_06c2dfe0
 // FUN_06c2d5a0
                     // FUN_06c2d480
                     // FUN_06c2d490

// DAT_06c37ce0 triples {channelId, fvfTestMask, elemByteSize}, filled lazily by the first
// channel query (flag DAT_06c37d70).
struct VmeshChannelRecord
{
    void* pointer;              // +0x00 first element of the channel
    int elemBytes;              // +0x04 table entry +8
    int stride;                 // +0x08 FVF vertex stride
    int indexArray;             // +0x0C index array ptr (left unwritten by VMeshFillChannelRecord; matches RpVertexStream)
    int vertexCount;            // +0x10
};

bool VMeshChannelPresent(unsigned long fvf, unsigned int channelID);
int VMeshChannelByteOffset(unsigned long fvf, unsigned int channelID);
int VMeshGroupRemove(VmeshGroup* group, VmeshData* data); // g_VMeshLibrary.cpp
unsigned int VMeshFvfStride(unsigned long fvf);
// FUN_06c2e020 (VertexStart 0, VertexCount Header->Vertices) and FUN_06c31500 (the VMeshRef's
// range): false and Out untouched when the channel is absent.
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            VmeshChannelRecord* out);
// FUN_06c2e510 / FUN_06c31730: the 0x70 vertex-source descriptor.
void VMeshBuildVertexDesc(const VmeshDataHeader* header, unsigned long vertexStart,
                          unsigned long vertexCount, RpVertexSrcDesc* out);

extern IRenderPipeline* g_Pipeline;
extern IRPDraw* g_Draw;
extern IRPIndexBuffer* g_IndexBuffer;
extern IRPVertexBuffer* g_VertexBuffer;
extern IVertexBufferManager* g_VBManager;
extern IMaterialLibrary* g_MaterialLibrary;
extern IEngine* g_Engine;
