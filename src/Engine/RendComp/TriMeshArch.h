// Declarations of the g_TriMesh archetype: vertex streams, face groups, triangle classes and the
// UV animation state of a g_TriMesh instance.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#pragma once

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h" // IMaterialLibrary (archetype +0x21C)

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

// CTriMeshArch::Flags (+0xA8).
enum TriMeshArchFlag : unsigned long
{
    TRI_MESH_ARCH_LOADED = 0x1,
    TRI_MESH_ARCH_SPHERE_CACHED = 0x2,
    TRI_MESH_ARCH_BOX_CACHED = 0x4,
    TRI_MESH_ARCH_CENTER_CACHED = 0x8 // GetCenter records and tests 0x8 (retail tests 0x2, FUN_06c25d40)
};

// One face group: operator new(0x40) + FUN_06c276a0 (Type 4, Bucket 4, every other dword 0).
// Copy ctor FUN_06c276e0, assignment FUN_06c27780, dtor FUN_06c27720.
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

    unsigned long Type;             // +0x00 D3D primitive type: 4 list, 5 strip
    unsigned long MaterialCRC;         // +0x04 CRC of the lower-cased "Material_name"
    IMaterial* Material;               // +0x08 bound by the hook-up (LAB_06c262a0)
    void* MaterialContext;             // +0x0C IMesh Get/SetFaceGroupMaterialContext; Draw passes
                                       //       it into submit ctx+0x20.
    unsigned long MinIndex;            // +0x10 FUN_06c279a0: smallest raw index, subtracted out
    unsigned long MaxIndex;            // +0x14 FUN_06c279a0: largest raw index
    unsigned short* Indices;           // +0x18 "Face_indices" / "Tristrip_indices", rebased
    unsigned long IndexCount;
    unsigned short* EdgeIndices;       // +0x20 "Edge_indices" (position indices, FUN_06c26700)
    float* EdgeAngles;                 // +0x24 "Edge_angles", EdgeCount / 2 entries
    unsigned long EdgeCount;
    RpVertexSrcDesc* Vertices;        // +0x2C the vertex source this group draws from
    RpVertexSrcDesc* SharedVertices;  // +0x30 the archetype's +0x1C; == Vertices when shared
    unsigned long* ExtraIndexCounts;   // +0x34 new(0x10) (FUN_06c29000): per extra stream count
    RpVertexStream* ExtraStreams;     // +0x38 new(0x50): four streams, IMesh channels 0x4000..
    unsigned long Bucket;              // +0x3C hook-up sort key 0..4 (IMaterial flags)

    // FUN_06c25e30. Defined in TriMeshArch.cpp.
    const unsigned long** ChannelIndexArray(unsigned long channel);
};

// The UV0 animation block at archetype +0x8C (seven dwords, zeroed by the ctor and the reset).
// Retail size 0x1c.
struct TriMeshUVAnim
{
    unsigned long LookupCount;  // +0x00 (+0x8C) "UV0_anim_lookup" entries
    long* Lookup;               // +0x04 (+0x90) vertex slot per entry, -1 = skip
    unsigned long FrameCount;   // +0x08 (+0x94) "UV0_frame_count"
    float* Frames;              // +0x0C (+0x98) "UV0_anim": LookupCount (u, v) pairs per frame
    float Fps;                  // +0x10 (+0x9C) "UV0_fps"
    unsigned long Interpolate;  // +0x14 (+0xA0) "UV0_interpolate"
    float Period;               // +0x18 (+0xA4) (FrameCount - 1) / Fps
};

// Group-level helpers (cdecl / thiscall in retail).
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source);                // new + FUN_06c276e0
void TriMeshStreamFree(RpVertexStream* stream);
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest,
                       unsigned long indexCount);
void TriMeshDescFree(RpVertexSrcDesc* desc);
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest); // FUN_06c29190
RpVertexSrcDesc* TriMeshDescNew();
TriMeshGroup* TriMeshGroupNew();

class CTriMeshAnim;

class CTriMeshArch : public IMesh
{
public:
    // +0x04: vtable PTR_LAB_06c36134 (4 slots). QI/AddRef/Release are the this-4 thunks
    // LAB_06c27660 / LAB_06c27670 (FUN_06c2b100 = 1).
    class CHookFacet : public IMatHookUp
    {
    private:
        CTriMeshArch* m_Owner;

    public:
        explicit CHookFacet(CTriMeshArch* inOwner) : m_Owner(inOwner) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        int DACOM_API HookUpMaterials() override; // LAB_06c262a0
    };

    // +0x08: vtable PTR_LAB_06c36118 (7 slots). QI/AddRef/Release are the this-8 thunks
    // LAB_06c27680 / LAB_06c27690.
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
    // +0x0C..+0x18: VC6 std::vector<TriMeshGroup*> (allocator byte, first, last, end).
    std::vector<TriMeshGroup*> m_Groups;
public:
    RpVertexSrcDesc Vertices;             // +0x1C the shared vertex source (loader, FUN_06c25140)
private:
    TriMeshUVAnim m_UVAnim;
    unsigned long m_Flags;                   // +0xA8 TriMeshArchFlag: bit0 loaded, bit1 sphere cached, bit2 box
                                           //       cached, bit3 centroid computed
    char m_Name[0x104];                      // +0xAC the node path (IFileSystem +0xA4)
    Vector m_Center;
    float m_Box[6];                          // +0x1BC max x, min x, max y, min y, max z, min z
    Vector m_SphereCenter;
    float m_SphereRadius;                    // +0x1E0 -1.0f after a reset
    void* m_PrebuiltVertexBuffer;            // +0x1E4 handed to Draw via GetPrebuiltListing as a
                                           //       ready vertex listing; only ever zeroed in retail.
    // +0x1E8 the edit cursor, retail a Group** into the vector; the port keeps the index and
    // treats Cursor == Groups.size() as retail's "cursor == end".
    size_t m_Cursor;
    unsigned long m_LockedMask;              // +0x1EC channels locked by LockFaceGroupChannels
    unsigned short* m_Locked[10];            // +0x1F0..+0x214 per-channel locked index copies
    int m_EditMode;                          // +0x218 OpenFaceGroup mode (2 = private geometry)
    IMaterialLibrary* m_MaterialLibrary;     // +0x21C DAT_06c37d54 (loader FUN_06c26d90)
    IRenderPipeline* m_Pipeline;
    IVertexBufferManager* m_VBManager;

public:
    CTriMeshArch();                       // FUN_06c22440
    ~CTriMeshArch();                       // FUN_06c22550

    bool CursorAtEnd() const { return m_Cursor == m_Groups.size(); }

    // Non-interface members (thiscall in retail).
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
    int PrivatizeCursorGroup();                                      // FUN_06c26610
    int ShareGroupVertices(bool all);

    // IDAComponent (FUN_06c26530 / FUN_06c2b100).
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // IMesh, table PTR_FUN_06c36148.
    int DACOM_API ResetMesh() override;                                           // FUN_06c225f0
    int DACOM_API NoOp() override;
    int DACOM_API RefreshMaterials(unsigned long flags) override;                        // FUN_06c22620
    int DACOM_API RejectOperation(void* a) override;                                    // LAB_06c22650
    int DACOM_API RejectOperation() override;                                           // FUN_06c22660
    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index, int mode) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API AddFaceGroup(void* a) override;                                   // FUN_06c22740
    int DACOM_API RemoveFaceGroup(int index) override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override;                    // LAB_06c22880
    int DACOM_API GetFaceGroupMaterialContext(void** out) override;
    int DACOM_API SetFaceGroupMaterialContext(void* a) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;                       // FUN_06c229c0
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
