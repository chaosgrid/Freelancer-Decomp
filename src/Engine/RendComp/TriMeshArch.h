// Declarations of the g_TriMesh archetype: vertex streams, face groups, triangle classes and the
// UV animation state of a g_TriMesh instance.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

#include <cstddef>
#include <vector>

struct IMaterial;

enum TriMeshTriangleClass : unsigned long
{
    TRI_MESH_TRIANGLE_ALL_FRONT = 0x1,
    TRI_MESH_TRIANGLE_ALL_BACK = 0x2,
    TRI_MESH_TRIANGLE_FRONT_FRONT_BACK = 0x88,
    TRI_MESH_TRIANGLE_FRONT_BACK_FRONT = 0x108,
    TRI_MESH_TRIANGLE_FRONT_BACK_BACK = 0x18,
    TRI_MESH_TRIANGLE_BACK_BACK_FRONT = 0x48,
    TRI_MESH_TRIANGLE_BACK_FRONT_BACK = 0x28,
    TRI_MESH_TRIANGLE_BACK_FRONT_FRONT = 0x208,
};

// The bits of a ClassifyTriangle result that mark the corner pattern of a straddling triangle:
// TRI_MESH_TRIANGLE_STRADDLES is set in every mixed class, and the second bit names the pattern
// (the class names above are Straddles | pattern).
enum TriMeshTriangleClassBit : unsigned long
{
    TRI_MESH_TRIANGLE_STRADDLES = 0x8,
    TRI_MESH_PATTERN_FRONT_BACK_BACK = 0x10,
    TRI_MESH_PATTERN_BACK_FRONT_BACK = 0x20,
    TRI_MESH_PATTERN_BACK_BACK_FRONT = 0x40,
    TRI_MESH_PATTERN_FRONT_FRONT_BACK = 0x80,
    TRI_MESH_PATTERN_FRONT_BACK_FRONT = 0x100,
    TRI_MESH_PATTERN_BACK_FRONT_FRONT = 0x200
};

// CTriMeshArch::m_Flags.
enum TriMeshArchFlag : unsigned long
{
    TRI_MESH_ARCH_LOADED = 0x1,
    TRI_MESH_ARCH_SPHERE_CACHED = 0x2,
    TRI_MESH_ARCH_BOX_CACHED = 0x4,
    // GetCenter records and tests it; the original tests TRI_MESH_ARCH_SPHERE_CACHED instead.
    TRI_MESH_ARCH_CENTER_CACHED = 0x8
};

// One face group: Initialize sets Type 4, Bucket 4 and everything else 0.
struct TriMeshGroup
{
    static constexpr unsigned long EXTRA_STREAM_COUNT = 4;

    void Initialize();
    void ReleaseResources();
    void CopyFrom(const TriMeshGroup* source);
    void SetIndices(unsigned long count, const unsigned short* source);
    void SetEdges(unsigned long count, const unsigned short* indices, const float* angles);
    void Rebase();
    void Unrebase();
    void CopyHeader(const TriMeshGroup* source);
    bool HasChannels(unsigned long channels) const;
    void ConvertStripToList();
    void PrivatizeVertices();
    void CopyTriangles(const TriMeshGroup* source, const unsigned long* classes, unsigned long wanted, unsigned long count);
    unsigned long ClassifyTriangle(int triangle, const float* plane, float planeD) const;
    void ClipStraddling(TriMeshGroup* front, TriMeshGroup* back, const unsigned long* classes, int straddleCount) const;

    void AllocateExtraStreams();
    void FreeExtraStreams();

    // Stores the index after the last one and counts it.
    void AppendIndex(unsigned short index);

    unsigned long Type;             // D3D primitive type: 4 list, 5 strip
    unsigned long MaterialCRC;         // CRC of the lower-cased "Material_name"
    IMaterial* Material;               // bound by the hook-up (HookUpMaterials)
    // IMesh Get/SetFaceGroupMaterialContext; Draw passes it into the submit context's
    // MaterialContext.
    void* MaterialContext;
    unsigned long MinIndex;            // Rebase: smallest raw index, subtracted out
    unsigned long MaxIndex;            // Rebase: largest raw index
    unsigned short* Indices;           // "Face_indices" / "Tristrip_indices", rebased
    unsigned long IndexCount;
    unsigned short* EdgeIndices;       // "Edge_indices" (position indices)
    float* EdgeAngles;                 // "Edge_angles", EdgeCount / 2 entries
    unsigned long EdgeCount;
    RpVertexSrcDesc* Vertices;        // the vertex source this group draws from
    RpVertexSrcDesc* SharedVertices;  // the archetype's Vertices; == Vertices when shared
    unsigned long* ExtraIndexCounts;   // AllocateExtraStreams: per extra stream count
    RpVertexStream* ExtraStreams;     // four streams, IMesh channels 0x4000..
    unsigned long Bucket;              // hook-up sort key 0..4 (IMaterial flags)

    // Defined in TriMeshArch.cpp.
    const unsigned long** ChannelIndexArray(unsigned long channel);
};

// The UV0 animation block of the archetype (zeroed by the constructor and the reset).
struct TriMeshUVAnim
{
    unsigned long LookupCount;  // "UV0_anim_lookup" entries
    long* Lookup;               // vertex slot per entry, -1 = skip
    unsigned long FrameCount;   // "UV0_frame_count"
    float* Frames;              // "UV0_anim": LookupCount (u, v) pairs per frame
    float Fps;                  // "UV0_fps"
    unsigned long Interpolate;  // "UV0_interpolate"
    float Period;               // (FrameCount - 1) / Fps
};

// Group-level helpers.
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source);
void TriMeshStreamFree(RpVertexStream* stream);
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest,
                       unsigned long indexCount);
void TriMeshDescFree(RpVertexSrcDesc* desc);
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest);
RpVertexSrcDesc* TriMeshDescNew();
TriMeshGroup* TriMeshGroupNew();

class CTriMeshAnim;

class CTriMeshArch : public IMesh
{
public:
    // The IMatHookUp facet. QueryInterface forwards to the archetype; AddRef and Release
    // return 1.
    class CHookFacet : public IMatHookUp
    {
    private:
        CTriMeshArch* m_Owner;

    public:
        explicit CHookFacet(CTriMeshArch* inOwner) : m_Owner(inOwner) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        int DACOM_API HookUpMaterials() override;
    };

    // The IRenderableMesh facet. QueryInterface forwards to the archetype; AddRef and Release
    // return 1.
    class CRenderableFacet : public IRenderableMesh
    {
    private:
        CTriMeshArch* m_Owner;

    public:
        explicit CRenderableFacet(CTriMeshArch* inOwner) : m_Owner(inOwner) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        int DACOM_API GetVertexCount(int* out) override;
        int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) override;
        int DACOM_API GetIndexCount(int* out) override;
        int DACOM_API CopyIndices(unsigned short** dest, int count) override;
    };

    int HookUpMaterials() { return m_HookFacet.HookUpMaterials(); }
    const std::vector<TriMeshGroup*>& GetGroups() const { return m_Groups; }
    const TriMeshUVAnim& GetUVAnim() const { return m_UVAnim; }

private:
    CHookFacet m_HookFacet;
    CRenderableFacet m_RenderableFacet;
    std::vector<TriMeshGroup*> m_Groups;
public:
    RpVertexSrcDesc Vertices;             // the shared vertex source (Load, CompactVertices)
private:
    TriMeshUVAnim m_UVAnim;
    // TriMeshArchFlag: bit0 loaded, bit1 sphere cached, bit2 box cached, bit3 centroid computed.
    unsigned long m_Flags;
    char m_Name[0x104];                      // the node path
    Vector m_Center;
    float m_Box[6];                          // max x, min x, max y, min y, max z, min z
    Vector m_SphereCenter;
    float m_SphereRadius;                    // -1.0f after a reset
    // Handed to Draw via GetPrebuiltListing as a ready vertex listing; the original only ever
    // zeroes it.
    void* m_PrebuiltVertexBuffer;
    // The edit cursor, an index into m_Groups; m_Cursor == m_Groups.size() means none is open.
    size_t m_Cursor;
    unsigned long m_LockedMask;              // channels locked by LockFaceGroupChannels
    unsigned short* m_Locked[10];            // per-channel locked index copies
    int m_EditMode;                          // OpenFaceGroup mode (2 = private geometry)
    IMaterialLibrary* m_MaterialLibrary;     // set by Load
    IRenderPipeline* m_Pipeline;
    IVertexBufferManager* m_VBManager;

public:
    CTriMeshArch();
    ~CTriMeshArch();

    bool CursorAtEnd() const { return m_Cursor == m_Groups.size(); }

    // Non-interface members.
    int Reset();
    int Load(IFileSystem* file, IRenderPipeline* inPipeline, IVertexBufferManager* inVBManager,
             IMaterialLibrary* inLibrary, int tristrips);
    int Clone(CTriMeshArch** out);
    int SplitByPlane(const float* plane, float planeD, unsigned char splitFlags,
                     CTriMeshArch** outFront, CTriMeshArch** outBack);
    int CompactVertices();
    int GetBox(float* out);
    int GetSphere(Vector* outCenter, float* outRadius);
    int GetCenter(Vector* out);
    int LockChannel(unsigned long channel);
    int UnlockChannel(unsigned long channel);
    int LockEdgeAngles();
    int UnlockEdgeAngles();
    int TriangleCount();
    int VertexCount();
    bool GetPrebuiltListing(void** out);
    int PrivatizeCursorGroup();
    int ShareGroupVertices(bool all);

    // IDAComponent.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // IMesh.
    int DACOM_API ResetMesh() override;
    int DACOM_API NoOp() override;
    int DACOM_API RefreshMaterials(unsigned long flags) override;
    int DACOM_API RejectOperation(void* a) override;
    int DACOM_API RejectOperation() override;
    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index, int mode) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API AddFaceGroup(void* a) override;
    int DACOM_API RemoveFaceGroup(int index) override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override;
    int DACOM_API GetFaceGroupMaterialContext(void** out) override;
    int DACOM_API SetFaceGroupMaterialContext(void* a) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(int channel, void** a, void** b, void** c, void** d) override;
    int DACOM_API SetFaceGroupData(int channel, void* a, void* b, void* c, void* d) override;
    int DACOM_API GetFaceGroupIndices(int channel, void** a, void** b) override;
    int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) override;
    int DACOM_API GetFaceGroupIndexCount(int selector, void** out) override;
    int DACOM_API SetFaceGroupIndexCount(int selector, int count) override;
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override;
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override;

    // Defined in TriMesh.cpp.
    int CreateInstance(InstanceIndex instID, CTriMeshAnim** out);
};
