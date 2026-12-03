// The g_TriMesh archetype (CTriMeshArch) and its face groups: reading the mesh from its UTF file
// (vertex streams, corner indices), the face group editing interface (open a group, set its
// material and indices, lock channels), edge angles, and triangle classification and clipping.
// Declared in TriMeshArch.h.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// ---------------------------------------------------------------------------------------
// Streams and descriptors
// ---------------------------------------------------------------------------------------

// FUN_06c23dc0 (cdecl): delete the element and index arrays, zero all five dwords.
void TriMeshStreamFree(RpVertexStream* stream)
{
    delete[] stream->base;
    delete[] (const unsigned char*)stream->indexArray;
    stream->base = nullptr;
    stream->byteSize = 0;
    stream->stride = 0;
    stream->indexArray = nullptr;
    stream->count = 0;
}

// FUN_06c24c60 (cdecl; source, dest, index count): byteSize / Stride / Count copied; the elements
// (Count * Stride bytes) and the index array (IndexCount dwords) duplicated when present.
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest, unsigned long indexCount)
{
    dest->byteSize = source->byteSize;
    dest->stride = source->stride;
    dest->count = source->count;
    if (source->base != nullptr)
    {
        unsigned char* elements = new unsigned char[source->count * source->stride];
        dest->base = elements;
        std::memcpy(elements, source->base, source->count * source->stride);
    }
    else
        dest->base = nullptr;
    if (source->indexArray != nullptr)
    {
        void* indices = new unsigned char[indexCount * 4];
        dest->indexArray = (unsigned long*)indices;
        std::memcpy(indices, source->indexArray, indexCount * 4);
    }
    else
        dest->indexArray = nullptr;
}

// FUN_06c23f90 (cdecl): free the five streams, then zero the whole 0x70 descriptor.
void TriMeshDescFree(RpVertexSrcDesc* desc)
{
    TriMeshStreamFree(&desc->position);
    TriMeshStreamFree(&desc->normal);
    TriMeshStreamFree(&desc->diffuse);
    TriMeshStreamFree(&desc->tex[0]);
    TriMeshStreamFree(&desc->tex[1]);
    std::memset(desc, 0, sizeof(RpVertexSrcDesc));
}

// FUN_06c29190 / FUN_06c24be0 (cdecl; source, dest; two identical bodies): Flags, srcFvf and
// srcCount copied, each stream duplicated with srcCount indices.
static void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest)
{
    dest->flags = source->flags;
    dest->srcFvf = source->srcFvf;
    dest->srcCount = source->srcCount;
    TriMeshStreamCopy(&source->position, &dest->position, source->srcCount);
    TriMeshStreamCopy(&source->normal, &dest->normal, source->srcCount);
    TriMeshStreamCopy(&source->diffuse, &dest->diffuse, source->srcCount);
    TriMeshStreamCopy(&source->tex[0], &dest->tex[0], source->srcCount);
    TriMeshStreamCopy(&source->tex[1], &dest->tex[1], source->srcCount);
}

static RpVertexSrcDesc* TriMeshDescNew()
{
    return new RpVertexSrcDesc{};
}

// FUN_06c29250 (cdecl; desc, channel bits): false when a requested channel has no index array
// (1 position +0x10, 8 normal +0x24, 2 tex0 +0x4C, 4 tex1 +0x60, 0x10 diffuse +0x38).
static bool TriMeshDescHasIndexArrays(const RpVertexSrcDesc* desc, unsigned char channels)
{
    if ((channels & MESH_CHANNEL_POSITION) != 0 && desc->position.indexArray == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_NORMAL) != 0 && desc->normal.indexArray == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_TEX0) != 0 && desc->tex[0].indexArray == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_TEX1) != 0 && desc->tex[1].indexArray == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_DIFFUSE) != 0 && desc->diffuse.indexArray == nullptr)
        return false;
    return true;
}

// ---------------------------------------------------------------------------------------
// Face groups
// ---------------------------------------------------------------------------------------

// FUN_06c276a0.
void TriMeshGroup::Initialize()
{
    m_Type = D3DPT_TRIANGLELIST;
    m_MaterialCRC = 0;
    m_Material = nullptr;
    m_MaterialContext = nullptr;
    m_MinIndex = 0;
    m_MaxIndex = 0;
    m_Indices = nullptr;
    m_IndexCount = 0;
    m_EdgeIndices = nullptr;
    m_EdgeAngles = nullptr;
    m_EdgeCount = 0;
    m_Bucket = 4;
    m_Vertices = nullptr;
    m_SharedVertices = nullptr;
    m_ExtraIndexCounts = nullptr;
    m_ExtraStreams = nullptr;
}

static TriMeshGroup* TriMeshGroupNew()
{
    TriMeshGroup* group = new TriMeshGroup;
    group->Initialize();
    return group;
}

// FUN_06c29000 (thiscall): with no extra streams yet, a zeroed 0x10 count block (+0x34) and a
// zeroed 0x50 block of four streams (+0x38).
void TriMeshGroup::AllocateExtraStreams()
{
    if (m_ExtraStreams != nullptr)
        return;
    m_ExtraIndexCounts = new unsigned long[EXTRA_STREAM_COUNT]{};
    m_ExtraStreams = new RpVertexStream[EXTRA_STREAM_COUNT]{};
}

// FUN_06c29040 (thiscall).
void TriMeshGroup::FreeExtraStreams()
{
    if (m_ExtraStreams == nullptr)
        return;
    delete[] m_ExtraIndexCounts;
    m_ExtraIndexCounts = nullptr;
    for (unsigned long index = 0; index < EXTRA_STREAM_COUNT; ++index)
        TriMeshStreamFree(&m_ExtraStreams[index]);
    delete[] m_ExtraStreams;
    m_ExtraStreams = nullptr;
}

// FUN_06c27910 (thiscall): Count ushorts and, with angles, Count / 2 floats.
void TriMeshGroup::SetEdges(unsigned long count, const unsigned short* indices, const float* angles)
{
    delete[] (const unsigned char*)m_EdgeIndices;
    m_EdgeIndices = nullptr;
    delete[] (const unsigned char*)m_EdgeAngles;
    m_EdgeAngles = nullptr;
    m_EdgeCount = 0;
    if (count == 0)
        return;
    m_EdgeIndices = (unsigned short*)new unsigned char[count * 2];
    std::memcpy(m_EdgeIndices, indices, count * 2);
    if (angles != nullptr)
    {
        const unsigned long bytes = (count >> 1) * 4;
        m_EdgeAngles = (float*)new unsigned char[bytes];
        std::memcpy(m_EdgeAngles, angles, bytes);
    }
    m_EdgeCount = count;
}

// FUN_06c278b0 (thiscall).
void TriMeshGroup::SetIndices(unsigned long count, const unsigned short* source)
{
    delete[] (const unsigned char*)m_Indices;
    m_Indices = nullptr;
    if (count != 0)
    {
        m_Indices = (unsigned short*)new unsigned char[count * 2];
        std::memcpy(m_Indices, source, count * 2);
    }
    m_MinIndex = 0;
    m_MaxIndex = 0;
    m_IndexCount = count;
}

// FUN_06c27a20 (thiscall).
void TriMeshGroup::Unrebase()
{
    if (m_MinIndex == 0)
        return;
    for (unsigned long index = 0; index < m_IndexCount; ++index)
        m_Indices[index] = (unsigned short)(
            m_Indices[index] + (unsigned short)m_MinIndex);
    m_MinIndex = 0;
}

// FUN_06c279a0 (thiscall): FUN_06c27a20, then Min/Max seeded from the first and the last index
// (read even when IndexCount is 0, as retail), widened over every index, and Min subtracted.
void TriMeshGroup::Rebase()
{
    Unrebase();
    unsigned short* indices = this->m_Indices;
    const unsigned long count = m_IndexCount;
    const unsigned short first = indices[0];
    const unsigned short last = indices[count - 1];
    m_MinIndex = (first < last) ? first : last;
    m_MaxIndex = (first >= last) ? first : last;
    for (unsigned long index = 0; index < count; ++index)
    {
        const unsigned long value = indices[index];
        if (value < m_MinIndex)
            m_MinIndex = value;
        else if (value > m_MaxIndex)
            m_MaxIndex = value;
    }
    for (unsigned long index = 0; index < count; ++index)
        indices[index] = (unsigned short)(indices[index] - (unsigned short)m_MinIndex);
}

// FUN_06c27720.
void TriMeshGroup::ReleaseResources()
{
    SetEdges(0, nullptr, nullptr);
    if (m_Vertices != m_SharedVertices)
    {
        TriMeshDescFree(m_Vertices);
        delete m_Vertices;
    }
    m_Vertices = nullptr;
    m_SharedVertices = nullptr;
    FreeExtraStreams();
    delete[] (const unsigned char*)m_Indices;
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
}

// FUN_06c27780.
void TriMeshGroup::CopyFrom(const TriMeshGroup* source)
{
    SetIndices(source->m_IndexCount, source->m_Indices);
    SetEdges(source->m_EdgeCount, source->m_EdgeIndices, source->m_EdgeAngles);
    m_Type = source->m_Type;
    m_MinIndex = source->m_MinIndex;
    m_MaxIndex = source->m_MaxIndex;
    m_MaterialCRC = source->m_MaterialCRC;
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
    m_Material = source->m_Material;
    if (m_Material != nullptr)
        m_Material->AddRef();
    m_MaterialContext = source->m_MaterialContext;
    m_SharedVertices = source->m_SharedVertices;
    m_Bucket = source->m_Bucket;
    if (source->m_Vertices != source->m_SharedVertices)
    {
        m_Vertices = TriMeshDescNew();
        TriMeshDescCopy(source->m_Vertices, m_Vertices);
    }
    else
        m_Vertices = source->m_Vertices;
    if (source->m_ExtraStreams != nullptr)
    {
        if (m_ExtraStreams != nullptr)
        {
            for (int index = 0; index < 4; ++index)
                TriMeshStreamFree(&m_ExtraStreams[index]);
        }
        else
            AllocateExtraStreams();
        for (int index = 0; index < 4; ++index)
        {
            m_ExtraIndexCounts[index] = source->m_ExtraIndexCounts[index];
            TriMeshStreamCopy(&source->m_ExtraStreams[index], &m_ExtraStreams[index],
                              source->m_ExtraIndexCounts[index]);
        }
    }
    else if (m_ExtraStreams != nullptr)
        FreeExtraStreams();
}

// operator new(0x40) + FUN_06c276e0 (the copy ctor: FUN_06c276a0, then FUN_06c27780).
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source)
{
    TriMeshGroup* group = TriMeshGroupNew();
    group->CopyFrom(source);
    return group;
}

// FUN_06c27a50 (thiscall).
void TriMeshGroup::CopyHeader(const TriMeshGroup* source)
{
    m_Type = source->m_Type;
    m_MaterialCRC = source->m_MaterialCRC;
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
    m_Material = source->m_Material;
    if (m_Material != nullptr)
        m_Material->AddRef();
    m_MaterialContext = source->m_MaterialContext;
}

// FUN_06c28f50 (thiscall).
bool TriMeshGroup::HasChannels(unsigned long channels) const
{
    if ((channels & MESH_CHANNEL_EDGE_INDICES) != 0 && m_EdgeIndices == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_EDGE_ANGLES) != 0 && m_EdgeAngles == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_EXTRA0) != 0 &&
        (m_ExtraStreams == nullptr || m_ExtraStreams[0].indexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA1) != 0 &&
        (m_ExtraStreams == nullptr || m_ExtraStreams[1].indexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA2) != 0 &&
        (m_ExtraStreams == nullptr || m_ExtraStreams[2].indexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA3) != 0 &&
        (m_ExtraStreams == nullptr || m_ExtraStreams[3].indexArray == nullptr))
        return false;
    return TriMeshDescHasIndexArrays(m_Vertices, (unsigned char)channels);
}

// FUN_06c29090 (thiscall): a type-5 strip becomes a type-4 list. Degenerate triangles are
// dropped, odd strip positions swap the last two corners.
void TriMeshGroup::ConvertStripToList()
{
    if (m_Type != D3DPT_TRIANGLESTRIP)
        return;
    const unsigned long triangleSlots = m_IndexCount - 2;
    unsigned short* list = (unsigned short*)new unsigned char[triangleSlots * 3 * 2];
    const unsigned short* strip = m_Indices;
    unsigned long written = 0;
    for (unsigned long index = 0; index < triangleSlots; ++index)
    {
        const unsigned short a = strip[index];
        const unsigned short b = strip[index + 1];
        const unsigned short c = strip[index + 2];
        if (a == b || b == c || c == a)
            continue;
        list[written] = a;
        if ((index & 1) != 0)
        {
            list[written + 1] = c;
            list[written + 2] = b;
        }
        else
        {
            list[written + 1] = b;
            list[written + 2] = c;
        }
        written += 3;
    }
    m_IndexCount = written;
    delete[] (const unsigned char*)m_Indices;
    m_Indices = (unsigned short*)new unsigned char[written * 2];
    std::memcpy(m_Indices, list, written * 2);
    delete[] (const unsigned char*)list;
    m_Type = D3DPT_TRIANGLELIST;
}

// UTF readers.

static const Genresult TRI_MESH_READ_FAILED = (Genresult)0x80004005;

// FUN_06c249d0 (file, name, buffer size, buffer): at most Size - 1 bytes; success needs the read
// to report exactly that many, and then terminates the string.
static Genresult TriMeshReadString(IFileSystem* file, const char* name, unsigned long size, char* buffer)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    int ok = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        unsigned long length = file->GetSize((unsigned long)handle, 0);
        if (length >= size - 1)
            length = size - 1;
        unsigned long readCount = 0;
        if (file->Read((unsigned long)handle, buffer, length, &readCount, 0) != 0 &&
            readCount == length)
        {
            ok = 1;
            buffer[readCount] = '\0';
        }
        file->CloseFile((unsigned long)handle);
    }
    return (ok != 0) ? GR_OK : TRI_MESH_READ_FAILED;
}

// FUN_06c271f0 (file, name, out): four bytes; only an exact 4-byte read stores.
static Genresult TriMeshReadInt(IFileSystem* file, const char* name, unsigned long* out)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    int ok = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        unsigned long value = 0;
        unsigned long readCount = 0;
        if (file->Read((unsigned long)handle, &value, 4, &readCount, 0) != 0 && readCount == 4)
        {
            ok = 1;
            *out = value;
        }
        file->CloseFile((unsigned long)handle);
    }
    return (ok != 0) ? GR_OK : TRI_MESH_READ_FAILED;
}

// FUN_06c27390: FUN_06c271f0 for a float (FLD/FSTP of the four bytes).
static Genresult TriMeshReadFloat(IFileSystem* file, const char* name, float* out)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    int ok = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        float value = 0.0f;
        unsigned long readCount = 0;
        if (file->Read((unsigned long)handle, &value, 4, &readCount, 0) != 0 && readCount == 4)
        {
            *out = value;
            ok = 1;
        }
        file->CloseFile((unsigned long)handle);
    }
    return (ok != 0) ? GR_OK : TRI_MESH_READ_FAILED;
}

// FUN_06c27450 (2-byte elements) / FUN_06c27530 (4) / FUN_06c272b0 (8): Count = Size / element,
// a Count * element buffer, one read of the whole leaf size. A non-zero read result stores the
// count and the buffer (the read length is not checked); a zero result deletes the buffer.
template<typename ElementType>
static Genresult TriMeshReadArray(IFileSystem* file, const char* name, unsigned int shift,
                                  unsigned long* outCount, ElementType** outData)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    int result = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        const unsigned long count = size >> shift;
        unsigned char* buffer = new unsigned char[count << shift];
        unsigned long readCount = 0;
        result = file->Read((unsigned long)handle, buffer, size, &readCount, 0);
        if (result != 0)
        {
            *outCount = count;
            *outData = reinterpret_cast<ElementType*>(buffer);
        }
        else
            delete[] buffer;
        file->CloseFile((unsigned long)handle);
    }
    return (result != 0) ? GR_OK : TRI_MESH_READ_FAILED;
}

// ---------------------------------------------------------------------------------------
// Construction, reset, destruction
// ---------------------------------------------------------------------------------------

CTriMeshArch::CTriMeshArch()
    : m_HookFacet(this)
    , m_RenderableFacet(this)
    , m_Cursor(0)
    , m_LockedMask(0)
    , m_PrebuiltVertexBuffer(nullptr)
    , m_EditMode(0)
    , m_MaterialLibrary(nullptr)
    , m_Pipeline(nullptr)
    , m_VBManager(nullptr)
{
    std::memset(&m_UVAnim, 0, sizeof(m_UVAnim));
    m_Cursor = m_Groups.size();
    for (int index = 0; index < 10; ++index)
        m_Locked[index] = nullptr;
    std::memset(&m_Vertices, 0, sizeof(m_Vertices));
    m_Name[0] = '\0';
    ResetMesh();
}

// FUN_06c22550. The reset (FUN_06c23ea0), the three interfaces released in the order +0x224,
// +0x220, +0x21C, the two UV0 arrays deleted and the UV0 block zeroed; the vector storage
// (already emptied by the reset) is freed by std::vector.
CTriMeshArch::~CTriMeshArch()
{
    Reset();
    if (m_VBManager != nullptr)
    {
        m_VBManager->Release();
        m_VBManager = nullptr;
    }
    if (m_Pipeline != nullptr)
    {
        m_Pipeline->Release();
        m_Pipeline = nullptr;
    }
    if (m_MaterialLibrary != nullptr)
    {
        m_MaterialLibrary->Release();
        m_MaterialLibrary = nullptr;
    }
    delete[] (const unsigned char*)m_UVAnim.lookup;
    delete[] (const unsigned char*)m_UVAnim.frames;
    std::memset(&m_UVAnim, 0, sizeof(m_UVAnim));
}

int CTriMeshArch::Reset()
{
    CloseFaceGroup();
    m_Center = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < 6; ++index)
        m_Box[index] = 0.0f;
    m_SphereCenter = {0.0f, 0.0f, 0.0f};
    m_SphereRadius = -1.0f;
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        TriMeshGroup* group = m_Groups[index];
        if (group != nullptr)
        {
            group->ReleaseResources();
            delete group;
        }
    }
    m_Groups.clear();
    TriMeshDescFree(&m_Vertices);
    delete[] (const unsigned char*)m_UVAnim.lookup;
    delete[] (const unsigned char*)m_UVAnim.frames;
    std::memset(&m_UVAnim, 0, sizeof(m_UVAnim));
    m_Flags = 0;
    m_EditMode = 0;
    return 0;
}

// ---------------------------------------------------------------------------------------
// IDAComponent
// ---------------------------------------------------------------------------------------

// FUN_06c26530: exact compares, no AddRef; a miss leaves Out untouched.
Genresult DACOM_API CTriMeshArch::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, Iids::g_Mesh) == 0)
    {
        *out = static_cast<IMesh*>(this);
        return GR_OK;
    }
    if (std::strcmp(iid, Iids::g_MatHookUp) == 0)
    {
        *out = static_cast<IMatHookUp*>(&m_HookFacet);
        return GR_OK;
    }
    if (std::strcmp(iid, Iids::g_RenderableMesh) == 0)
    {
        *out = static_cast<IRenderableMesh*>(&m_RenderableFacet);
        return GR_OK;
    }
    if (std::strcmp(iid, Iids::g_DAComponent) == 0)
    {
        *out = static_cast<IMesh*>(this);
        return GR_OK;
    }
    return (Genresult)-1;
}

// FUN_06c2b100: returns 1. The archetype is not reference counted.
unsigned long DACOM_API CTriMeshArch::AddRef()
{
    return 1;
}

unsigned long DACOM_API CTriMeshArch::Release()
{
    return 1;
}

// LAB_06c27660 / LAB_06c27670: this - 4, then the archetype QI / FUN_06c2b100.
Genresult DACOM_API CTriMeshArch::CHookFacet::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CTriMeshArch::CHookFacet::AddRef()
{
    return 1;
}

unsigned long DACOM_API CTriMeshArch::CHookFacet::Release()
{
    return 1;
}

// LAB_06c27680 / LAB_06c27690: this - 8, then the archetype QI / FUN_06c2b100.
Genresult DACOM_API CTriMeshArch::CRenderableFacet::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CTriMeshArch::CRenderableFacet::AddRef()
{
    return 1;
}

unsigned long DACOM_API CTriMeshArch::CRenderableFacet::Release()
{
    return 1;
}

// The query FindMaterialByCRC takes: only +4 is read; retail's +0 is the address of "???"
// (DAT_06c37330).
struct TriMeshMaterialQuery
{
    const char* name;
    unsigned long crc;
};

// LAB_06c262a0.
int DACOM_API CTriMeshArch::CHookFacet::HookUpMaterials()
{
    CTriMeshArch* arch = m_Owner;
    if (arch->m_MaterialLibrary == nullptr)
        return -1;
    unsigned char failed = 0;
    std::vector<TriMeshGroup*> buckets[5];
    for (size_t index = 0; index < arch->m_Groups.size(); ++index)
    {
        TriMeshGroup* group = arch->m_Groups[index];
        IMaterial* previous = group->m_Material;
        if (previous != nullptr)
            previous->AddRef();
        bool bound = false;
        if (group->m_MaterialCRC != 0)
        {
            TriMeshMaterialQuery query;
            query.name = "???";
            query.crc = group->m_MaterialCRC;
            if (group->m_Material != nullptr)
            {
                group->m_Material->Release();
                group->m_Material = nullptr;
            }
            if (arch->m_MaterialLibrary->FindMaterialByCRC(&query, &group->m_Material) == 0)
                bound = true;
        }
        if (!bound)
        {
            if (group->m_Material != nullptr)
            {
                group->m_Material->Release();
                group->m_Material = nullptr;
            }
            failed = 1;
        }
        group->m_Bucket = 4;
        if (group->m_Material != nullptr)
        {
            unsigned long renderFlags = 0;
            group->m_Material->GetRenderFlags(&renderFlags);
            const unsigned char low = (unsigned char)renderFlags;
            if ((low & 0x1) != 0)
                group->m_Bucket = 2;
            else if ((low & 0x8) == 0)
                group->m_Bucket = 3;
            else if ((low & 0x12) != 0)
                group->m_Bucket = 1;
            else
                group->m_Bucket = 0;
        }
        buckets[group->m_Bucket].push_back(group);
        if (previous != nullptr)
            previous->Release();
    }
    arch->m_Groups.clear();
    for (int bucket = 0; bucket < 5; ++bucket)
    {
        for (size_t index = 0; index < buckets[bucket].size(); ++index)
            arch->m_Groups.push_back(buckets[bucket][index]);
    }
    return (failed != 0) ? -1 : 0;
}

// LAB_06c23df0: the shared descriptor's srcCount (+0x88).
int DACOM_API CTriMeshArch::CRenderableFacet::GetVertexCount(int* out)
{
    *out = (int)(m_Owner->m_Vertices.srcCount);
    return 0;
}

int DACOM_API CTriMeshArch::CRenderableFacet::CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount)
{
    return (int)(m_Owner->m_VBManager->CopyVertexData(dest, fvf, &m_Owner->m_Vertices, startVertex, vertexCount));
}

// LAB_06c23e80: the first group's index count (the vector is not checked).
int DACOM_API CTriMeshArch::CRenderableFacet::GetIndexCount(int* out)
{
    TriMeshGroup* first = m_Owner->m_Groups.data()[0];
    *out = (int)first->m_IndexCount;
    return 0;
}

int DACOM_API CTriMeshArch::CRenderableFacet::CopyIndices(unsigned short** dest, int count)
{
    TriMeshGroup* first = m_Owner->m_Groups.data()[0];
    if ((unsigned long)count != first->m_IndexCount)
        return -1;
    std::memcpy(*dest, first->m_Indices, (unsigned long)count * 2);
    return 0;
}

// ---------------------------------------------------------------------------------------
// IMesh (PTR_FUN_06c36148)
// ---------------------------------------------------------------------------------------

// FUN_06c225f0.
int DACOM_API CTriMeshArch::ResetMesh()
{
    if (Reset() < 0)
        return -1;
    m_PrebuiltVertexBuffer = nullptr;
    return 0;
}

// FUN_06c2f5e0.
int DACOM_API CTriMeshArch::NoOp()
{
    return 0;
}

// FUN_06c22620: the hook-up result is dropped; flag bit 2 calls FUN_06c2e3e0, which is empty.
int DACOM_API CTriMeshArch::RefreshMaterials(unsigned long /*Flags*/)
{
    m_HookFacet.HookUpMaterials();
    return 0;
}

// LAB_06c22650.
int DACOM_API CTriMeshArch::RejectOperation(void* /*A*/)
{
    return -1;
}

// FUN_06c22660.
int DACOM_API CTriMeshArch::RejectOperation()
{
    return -1;
}

// LAB_06c22670 (0 for a vector that never allocated).
int DACOM_API CTriMeshArch::GetFaceGroupCount(int* out)
{
    if (m_Groups.data() == nullptr)
    {
        *out = 0;
        return 0;
    }
    *out = (int)(m_Groups.size());
    return 0;
}

// LAB_06c226a0: open an edit on group Index.
int DACOM_API CTriMeshArch::OpenFaceGroup(int index, int mode)
{
    if (!CursorAtEnd())
        return -1;
    if (m_Groups.data() == nullptr || (unsigned int)index >= m_Groups.size())
        return -1;
    m_EditMode = mode;
    m_Cursor = (size_t)index;
    return 0;
}

// FUN_06c226f0.
int DACOM_API CTriMeshArch::CloseFaceGroup()
{
    if (CursorAtEnd())
        return -1;
    CloseFaceGroupChannels();
    UnlockFaceGroupChannels();
    m_Cursor = m_Groups.size();
    if (m_EditMode == MESH_OPEN_EDIT)
    {
        ShareGroupVertices(false);
        CompactVertices();
    }
    return 0;
}

// FUN_06c22740: the new group of type A is appended (FUN_06c26fa0).
int DACOM_API CTriMeshArch::AddFaceGroup(void* a)
{
    if (!CursorAtEnd())
        return -1;
    TriMeshGroup* group = TriMeshGroupNew();
    group->m_Type = (unsigned long)((uintptr_t)a);
    m_Groups.insert(m_Groups.end(), 1, group);
    m_Cursor = m_Groups.size();
    return 0;
}

// FUN_06c227a0. Retail erases the pointer without freeing the group (its indices, vertices and
// material reference leak) and without a range test on Index; the port fails (-1) for an index
// outside the list and frees the group as Reset does.
int DACOM_API CTriMeshArch::RemoveFaceGroup(int index)
{
    m_Cursor = m_Groups.size();
    if (m_Groups.data() == nullptr)
        return -1;
    if (index < 0 || (size_t)index >= m_Groups.size())
        return -1;
    TriMeshGroup* const group = m_Groups[index];
    if (group != nullptr)
    {
        group->ReleaseResources();
        delete group;
    }
    m_Groups.erase(m_Groups.begin() + index);
    m_Cursor = m_Groups.size();
    return 0;
}

// LAB_06c22800.
int DACOM_API CTriMeshArch::GetFaceGroupPrimitiveType(unsigned int* out)
{
    if (CursorAtEnd())
        return -1;
    *out = m_Groups[m_Cursor]->m_Type;
    return 0;
}

// LAB_06c22830: a group without a CRC hands out null.
int DACOM_API CTriMeshArch::GetFaceGroupMaterial(IMaterial** out)
{
    if (CursorAtEnd())
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (group->m_MaterialCRC == 0)
    {
        *out = nullptr;
        return 0;
    }
    IMaterial* material = group->m_Material;
    *out = material;
    if (material != nullptr)
        material->AddRef();
    return 0;
}

// LAB_06c22880. Retail releases the old material twice (the second time through the re-read
// group pointer) and AddRefs the new one twice (on assignment, then unconditionally at
// 06c22922), although the group holds one reference (ReleaseResources releases once); the port
// releases once and AddRefs once.
int DACOM_API CTriMeshArch::SetFaceGroupMaterial(IMaterial* material)
{
    if (CursorAtEnd())
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (group->m_Material != nullptr)
    {
        group->m_Material->Release();
        group->m_Material = nullptr;
    }
    if (group->m_MaterialCRC != 0)
        group->m_MaterialCRC = 0;
    IMaterial* newMaterial = material;
    if (newMaterial == nullptr)
        return 0;
    if (group->m_Material != newMaterial)
    {
        if (group->m_Material != nullptr)
        {
            group->m_Material->Release();
            group->m_Material = nullptr;
        }
        group->m_Material = newMaterial;
        newMaterial->AddRef();
    }
    char materialName[0x40];
    if (newMaterial->GetName(materialName, 0x40) == 0)
        group->m_MaterialCRC = DACOM_CRC::GetCRC32(materialName);
    return 0;
}

// LAB_06c22960.
int DACOM_API CTriMeshArch::GetFaceGroupMaterialContext(void** out)
{
    if (CursorAtEnd())
        return -1;
    *out = m_Groups[m_Cursor]->m_MaterialContext;
    return 0;
}

// LAB_06c22990.
int DACOM_API CTriMeshArch::SetFaceGroupMaterialContext(void* a)
{
    if (CursorAtEnd())
        return -1;
    m_Groups[m_Cursor]->m_MaterialContext = a;
    return 0;
}

// FUN_06c229c0: a missing channel (FUN_06c28f50) -> 0xFFFFFFF8; else the group is made private
// in mode 2 (FUN_06c26610).
int DACOM_API CTriMeshArch::OpenFaceGroupChannels(unsigned long flags)
{
    if (CursorAtEnd())
        return -1;
    if (!m_Groups[m_Cursor]->HasChannels(flags))
        return (int)0xFFFFFFF8;
    PrivatizeCursorGroup();
    return 0;
}

// LAB_06c22a00.
int DACOM_API CTriMeshArch::CloseFaceGroupChannels()
{
    return CursorAtEnd() ? -1 : 0;
}

// LAB_06c22a20.
int DACOM_API CTriMeshArch::LockFaceGroupChannels(unsigned long mask)
{
    if (CursorAtEnd())
        return -1;
    if (!m_Groups[m_Cursor]->HasChannels(mask))
        return (int)0xFFFFFFF8;
    PrivatizeCursorGroup();
    const unsigned long order[9] = { MESH_CHANNEL_POSITION, MESH_CHANNEL_NORMAL, MESH_CHANNEL_TEX0, MESH_CHANNEL_TEX1, MESH_CHANNEL_DIFFUSE,
                                     MESH_CHANNEL_EXTRA0, MESH_CHANNEL_EXTRA1, MESH_CHANNEL_EXTRA2, MESH_CHANNEL_EXTRA3 };
    for (int index = 0; index < 9; ++index)
    {
        const unsigned long bit = order[index];
        if ((mask & bit) != 0 && (m_LockedMask & bit) == 0)
        {
            if (LockChannel(bit) < 0)
                return -1;
            m_LockedMask |= bit;
        }
    }
    if ((mask & MESH_CHANNEL_EDGE_INDICES) != 0 && (m_LockedMask & MESH_CHANNEL_EDGE_INDICES) == 0)
        m_LockedMask |= MESH_CHANNEL_EDGE_INDICES;
    if ((mask & MESH_CHANNEL_EDGE_ANGLES) != 0 && (m_LockedMask & MESH_CHANNEL_EDGE_ANGLES) == 0)
    {
        if (LockEdgeAngles() < 0)
            return -1;
        m_LockedMask |= MESH_CHANNEL_EDGE_ANGLES;
    }
    return ((m_LockedMask & mask) == mask) ? 0 : -1;
}

// FUN_06c22c50.
int DACOM_API CTriMeshArch::UnlockFaceGroupChannels()
{
    if (CursorAtEnd())
        return -1;
    if (m_LockedMask == 0)
        return 0;
    const unsigned long order[9] = { MESH_CHANNEL_POSITION, MESH_CHANNEL_NORMAL, MESH_CHANNEL_TEX0, MESH_CHANNEL_TEX1, MESH_CHANNEL_DIFFUSE,
                                     MESH_CHANNEL_EXTRA0, MESH_CHANNEL_EXTRA1, MESH_CHANNEL_EXTRA2, MESH_CHANNEL_EXTRA3 };
    for (int index = 0; index < 9; ++index)
    {
        if ((m_LockedMask & order[index]) != 0)
            UnlockChannel(order[index]);
    }
    if ((m_LockedMask & MESH_CHANNEL_EDGE_ANGLES) != 0)
        UnlockEdgeAngles();
    m_LockedMask = 0;
    return 0;
}

// LAB_06c22d50.
int DACOM_API CTriMeshArch::GetFaceGroupData(int channel, void** a, void** b, void** c, void** d)
{
    if (CursorAtEnd())
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    const unsigned long bits = (unsigned long)channel;
    if (!group->HasChannels(bits))
        return -1;
    const RpVertexStream* stream = nullptr;
    switch (bits)
    {
    case MESH_CHANNEL_POSITION:
    case MESH_CHANNEL_EDGE_INDICES:
        stream = &group->m_Vertices->position;
        break;
    case MESH_CHANNEL_TEX0:
        stream = &group->m_Vertices->tex[0];
        break;
    case MESH_CHANNEL_TEX1:
        stream = &group->m_Vertices->tex[1];
        break;
    case MESH_CHANNEL_NORMAL:
        stream = &group->m_Vertices->normal;
        break;
    case MESH_CHANNEL_DIFFUSE:
        stream = &group->m_Vertices->diffuse;
        break;
    case MESH_CHANNEL_EDGE_ANGLES:
        *a = group->m_EdgeAngles;
        *b = (void*)(4);
        *d = (void*)((uintptr_t)(group->m_EdgeCount >> 1));
        *c = (void*)(4);
        return 0;
    case MESH_CHANNEL_EXTRA0:
    case MESH_CHANNEL_EXTRA1:
    case MESH_CHANNEL_EXTRA2:
    case MESH_CHANNEL_EXTRA3:
    {
        int extra = 0;
        if (bits == MESH_CHANNEL_EXTRA1)
            extra = 1;
        else if (bits == MESH_CHANNEL_EXTRA2)
            extra = 2;
        else if (bits == MESH_CHANNEL_EXTRA3)
            extra = 3;
        if (group->m_ExtraStreams == nullptr)
        {
            *a = nullptr;
            *b = nullptr;
            *d = nullptr;
            *c = nullptr;
            return 0;
        }
        stream = &group->m_ExtraStreams[extra];
        *a = (unsigned char*)stream->base;
        *b = (void*)((uintptr_t)stream->stride);
        *d = (void*)((uintptr_t)stream->count);
        *c = (void*)((uintptr_t)stream->byteSize);
        return 0;
    }
    default:
        return -1;
    }
    *a = (unsigned char*)stream->base;
    *b = (void*)((uintptr_t)stream->stride);
    *d = (void*)((uintptr_t)stream->count);
    *c = (void*)((uintptr_t)stream->byteSize);
    return 0;
}

static void TriMeshStreamWrite(RpVertexStream* stream, const unsigned char* src, unsigned long srcStride,
                               unsigned long size, unsigned long count)
{
    const unsigned long needed = size * count;
    if (needed > stream->count * stream->byteSize)
    {
        delete[] stream->base;
        stream->base = new unsigned char[needed];
    }
    unsigned char* dest = (unsigned char*)stream->base;
    if (srcStride == size)
        std::memcpy(dest, src, srcStride * count);
    else
    {
        unsigned long offset = 0;
        for (unsigned long index = 0; index < count; ++index)
        {
            std::memcpy(dest + offset, src, size);
            src += srcStride;
            offset += size;
        }
    }
    stream->stride = srcStride;
    stream->count = count;
    stream->byteSize = size;
}

// LAB_06c22fe0.
int DACOM_API CTriMeshArch::SetFaceGroupData(int channel, void* a, void* b, void* c, void* d)
{
    if (CursorAtEnd())
        return -1;
    if (m_EditMode != MESH_OPEN_EDIT)
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    const unsigned char* src = (const unsigned char*)a;
    const unsigned long srcStride = (unsigned long)((uintptr_t)b);
    const unsigned long size = (unsigned long)((uintptr_t)c);
    const unsigned long count = (unsigned long)((uintptr_t)d);
    switch ((unsigned long)channel)
    {
    case MESH_CHANNEL_POSITION:
        if (count != group->m_Vertices->position.count)
            group->SetEdges(0, nullptr, nullptr);
        TriMeshStreamWrite(&group->m_Vertices->position, src, srcStride, size, count);
        return 0;
    case MESH_CHANNEL_TEX0:
        TriMeshStreamWrite(&group->m_Vertices->tex[0], src, srcStride, size, count);
        return 0;
    case MESH_CHANNEL_TEX1:
        TriMeshStreamWrite(&group->m_Vertices->tex[1], src, srcStride, size, count);
        return 0;
    case MESH_CHANNEL_NORMAL:
        TriMeshStreamWrite(&group->m_Vertices->normal, src, srcStride, size, count);
        return 0;
    case MESH_CHANNEL_DIFFUSE:
        TriMeshStreamWrite(&group->m_Vertices->diffuse, src, srcStride, size, count);
        return 0;
    case MESH_CHANNEL_EXTRA0:
    case MESH_CHANNEL_EXTRA1:
    case MESH_CHANNEL_EXTRA2:
    case MESH_CHANNEL_EXTRA3:
    {
        int extra = 0;
        if (channel == MESH_CHANNEL_EXTRA1)
            extra = 1;
        else if (channel == MESH_CHANNEL_EXTRA2)
            extra = 2;
        else if (channel == MESH_CHANNEL_EXTRA3)
            extra = 3;
        if (group->m_ExtraStreams == nullptr)
            group->AllocateExtraStreams();
        TriMeshStreamWrite(&group->m_ExtraStreams[extra], src, srcStride, size, count);
        return 0;
    }
    default:
        return -1;
    }
}

// The locked-copy slot of a channel (+0x1F0 + 4 * n): 1 -> 0, 8 -> 1, 2 -> 2, 4 -> 3, 0x10 -> 4,
// 0x100 -> 5, 0x4000 -> 6, 0x8000 -> 7, 0x10000 -> 8, 0x20000 -> 9.
static int TriMeshLockedSlot(unsigned long channel)
{
    switch (channel)
    {
    case MESH_CHANNEL_POSITION: return 0;
    case MESH_CHANNEL_NORMAL: return 1;
    case MESH_CHANNEL_TEX0: return 2;
    case MESH_CHANNEL_TEX1: return 3;
    case MESH_CHANNEL_DIFFUSE: return 4;
    case MESH_CHANNEL_EDGE_ANGLES: return 5;
    case MESH_CHANNEL_EXTRA0: return 6;
    case MESH_CHANNEL_EXTRA1: return 7;
    case MESH_CHANNEL_EXTRA2: return 8;
    case MESH_CHANNEL_EXTRA3: return 9;
    default: return -1;
    }
}

// LAB_06c23650.
int DACOM_API CTriMeshArch::GetFaceGroupIndices(int channel, void** a, void** b)
{
    if (CursorAtEnd())
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    const unsigned long bits = (unsigned long)channel;
    if (bits == MESH_CHANNEL_EDGE_INDICES)
    {
        *a = group->m_EdgeIndices;
        *b = (void*)((uintptr_t)group->m_EdgeCount);
        return 0;
    }
    const int slot = TriMeshLockedSlot(bits);
    if (slot < 0)
        return -1;
    *a = m_Locked[slot];
    if (bits == MESH_CHANNEL_EDGE_ANGLES)
        *b = (void*)((uintptr_t)(group->m_EdgeCount >> 1));
    else
        *b = (void*)((uintptr_t)group->m_IndexCount);
    return 0;
}

// LAB_06c237c0.
int DACOM_API CTriMeshArch::SetFaceGroupIndices(int channel, void* src, int count)
{
    if (CursorAtEnd())
        return -1;
    if (m_EditMode != MESH_OPEN_EDIT)
        return -1;
    const unsigned long bits = (unsigned long)channel;
    if ((m_LockedMask & bits) == 0)
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    if ((unsigned long)count != group->m_IndexCount)
        return -1;
    if (bits == MESH_CHANNEL_EDGE_INDICES || bits == MESH_CHANNEL_EDGE_ANGLES)
        return -1;
    const int slot = TriMeshLockedSlot(bits);
    if (slot < 0)
        return -1;
    std::memcpy(m_Locked[slot], src, (unsigned long)count * 2);
    return 0;
}

// LAB_06c23550: selector 1 = the index count, 2 = EdgeCount.
int DACOM_API CTriMeshArch::GetFaceGroupIndexCount(int selector, void** out)
{
    if (CursorAtEnd())
        return -1;
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (selector == 1)
    {
        *(unsigned long*)out = group->m_IndexCount;
        return 0;
    }
    if (selector == 2)
    {
        *(unsigned long*)out = group->m_EdgeCount;
        return 0;
    }
    return -1;
}

// FUN_06c235a0.
int DACOM_API CTriMeshArch::SetFaceGroupIndexCount(int selector, int count)
{
    if (CursorAtEnd())
        return -1;
    if (m_EditMode != MESH_OPEN_EDIT)
        return -1;
    if (m_LockedMask != 0)
        return -1;
    if (selector != 1)
        return -1;
    PrivatizeCursorGroup();
    m_Groups[m_Cursor]->SetEdges(0, nullptr, nullptr);
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (group->m_IndexCount != (unsigned long)count)
    {
        delete[] (const unsigned char*)group->m_Indices;
        group->m_Indices = (unsigned short*)new unsigned char[(unsigned long)count * 2];
        group->m_IndexCount = (unsigned long)count;
    }
    return 0;
}

// FUN_06c23970.
int DACOM_API CTriMeshArch::AddFaceGroupChannels(unsigned long flags)
{
    if (CursorAtEnd())
        return -1;
    if (m_EditMode != MESH_OPEN_EDIT)
        return -1;
    if (m_LockedMask != 0)
        return -1;
    int result = -1;
    PrivatizeCursorGroup();
    TriMeshGroup* group = m_Groups[m_Cursor];
    RpVertexSrcDesc* desc = group->m_Vertices;
    if ((flags & MESH_CHANNEL_POSITION) != 0)
    {
        result = 0;
        if (desc->position.indexArray == nullptr)
        {
            desc->position.indexArray = (unsigned long*)new unsigned char[desc->srcCount * 4];
            desc->srcFvf |= D3DFVF_XYZ;
        }
    }
    if ((flags & MESH_CHANNEL_NORMAL) != 0)
    {
        result = 0;
        if (desc->normal.indexArray == nullptr)
        {
            desc->normal.indexArray = (unsigned long*)new unsigned char[desc->srcCount * 4];
            desc->srcFvf |= D3DFVF_NORMAL;
        }
    }
    if ((flags & MESH_CHANNEL_TEX0) != 0)
    {
        result = 0;
        if (desc->tex[0].indexArray == nullptr)
        {
            desc->tex[0].indexArray = (unsigned long*)new unsigned char[desc->srcCount * 4];
            desc->srcFvf = (desc->srcFvf & 0xFFFFF1FF) | D3DFVF_TEX1;
        }
    }
    if ((flags & MESH_CHANNEL_TEX1) != 0)
    {
        result = 0;
        if (desc->tex[1].indexArray == nullptr)
        {
            desc->tex[1].indexArray = (unsigned long*)new unsigned char[desc->srcCount * 4];
            desc->srcFvf = (desc->srcFvf & 0xFFFFF2FF) | D3DFVF_TEX2;
        }
    }
    if ((flags & MESH_CHANNEL_DIFFUSE) != 0)
    {
        result = 0;
        if (desc->diffuse.indexArray == nullptr)
        {
            desc->diffuse.indexArray = (unsigned long*)new unsigned char[desc->srcCount * 4];
            desc->srcFvf |= D3DFVF_DIFFUSE;
        }
    }
    const unsigned long extraBits[4] = { MESH_CHANNEL_EXTRA0, MESH_CHANNEL_EXTRA1, MESH_CHANNEL_EXTRA2, MESH_CHANNEL_EXTRA3 };
    for (int extra = 0; extra < 4; ++extra)
    {
        if ((flags & extraBits[extra]) == 0)
            continue;
        result = 0;
        if (group->m_ExtraStreams == nullptr)
            group->AllocateExtraStreams();
        if (group->m_ExtraStreams[extra].indexArray == nullptr)
        {
            group->m_ExtraStreams[extra].indexArray =
                (unsigned long*)new unsigned char[desc->srcCount * 4];
            group->m_ExtraIndexCounts[extra] = desc->srcCount;
        }
    }
    if ((flags & MESH_CHANNEL_EDGE_INDICES) != 0)
        result = -1;
    if ((flags & MESH_CHANNEL_EDGE_ANGLES) != 0)
        result = -1;
    return result;
}

// LAB_06c23bd0.
int DACOM_API CTriMeshArch::RemoveFaceGroupChannels(unsigned long flags)
{
    if (CursorAtEnd())
        return -1;
    if (m_EditMode != MESH_OPEN_EDIT)
        return -1;
    if (m_LockedMask != 0)
        return -1;
    int result = -1;
    PrivatizeCursorGroup();
    TriMeshGroup* group = m_Groups[m_Cursor];
    RpVertexSrcDesc* desc = group->m_Vertices;
    if ((flags & MESH_CHANNEL_POSITION) != 0)
    {
        TriMeshStreamFree(&desc->position);
        desc->srcFvf &= ~D3DFVF_XYZ;
        result = 0;
    }
    if ((flags & MESH_CHANNEL_NORMAL) != 0)
    {
        TriMeshStreamFree(&desc->normal);
        desc->srcFvf &= ~D3DFVF_NORMAL;
        result = 0;
    }
    if ((flags & MESH_CHANNEL_TEX0) != 0)
    {
        TriMeshStreamFree(&desc->tex[0]);
        desc->srcFvf &= ~D3DFVF_TEXCOUNT_MASK;
        result = 0;
    }
    if ((flags & MESH_CHANNEL_TEX1) != 0)
    {
        TriMeshStreamFree(&desc->tex[1]);
        desc->srcFvf = (desc->srcFvf & 0xFFFFF1FF) | D3DFVF_TEX1;
        result = 0;
    }
    if ((flags & MESH_CHANNEL_DIFFUSE) != 0)
    {
        TriMeshStreamFree(&desc->diffuse);
        desc->srcFvf &= ~D3DFVF_DIFFUSE;
        result = 0;
    }
    const unsigned long extraBits[4] = { MESH_CHANNEL_EXTRA0, MESH_CHANNEL_EXTRA1, MESH_CHANNEL_EXTRA2, MESH_CHANNEL_EXTRA3 };
    for (int extra = 0; extra < 4; ++extra)
    {
        if ((flags & extraBits[extra]) != 0 && group->m_ExtraStreams != nullptr)
        {
            TriMeshStreamFree(&group->m_ExtraStreams[extra]);
            group->m_ExtraIndexCounts[extra] = 0;
            result = 0;
        }
    }
    if ((flags & MESH_CHANNEL_EDGE_INDICES) != 0)
    {
        delete[] (const unsigned char*)group->m_EdgeIndices;
        group->m_EdgeIndices = nullptr;
        if (group->m_EdgeAngles == nullptr)
            group->m_EdgeCount = 0;
        result = 0;
    }
    if ((flags & MESH_CHANNEL_EDGE_ANGLES) == 0)
        return result;

    delete[] (const unsigned char*)group->m_EdgeAngles;
    group->m_EdgeAngles = nullptr;
    if (group->m_EdgeIndices == nullptr)
        group->m_EdgeCount = 0;
    result = 0;
    return result;
}

// ---------------------------------------------------------------------------------------
// Loader (FUN_06c23fd0)
// ---------------------------------------------------------------------------------------

// One pool of the "Geometry" node, inline in retail: Count = Size / ElementSize, a Count *
// ElementSize buffer, one read of the whole leaf. A non-zero read keeps the buffer (Pool) and
// reports the count; a zero read deletes it. Returns false when the leaf is missing.
template<typename ElementType>
static bool TriMeshReadPool(IFileSystem* file, const char* name, unsigned long elementSize,
                            ElementType** outBuffer, unsigned long* outCount, bool* outRead)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const int handle = file->OpenByDesc(&desc);
    if (handle == -1)
        return false;
    const unsigned long size = file->GetSize((unsigned long)handle, 0);
    const unsigned long count = size / elementSize;
    unsigned char* buffer = new unsigned char[count * elementSize];
    *outBuffer = reinterpret_cast<ElementType*>(buffer);
    unsigned long readCount = 0;
    if (file->Read((unsigned long)handle, buffer, size, &readCount, 0) != 0)
    {
        *outCount = count;
        *outRead = true;
    }
    else
    {
        delete[] buffer;
        *outRead = false;
    }
    file->CloseFile((unsigned long)handle);
    return true;
}

// A "*_indices" leaf: dwords, Count = Size >> 2. A good read sets srcCount (+0x88) and the
// stream's index array; a failed one deletes the buffer.
static void TriMeshReadCornerIndices(IFileSystem* file, const char* name, RpVertexSrcDesc* desc,
                                     RpVertexStream* stream)
{
    unsigned long* buffer = nullptr;
    unsigned long count = 0;
    bool read = false;
    if (!TriMeshReadPool(file, name, 4, &buffer, &count, &read))
        return;
    if (read)
    {
        desc->srcCount = count;
        stream->indexArray = buffer;
    }
}

int CTriMeshArch::Load(IFileSystem* file, IRenderPipeline* inPipeline, IVertexBufferManager* inVBManager,
                       IMaterialLibrary* inLibrary, int tristrips)
{
    file->ResolvePath(m_Name, "", 0x104);
    m_Flags &= ~TRI_MESH_ARCH_LOADED;
    if (file->OpenNode("Mesh") == 0)
        return -1;
    std::memset(&m_Vertices, 0, sizeof(m_Vertices));
    m_Vertices.flags |= RP_VERTEX_SRC_INDEXED;

    if (file->OpenNode("Geometry") != 0)
    {
        // The pool pointer handed from each pool read to its stream.
        unsigned char* poolBase = nullptr;
        unsigned char* buffer = nullptr;
        unsigned long count = 0;
        bool read = false;

        if (TriMeshReadPool(file, "Points", 0xC, &buffer, &count, &read))
        {
            poolBase = buffer;
            if (read)
                m_Vertices.position.count = count;
        }
        m_Vertices.position.base = poolBase;
        m_Vertices.srcFvf = D3DFVF_XYZ;
        m_Vertices.position.stride = 0xC;
        m_Vertices.position.byteSize = 0xC;
        TriMeshReadCornerIndices(file, "Point_indices", &m_Vertices, &m_Vertices.position);

        if (TriMeshReadPool(file, "Vertex_normals", 0xC, &buffer, &count, &read) && read)
        {
            m_Vertices.normal.count = count;
            poolBase = buffer;
        }
        if (m_Vertices.normal.count != 0)
        {
            m_Vertices.srcFvf |= D3DFVF_NORMAL;
            m_Vertices.normal.base = poolBase;
            m_Vertices.normal.stride = 0xC;
            m_Vertices.normal.byteSize = 0xC;
            TriMeshReadCornerIndices(file, "Vertex_normal_indices", &m_Vertices, &m_Vertices.normal);
        }

        if (TriMeshReadPool(file, "UV0", 0x8, &buffer, &count, &read) && read)
        {
            m_Vertices.tex[0].count = count;
            poolBase = buffer;
        }
        if (m_Vertices.tex[0].count != 0)
        {
            m_Vertices.srcFvf = (m_Vertices.srcFvf & 0xFFFFF1FF) | D3DFVF_TEX1;
            m_Vertices.tex[0].base = poolBase;
            m_Vertices.tex[0].stride = 0x8;
            m_Vertices.tex[0].byteSize = 0x8;
            TriMeshReadCornerIndices(file, "UV0_indices", &m_Vertices, &m_Vertices.tex[0]);
        }

        // UV1 is allocated through the vector-new helper (FUN_06c22410, trivial 8-byte element).
        if (TriMeshReadPool(file, "UV1", 0x8, &buffer, &count, &read) && read)
        {
            m_Vertices.tex[1].count = count;
            poolBase = buffer;
        }
        if (m_Vertices.tex[1].count != 0)
        {
            m_Vertices.srcFvf = (m_Vertices.srcFvf & 0xFFFFF2FF) | D3DFVF_TEX2;
            m_Vertices.tex[1].base = poolBase;
            m_Vertices.tex[1].stride = 0x8;
            m_Vertices.tex[1].byteSize = 0x8;
            TriMeshReadCornerIndices(file, "UV1_indices", &m_Vertices, &m_Vertices.tex[1]);
        }

        // Color0 hands its buffer over in a slot of its own, not the pool slot.
        unsigned char* colorBase = nullptr;
        if (TriMeshReadPool(file, "Color0", 0x4, &buffer, &count, &read) && read)
        {
            m_Vertices.diffuse.count = count;
            colorBase = buffer;
        }
        if (m_Vertices.diffuse.count != 0)
        {
            m_Vertices.srcFvf |= D3DFVF_DIFFUSE;
            m_Vertices.diffuse.base = colorBase;
            m_Vertices.diffuse.stride = 0x4;
            m_Vertices.diffuse.byteSize = 0x4;
            TriMeshReadCornerIndices(file, "Color0_indices", &m_Vertices, &m_Vertices.diffuse);
        }

        TriMeshReadArray(file, "UV0_anim_lookup", 2, &m_UVAnim.lookupCount,
                         &m_UVAnim.lookup);
        if (m_UVAnim.lookupCount != 0)
        {
            TriMeshReadInt(file, "UV0_frame_count", &m_UVAnim.frameCount);
            unsigned long frameEntries = 0;
            TriMeshReadArray(file, "UV0_anim", 3, &frameEntries, &m_UVAnim.frames);
            TriMeshReadFloat(file, "UV0_fps", &m_UVAnim.fps);
            TriMeshReadInt(file, "UV0_interpolate", &m_UVAnim.interpolate);
            // FrameCount - 1 is converted as an unsigned 32-bit value.
            m_UVAnim.period = (float)(
                (double)((unsigned long)(m_UVAnim.frameCount - 1)) /
                (double)m_UVAnim.fps);
        }
        file->OpenNode("..");
    }

    if (file->OpenNode("Face_groups") != 0)
    {
        unsigned long groupCount = 0;
        if (TriMeshReadInt(file, "Count", &groupCount) >= 0)
        {
            for (unsigned long index = 0; index < groupCount; ++index)
            {
                char groupName[0x2000];
                _snprintf(groupName, sizeof(groupName), "Group%d", (int)index);
                if (file->OpenNode(groupName) == 0)
                    continue;
                TriMeshGroup* group = TriMeshGroupNew();
                char materialName[0x40];
                if (TriMeshReadString(file, "Material_name", 0x40, materialName) < 0)
                    RendCompFdumpAt(FDUMP_WARNING, g_FileTriMeshArchetype, 0x61A, "No Material_name found");
                else
                {
                    _strlwr(materialName);
                    group->m_MaterialCRC = DACOM_CRC::GetCRC32(materialName);
                }
                TriMeshReadArray(file, "Tristrip_indices", 1, &group->m_IndexCount,
                                 &group->m_Indices);
                if (group->m_Indices != nullptr)
                {
                    group->m_Type = D3DPT_TRIANGLESTRIP;
                    if (tristrips == 0)
                        group->ConvertStripToList();
                }
                else
                {
                    group->m_Type = D3DPT_TRIANGLELIST;
                    TriMeshReadArray(file, "Face_indices", 1, &group->m_IndexCount,
                                     &group->m_Indices);
                }
                TriMeshReadArray(file, "Edge_indices", 1, &group->m_EdgeCount,
                                 &group->m_EdgeIndices);
                unsigned long angleCount = 0;
                TriMeshReadArray(file, "Edge_angles", 2, &angleCount, &group->m_EdgeAngles);
                group->Rebase();
                group->m_Vertices = &m_Vertices;
                group->m_SharedVertices = group->m_Vertices;
                m_Groups.insert(m_Groups.end(), group);
                m_Cursor = m_Groups.size();
                file->OpenNode("..");
            }
        }
        if (m_MaterialLibrary != inLibrary)
        {
            if (m_MaterialLibrary != nullptr)
            {
                m_MaterialLibrary->Release();
                m_MaterialLibrary = nullptr;
            }
            m_MaterialLibrary = inLibrary;
            if (inLibrary != nullptr)
                inLibrary->AddRef();
        }
        if (m_Pipeline != inPipeline)
        {
            if (m_Pipeline != nullptr)
            {
                m_Pipeline->Release();
                m_Pipeline = nullptr;
            }
            m_Pipeline = inPipeline;
            if (inPipeline != nullptr)
                inPipeline->AddRef();
        }
        if (m_VBManager != inVBManager)
        {
            if (m_VBManager != nullptr)
            {
                m_VBManager->Release();
                m_VBManager = nullptr;
            }
            m_VBManager = inVBManager;
            if (inVBManager != nullptr)
                inVBManager->AddRef();
        }
        m_HookFacet.HookUpMaterials();
        file->OpenNode("..");
    }
    file->OpenNode("..");
    m_Flags |= TRI_MESH_ARCH_LOADED;
    return 0;
}

// ---------------------------------------------------------------------------------------
// Clone (FUN_06c24aa0)
// ---------------------------------------------------------------------------------------

int CTriMeshArch::Clone(CTriMeshArch** out)
{
    CTriMeshArch* copy = new CTriMeshArch();
    *out = copy;
    TriMeshDescCopy(&m_Vertices, &copy->m_Vertices);
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        TriMeshGroup* group = TriMeshGroupCopy(m_Groups[index]);
        if (group->m_Vertices == group->m_SharedVertices)
        {
            group->m_Vertices = &copy->m_Vertices;
            group->m_SharedVertices = group->m_Vertices;
        }
        else
            group->m_SharedVertices = &copy->m_Vertices;
        copy->m_Groups.insert(copy->m_Groups.end(), 1, group);
    }
    copy->m_Flags = m_Flags;
    copy->m_Center = m_Center;
    for (int index = 0; index < 6; ++index)
        copy->m_Box[index] = m_Box[index];
    copy->m_SphereCenter = m_SphereCenter;
    copy->m_SphereRadius = m_SphereRadius;
    std::strncpy(copy->m_Name, m_Name, 0x104);
    copy->m_Cursor = copy->m_Groups.size();
    return 0;
}

// ---------------------------------------------------------------------------------------
// Channel locking (Lock/UnlockFaceGroupChannels)
// ---------------------------------------------------------------------------------------

// The per-vertex index array a channel locks (FUN_06c25e30 / FUN_06c26000): 1 position, 8 normal,
// 2 tex0, 4 tex1, 0x10 diffuse; 0x4000..0x20000 extra stream 0..3. Null for anything else.
const unsigned long** TriMeshGroup::ChannelIndexArray(unsigned long channel)
{
    RpVertexSrcDesc* desc = m_Vertices;
    switch (channel)
    {
    case MESH_CHANNEL_POSITION: return &desc->position.indexArray;
    case MESH_CHANNEL_NORMAL: return &desc->normal.indexArray;
    case MESH_CHANNEL_TEX0: return &desc->tex[0].indexArray;
    case MESH_CHANNEL_TEX1: return &desc->tex[1].indexArray;
    case MESH_CHANNEL_DIFFUSE: return &desc->diffuse.indexArray;
    case MESH_CHANNEL_EXTRA0: return &m_ExtraStreams[0].indexArray;
    case MESH_CHANNEL_EXTRA1: return &m_ExtraStreams[1].indexArray;
    case MESH_CHANNEL_EXTRA2: return &m_ExtraStreams[2].indexArray;
    case MESH_CHANNEL_EXTRA3: return &m_ExtraStreams[3].indexArray;
    default: return nullptr;
    }
}

// FUN_06c25e30.
int CTriMeshArch::LockChannel(unsigned long channel)
{
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (channel == MESH_CHANNEL_EXTRA0 || channel == MESH_CHANNEL_EXTRA1 || channel == MESH_CHANNEL_EXTRA2 || channel == MESH_CHANNEL_EXTRA3)
    {
        if (group->m_ExtraStreams == nullptr)
            group->AllocateExtraStreams();
    }
    // TriMeshGroup::ChannelIndexArray is non-null exactly for the nine channels retail maps, and for
    // those TriMeshLockedSlot gives retail's slot (never 5).
    const unsigned long** indexArray = group->ChannelIndexArray(channel);
    if (indexArray == nullptr)
        return -1;
    const int slot = TriMeshLockedSlot(channel);
    const unsigned long* source = *indexArray;
    if (source == nullptr)
        return -1;
    unsigned short* copy = (unsigned short*)new unsigned char[group->m_IndexCount * 2];
    m_Locked[slot] = copy;
    const unsigned long* base = source + group->m_MinIndex;
    for (unsigned long index = 0; index < group->m_IndexCount; ++index)
        copy[index] = (unsigned short)(base[group->m_Indices[index]]);
    return 0;
}

// FUN_06c26000.
int CTriMeshArch::UnlockChannel(unsigned long channel)
{
    TriMeshGroup* group = m_Groups[m_Cursor];
    unsigned long* dest = nullptr;
    unsigned short** slot = nullptr;
    const bool extra = (channel == MESH_CHANNEL_EXTRA0 || channel == MESH_CHANNEL_EXTRA1 || channel == MESH_CHANNEL_EXTRA2 || channel == MESH_CHANNEL_EXTRA3);
    if (!extra || group->m_ExtraStreams != nullptr)
    {
        // Non-null exactly for the nine mapped channels (see LockChannel).
        const unsigned long** indexArray = group->ChannelIndexArray(channel);
        if (indexArray != nullptr)
        {
            dest = (unsigned long*)*indexArray;
            slot = &m_Locked[TriMeshLockedSlot(channel)];
        }
    }
    // Retail (FUN_06c26000) goes on with a null slot for an unmapped channel (or an extra one
    // without streams) and dereferences it; LockChannel answers -1 there, and so does the port.
    if (slot == nullptr)
        return -1;
    if (m_EditMode == MESH_OPEN_EDIT)
    {
        group->m_MinIndex = 0;
        TriMeshGroup* edited = m_Groups[m_Cursor];
        const unsigned short* written = *slot;
        for (unsigned long index = 0; index < edited->m_IndexCount; ++index)
            dest[edited->m_Indices[index]] = written[index];
        m_Groups[m_Cursor]->Rebase();
    }
    delete[] (const unsigned char*)(*slot);
    *slot = nullptr;
    return 0;
}

// FUN_06c261b0: Locked[5] (+0x204) holds 0, 1, 2, ...
int CTriMeshArch::LockEdgeAngles()
{
    TriMeshGroup* group = m_Groups[m_Cursor];
    if (group->m_EdgeAngles == nullptr)
        return -1;
    const int count = (int)(group->m_EdgeCount >> 1);
    m_Locked[5] = (unsigned short*)new unsigned char[(unsigned long)count * 2];
    for (int index = 0; index < count; ++index)
        m_Locked[5][index] = (unsigned short)index;
    return 0;
}

// FUN_06c26200.
int CTriMeshArch::UnlockEdgeAngles()
{
    delete[] (const unsigned char*)m_Locked[5];
    m_Locked[5] = nullptr;
    return 0;
}

// ---------------------------------------------------------------------------------------
// Counts, bounds
// ---------------------------------------------------------------------------------------

// FUN_06c26220: triangles over every group (a strip counts IndexCount - 2, a list IndexCount / 3).
int CTriMeshArch::TriangleCount()
{
    unsigned long total = 0;
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        const TriMeshGroup* group = m_Groups[index];
        if (group->m_Type == D3DPT_TRIANGLESTRIP)
            total += group->m_IndexCount - 2;
        else
            total += group->m_IndexCount / 3;
    }
    return (int)total;
}

// FUN_06c26260: vertices over every group -- a private descriptor's srcCount each time, the
// shared descriptor's once.
int CTriMeshArch::VertexCount()
{
    unsigned char sharedCounted = 0;
    unsigned long total = 0;
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        const TriMeshGroup* group = m_Groups[index];
        if (group->m_Vertices != group->m_SharedVertices)
            total += group->m_Vertices->srcCount;
        else if (sharedCounted == 0)
        {
            total += group->m_SharedVertices->srcCount;
            sharedCounted = 1;
        }
    }
    return (int)total;
}

// FUN_06c265f0 (thiscall).
bool CTriMeshArch::GetPrebuiltListing(void** out)
{
    *out = m_PrebuiltVertexBuffer;
    return m_PrebuiltVertexBuffer != nullptr;
}

// FUN_06c25790.
int CTriMeshArch::GetBox(float* out)
{
    if ((m_Flags & TRI_MESH_ARCH_LOADED) == 0)
        return -1;
    if ((m_Flags & TRI_MESH_ARCH_BOX_CACHED) == 0)
    {
        for (int index = 0; index < 6; ++index)
            m_Box[index] = 0.0f;
        const unsigned long count = m_Vertices.position.count;
        if (count != 0)
        {
            const float* point = (const float*)m_Vertices.position.base;
            m_Box[1] = point[0];
            m_Box[0] = point[0];
            m_Box[3] = point[1];
            m_Box[2] = point[1];
            m_Box[5] = point[2];
            m_Box[4] = point[2];
            point += 3;
            for (unsigned long index = 1; index < count; ++index)
            {
                if (point[0] > m_Box[0])
                    m_Box[0] = point[0];
                else if (point[0] < m_Box[1])
                    m_Box[1] = point[0];
                if (point[1] > m_Box[2])
                    m_Box[2] = point[1];
                else if (point[1] < m_Box[3])
                    m_Box[3] = point[1];
                if (point[2] > m_Box[4])
                    m_Box[4] = point[2];
                else if (point[2] < m_Box[5])
                    m_Box[5] = point[2];
                point += 3;
            }
            m_Flags |= TRI_MESH_ARCH_BOX_CACHED;
        }
    }
    for (int index = 0; index < 6; ++index)
        out[index] = m_Box[index];
    return 0;
}

// FUN_06c25d40. Retail never advances the point pointer in the summing loop (the result is the
// first vertex) and tests the sphere bit 0x2 while recording 0x8; the port sums every vertex and
// tests 0x8.
int CTriMeshArch::GetCenter(Vector* out)
{
    if ((m_Flags & TRI_MESH_ARCH_LOADED) == 0)
        return -1;
    if ((m_Flags & TRI_MESH_ARCH_CENTER_CACHED) != 0)
    {
        *out = m_Center;
        return 0;
    }
    m_Center.z = 0.0f;
    m_Center.y = 0.0f;
    m_Center.x = 0.0f;
    const unsigned long count = m_Vertices.position.count;
    if (count != 0)
    {
        const float* point = (const float*)m_Vertices.position.base;
        for (unsigned long index = 0; index < count; ++index, point += 3)
        {
            m_Center.x = m_Center.x + point[0];
            m_Center.y = point[1] + m_Center.y;
            m_Center.z = point[2] + m_Center.z;
        }
        // The count converts unsigned; 1 / count (1.0f is DAT_06c361ec) stays on the x87 stack.
        const double scale = 1.0 / (double)count;
        m_Center.x = (float)(scale * m_Center.x);
        m_Center.y = (float)(scale * m_Center.y);
        m_Center.z = (float)(scale * m_Center.z);
        m_Flags |= TRI_MESH_ARCH_CENTER_CACHED;
    }
    *out = m_Center;
    return 0;
}

// FUN_06c258c0.
int CTriMeshArch::GetSphere(Vector* outCenter, float* outRadius)
{
    if ((m_Flags & TRI_MESH_ARCH_LOADED) == 0)
        return -1;
    if ((m_Flags & TRI_MESH_ARCH_SPHERE_CACHED) != 0)
    {
        *outCenter = m_SphereCenter;
        *outRadius = m_SphereRadius;
        return 0;
    }
    m_SphereCenter.z = 0.0f;
    m_SphereCenter.y = 0.0f;
    m_SphereCenter.x = 0.0f;
    m_SphereRadius = 0.0f;
    const unsigned long count = m_Vertices.position.count;
    if (count != 0)
    {
        const float* points = (const float*)m_Vertices.position.base;
        unsigned long minX = 0;
        unsigned long maxX = 0;
        unsigned long minY = 0;
        unsigned long maxY = 0;
        unsigned long minZ = 0;
        unsigned long maxZ = 0;
        for (unsigned long index = 1; index < count; ++index)
        {
            const float* point = points + index * 3;
            // Only a strictly smaller (ordered) value takes the new minimum.
            if (point[0] < points[minX * 3])
                minX = index;
            else if (point[0] > points[maxX * 3])
                maxX = index;
            if (point[1] < points[minY * 3 + 1])
                minY = index;
            else if (point[1] > points[maxY * 3 + 1])
                maxY = index;
            if (point[2] < points[minZ * 3 + 2])
                minZ = index;
            else if (point[2] > points[maxZ * 3 + 2])
                maxZ = index;
        }
        const float extentX = points[maxX * 3] - points[minX * 3];
        const float extentY = points[maxY * 3 + 1] - points[minY * 3 + 1];
        const float extentZ = points[maxZ * 3 + 2] - points[minZ * 3 + 2];
        const float sumX = points[minX * 3] + points[maxX * 3];
        const float sumY = points[maxY * 3 + 1] + points[minY * 3 + 1];
        const float sumZ = points[maxZ * 3 + 2] + points[minZ * 3 + 2];
        // FUN_06c25d10 (Out = In * 0.5f), each product stored as float.
        m_SphereCenter = {0.5f * sumX, 0.5f * sumY, 0.5f * sumZ};
        // The largest extent, ties going to the later operand.
        float largest = 0.0f;
        const float largerXY = (extentX > extentY) ? extentX : extentY;
        if (largerXY > extentZ)
            largest = (extentX > extentY) ? extentX : extentY;
        else
            largest = extentZ;
        const double radius = (double)largest * 0.5;
        m_SphereRadius = (float)radius;
        float radiusSquared = (float)(radius * radius);
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* point = points + index * 3;
            // FUN_06c25ce0: Delta = Point - Centre, stored as float.
            const float deltaX = point[0] - m_SphereCenter.x;
            const float deltaY = point[1] - m_SphereCenter.y;
            const float deltaZ = point[2] - m_SphereCenter.z;
            const double distanceSquared = (double)deltaY * deltaY +
                                           (double)deltaZ * deltaZ +
                                           (double)deltaX * deltaX;
            // A point that is not outside (or unordered) is skipped.
            if (!(distanceSquared > (double)radiusSquared))
                continue;
            const double distance = std::sqrt(distanceSquared);
            const float distanceFloat = (float)distance;
            const double newRadius = (distance + (double)m_SphereRadius) * 0.5;
            m_SphereRadius = (float)newRadius;
            radiusSquared = (float)(newRadius * newRadius);
            const float toward = (float)((double)distanceFloat - newRadius);
            // FUN_06c25d10 twice (Point * (d - r'), Centre * r'), summed (FUN_06c25cc0), then each
            // component times 1 / d and FUN_06c25cc0 again.
            const float partX = toward * point[0];
            const float partY = toward * point[1];
            const float partZ = toward * point[2];
            const float keepX = m_SphereRadius * m_SphereCenter.x;
            const float keepY = m_SphereRadius * m_SphereCenter.y;
            const float keepZ = m_SphereRadius * m_SphereCenter.z;
            const float sumCenterX = partX + keepX;
            const float sumCenterY = partY + keepY;
            const float sumCenterZ = partZ + keepZ;
            const double inverse = 1.0 / (double)distanceFloat;
            m_SphereCenter = {(float)((double)sumCenterX * inverse), (float)((double)sumCenterY * inverse), (float)((double)sumCenterZ * inverse)};
        }
        m_Flags |= TRI_MESH_ARCH_SPHERE_CACHED;
    }
    *outCenter = m_SphereCenter;
    *outRadius = m_SphereRadius;
    return 0;
}

// ---------------------------------------------------------------------------------------
// Vertex compaction (private / shared descriptors)
// ---------------------------------------------------------------------------------------

// FUN_06c26c40 (cdecl; map, count, sentinel): every entry equal to the sentinel is renumbered
// 0, 1, 2, ... in order.
static void TriMeshDenseMap(long* map, long count, long sentinel)
{
    long next = 0;
    for (long index = 0; index < count; ++index)
    {
        if (map[index] == sentinel)
        {
            map[index] = next;
            next += 1;
        }
    }
}

static long* TriMeshNewMap(unsigned long count)
{
    long* map = (long*)new unsigned char[count * 4];
    std::memset(map, 0xFF, count * 4);
    return map;
}

// FUN_06c26c70 (cdecl).
static void TriMeshCompactStream(const RpVertexStream* source, long sourceVertexCount, RpVertexStream* dest,
                                 unsigned long destVertexCount, unsigned long destElementCount,
                                 const long* vertexMap, const long* elementMap)
{
    dest->byteSize = source->byteSize;
    dest->stride = source->byteSize;
    dest->indexArray = (unsigned long*)new unsigned char[destVertexCount * 4];
    dest->count = destElementCount;
    dest->base = new unsigned char[dest->stride * destElementCount];
    const unsigned long* sourceIndices = source->indexArray;
    unsigned long* destIndices = (unsigned long*)dest->indexArray;
    for (long vertex = 0; vertex < sourceVertexCount; ++vertex)
    {
        const long newVertex = vertexMap[vertex];
        if (newVertex >= 0)
            destIndices[newVertex] = (unsigned long)(elementMap[sourceIndices[vertex]]);
    }
    for (unsigned long element = 0; element < source->count; ++element)
    {
        const long newElement = elementMap[element];
        if (newElement >= 0)
            std::memcpy((unsigned char*)dest->base + dest->stride * newElement,
                        source->base + source->stride * element, source->byteSize);
    }
}

// FUN_06c26700 (cdecl): 0 after compacting into Dest, -1 when every vertex and element is used.
static int TriMeshCompactInto(TriMeshGroup** list, int groupCount, const RpVertexSrcDesc* source,
                              RpVertexSrcDesc* dest)
{
    long* vertexMap = TriMeshNewMap(source->srcCount);
    long* positionMap = nullptr;
    if (((unsigned char)source->srcFvf & D3DFVF_XYZ) != 0)
        positionMap = TriMeshNewMap(source->position.count);
    long* normalMap = nullptr;
    if (((unsigned char)source->srcFvf & D3DFVF_NORMAL) != 0)
        normalMap = TriMeshNewMap(source->normal.count);
    long* tex0Map = nullptr;
    if ((source->srcFvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX1)
        tex0Map = TriMeshNewMap(source->tex[0].count);
    long* tex1Map = nullptr;
    if ((source->srcFvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX2)
        tex1Map = TriMeshNewMap(source->tex[1].count);
    long* colorMap = nullptr;
    if (((unsigned char)source->srcFvf & D3DFVF_DIFFUSE) != 0)
        colorMap = TriMeshNewMap(source->diffuse.count);

    unsigned long verticesUsed = 0;
    unsigned long positionsUsed = 0;
    unsigned long normalsUsed = 0;
    unsigned long tex0Used = 0;
    unsigned long tex1Used = 0;
    unsigned long colorsUsed = 0;
    const unsigned long* positionIndices = source->position.indexArray;
    const unsigned long* normalIndices = source->normal.indexArray;
    const unsigned long* tex0Indices = source->tex[0].indexArray;
    const unsigned long* tex1Indices = source->tex[1].indexArray;
    const unsigned long* colorIndices = source->diffuse.indexArray;
    for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
    {
        TriMeshGroup* group = list[groupIndex];
        group->Unrebase();
        for (unsigned long corner = 0; corner < group->m_IndexCount; ++corner)
        {
            const unsigned short vertex = group->m_Indices[corner];
            if (vertexMap[vertex] != -1)
                continue;
            verticesUsed += 1;
            vertexMap[vertex] = -2;
            if (positionMap != nullptr && positionMap[positionIndices[vertex]] == -1)
            {
                positionMap[positionIndices[vertex]] = -2;
                positionsUsed += 1;
            }
            if (normalMap != nullptr && normalMap[normalIndices[vertex]] == -1)
            {
                normalMap[normalIndices[vertex]] = -2;
                normalsUsed += 1;
            }
            if (tex0Map != nullptr && tex0Map[tex0Indices[vertex]] == -1)
            {
                tex0Map[tex0Indices[vertex]] = -2;
                tex0Used += 1;
            }
            if (tex1Map != nullptr && tex1Map[tex1Indices[vertex]] == -1)
            {
                tex1Map[tex1Indices[vertex]] = -2;
                tex1Used += 1;
            }
            if (colorMap != nullptr && colorMap[colorIndices[vertex]] == -1)
            {
                colorMap[colorIndices[vertex]] = -2;
                colorsUsed += 1;
            }
        }
    }

    if (verticesUsed == source->srcCount && positionsUsed == source->position.count &&
        normalsUsed == source->normal.count && tex0Used == source->tex[0].count &&
        tex1Used == source->tex[1].count && colorsUsed == source->diffuse.count)
    {
        delete[] (const unsigned char*)vertexMap;
        delete[] (const unsigned char*)positionMap;
        delete[] (const unsigned char*)normalMap;
        delete[] (const unsigned char*)tex0Map;
        delete[] (const unsigned char*)tex1Map;
        delete[] (const unsigned char*)colorMap;
        for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
            list[groupIndex]->Rebase();
        return -1;
    }

    dest->flags = source->flags;
    dest->srcFvf = source->srcFvf;
    TriMeshDenseMap(vertexMap, (long)source->srcCount, -2);
    TriMeshDenseMap(positionMap, (long)(source->position.count), -2);
    TriMeshDenseMap(normalMap, (long)(source->normal.count), -2);
    TriMeshDenseMap(tex0Map, (long)(source->tex[0].count), -2);
    TriMeshDenseMap(tex1Map, (long)(source->tex[1].count), -2);
    TriMeshDenseMap(colorMap, (long)(source->diffuse.count), -2);
    for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
    {
        TriMeshGroup* group = list[groupIndex];
        for (unsigned long corner = 0; corner < group->m_IndexCount; ++corner)
            group->m_Indices[corner] = (unsigned short)(vertexMap[group->m_Indices[corner]]);
        for (unsigned long edge = 0; edge < group->m_EdgeCount; ++edge)
            group->m_EdgeIndices[edge] = (unsigned short)(positionMap[group->m_EdgeIndices[edge]]);
        group->Rebase();
    }
    dest->srcCount = verticesUsed;
    const long sourceCount = (long)source->srcCount;
    if (positionMap != nullptr)
        TriMeshCompactStream(&source->position, sourceCount, &dest->position, verticesUsed, positionsUsed,
                             vertexMap, positionMap);
    if (normalMap != nullptr)
        TriMeshCompactStream(&source->normal, sourceCount, &dest->normal, verticesUsed, normalsUsed,
                             vertexMap, normalMap);
    if (tex0Map != nullptr)
        TriMeshCompactStream(&source->tex[0], sourceCount, &dest->tex[0], verticesUsed, tex0Used,
                             vertexMap, tex0Map);
    if (tex1Map != nullptr)
        TriMeshCompactStream(&source->tex[1], sourceCount, &dest->tex[1], verticesUsed, tex1Used,
                             vertexMap, tex1Map);
    if (colorMap != nullptr)
        TriMeshCompactStream(&source->diffuse, sourceCount, &dest->diffuse, verticesUsed, colorsUsed,
                             vertexMap, colorMap);
    delete[] (const unsigned char*)vertexMap;
    delete[] (const unsigned char*)positionMap;
    delete[] (const unsigned char*)normalMap;
    delete[] (const unsigned char*)tex0Map;
    delete[] (const unsigned char*)tex1Map;
    delete[] (const unsigned char*)colorMap;
    return 0;
}

// FUN_06c27aa0. Retail runs the copy fallback on a result of 1 (`call 06C26700; cmp eax,1;
// jne`), which FUN_06c26700 never returns: its -1 means every shared vertex is used and nothing
// was written, and retail then keeps the fresh, empty descriptor. The port copies the shared
// descriptor on -1.
void TriMeshGroup::PrivatizeVertices()
{
    if (m_Vertices != m_SharedVertices)
        return;
    m_Vertices = TriMeshDescNew();
    TriMeshGroup* list[1];
    list[0] = this;
    if (TriMeshCompactInto(list, 1, m_SharedVertices, m_Vertices) == -1)
        TriMeshDescCopy(m_SharedVertices, m_Vertices);
}

// FUN_06c26610: in m_EditMode 2 the edited group is made private (FUN_06c27aa0). 0.
int CTriMeshArch::PrivatizeCursorGroup()
{
    if (m_EditMode == MESH_OPEN_EDIT)
        m_Groups[m_Cursor]->PrivatizeVertices();
    return 0;
}

// FUN_06c26630.
int CTriMeshArch::ShareGroupVertices(bool all)
{
    const size_t size = (m_Groups.data() == nullptr) ? 0 : m_Groups.size();
    TriMeshGroup** shared = reinterpret_cast<TriMeshGroup**>(new unsigned char[size * 4]);
    int sharedCount = 0;
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        TriMeshGroup* group = m_Groups[index];
        if (group->m_Vertices == group->m_SharedVertices)
        {
            shared[sharedCount] = group;
            sharedCount += 1;
        }
    }
    if (sharedCount <= 0)
        TriMeshDescFree(&m_Vertices);
    else if ((m_Groups.data() != nullptr && (size_t)sharedCount < m_Groups.size()) || all)
    {
        RpVertexSrcDesc compacted;
        std::memset(&compacted, 0, sizeof(compacted));
        if (TriMeshCompactInto(shared, sharedCount, &m_Vertices, &compacted) == 0)
        {
            TriMeshDescFree(&m_Vertices);
            m_Vertices = compacted;
        }
    }
    delete[] (const unsigned char*)shared;
    return 0;
}

// Copies Count elements of Bytes bytes from Source (at SourceStride) to Dest + (Offset + i) *
// DestStride -- the element loops of FUN_06c25140.
static void TriMeshAppendElements(unsigned char* dest, unsigned long destStride, unsigned long offset,
                                  const unsigned char* source, unsigned long sourceStride, unsigned long count,
                                  unsigned long bytes)
{
    for (unsigned long element = 0; element < count; ++element)
        std::memcpy(dest + (element + offset) * destStride, source + sourceStride * element, bytes);
}

// The index loops of FUN_06c25140: Dest[VertexOffset + v] = Source[v] + ElementOffset.
static void TriMeshAppendIndices(unsigned long* dest, unsigned long vertexOffset, const unsigned long* source,
                                 unsigned long vertexCount, unsigned long elementOffset)
{
    unsigned long* out = dest + vertexOffset;
    const unsigned long* in = source;
    for (unsigned long vertex = 0; vertex < vertexCount; ++vertex)
        out[vertex] = in[vertex] + elementOffset;
}

// FUN_06c25140.
int CTriMeshArch::CompactVertices()
{
    TriMeshGroup** begin = m_Groups.data();
    const size_t count = m_Groups.size();
    TriMeshGroup* first = begin[0];
    unsigned char same = 1;
    unsigned long sumVertices = 0;
    unsigned long sumPositions = 0;
    unsigned long sumNormals = 0;
    unsigned long sumTex0 = 0;
    unsigned long sumTex1 = 0;
    unsigned long sumColors = 0;
    for (size_t index = 0; index < count; ++index)
    {
        const RpVertexSrcDesc* desc = begin[index]->m_Vertices;
        if (desc == &m_Vertices)
            return 0;
        if (first->m_Vertices->srcFvf == desc->srcFvf && first->m_Vertices->flags == desc->flags)
        {
            const unsigned long fvf = desc->srcFvf;
            sumVertices += desc->srcCount;
            if (((unsigned char)fvf & D3DFVF_XYZ) != 0)
                sumPositions += desc->position.count;
            if (((unsigned char)fvf & D3DFVF_NORMAL) != 0)
                sumNormals += desc->normal.count;
            if ((fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX1)
                sumTex0 += desc->tex[0].count;
            if ((fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX2)
                sumTex1 += desc->tex[1].count;
            if (((unsigned char)fvf & D3DFVF_DIFFUSE) != 0)
                sumColors += desc->diffuse.count;
        }
        else
            same = 0;
    }
    TriMeshDescFree(&m_Vertices);
    if (same == 0)
        return 0;
    if (begin != nullptr && count == 1)
    {
        m_Vertices = *begin[0]->m_Vertices;
        delete begin[0]->m_Vertices;
        begin[0]->m_Vertices = &m_Vertices;
        return 0;
    }

    const RpVertexSrcDesc* firstDesc = first->m_Vertices;
    m_Vertices.flags = firstDesc->flags;
    m_Vertices.srcFvf = firstDesc->srcFvf;
    m_Vertices.srcCount = sumVertices;
    m_Vertices.position.count = sumPositions;
    m_Vertices.position.byteSize = firstDesc->position.byteSize;
    m_Vertices.position.stride = firstDesc->position.stride;
    m_Vertices.position.indexArray = (unsigned long*)new unsigned char[sumVertices * 4];
    m_Vertices.position.base = new unsigned char[firstDesc->position.stride * sumPositions];
    if (sumNormals != 0)
    {
        m_Vertices.normal.count = sumNormals;
        m_Vertices.normal.byteSize = firstDesc->normal.byteSize;
        m_Vertices.normal.stride = firstDesc->normal.stride;
        m_Vertices.normal.indexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        m_Vertices.normal.base = new unsigned char[firstDesc->normal.stride * sumNormals];
    }
    if (sumTex0 != 0)
    {
        m_Vertices.tex[0].count = sumTex0;
        m_Vertices.tex[0].byteSize = firstDesc->tex[0].byteSize;
        m_Vertices.tex[0].stride = firstDesc->tex[0].stride;
        m_Vertices.tex[0].indexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        m_Vertices.tex[0].base = new unsigned char[firstDesc->tex[0].stride * sumTex0];
    }
    if (sumTex1 != 0)
    {
        m_Vertices.tex[1].count = sumTex1;
        m_Vertices.tex[1].byteSize = firstDesc->tex[1].byteSize;
        m_Vertices.tex[1].stride = firstDesc->tex[1].stride;
        m_Vertices.tex[1].indexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        m_Vertices.tex[1].base = new unsigned char[firstDesc->tex[1].stride * sumTex1];
    }
    if (sumColors != 0)
    {
        m_Vertices.diffuse.count = sumColors;
        m_Vertices.diffuse.byteSize = firstDesc->diffuse.byteSize;
        m_Vertices.diffuse.stride = firstDesc->diffuse.stride;
        m_Vertices.diffuse.indexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        m_Vertices.diffuse.base = new unsigned char[firstDesc->diffuse.stride * sumColors];
    }

    unsigned long doneVertices = 0;
    unsigned long donePositions = 0;
    unsigned long doneNormals = 0;
    unsigned long doneTex0 = 0;
    unsigned long doneTex1 = 0;
    unsigned long doneColors = 0;
    for (size_t index = 0; index < count; ++index)
    {
        TriMeshGroup* group = begin[index];
        group->Unrebase();
        for (unsigned long corner = 0; corner < group->m_IndexCount; ++corner)
            group->m_Indices[corner] = (unsigned short)(
                group->m_Indices[corner] + (unsigned short)doneVertices);
        RpVertexSrcDesc* desc = group->m_Vertices;
        unsigned long* positionOut = (unsigned long*)m_Vertices.position.indexArray;
        TriMeshAppendIndices(positionOut, doneVertices, desc->position.indexArray, desc->srcCount, donePositions);
        TriMeshAppendElements((unsigned char*)m_Vertices.position.base, m_Vertices.position.stride,
                              donePositions, desc->position.base, desc->position.stride, desc->position.count, 0xC);
        if (sumNormals != 0)
        {
            TriMeshAppendIndices((unsigned long*)m_Vertices.normal.indexArray, doneVertices,
                                 desc->normal.indexArray, desc->srcCount, doneNormals);
            TriMeshAppendElements((unsigned char*)m_Vertices.normal.base, m_Vertices.normal.stride,
                                  doneNormals, desc->normal.base, desc->normal.stride, desc->normal.count, 0xC);
        }
        if (sumTex0 != 0)
        {
            TriMeshAppendIndices((unsigned long*)m_Vertices.tex[0].indexArray, doneVertices,
                                 desc->tex[0].indexArray, desc->srcCount, doneTex0);
            TriMeshAppendElements((unsigned char*)(m_Vertices.tex[0].base), m_Vertices.tex[0].stride,
                                  doneTex0, desc->tex[0].base, desc->tex[0].stride, desc->tex[0].count,
                                  m_Vertices.tex[0].byteSize);
        }
        if (sumTex1 != 0)
        {
            TriMeshAppendIndices((unsigned long*)m_Vertices.tex[1].indexArray, doneVertices,
                                 desc->tex[1].indexArray, desc->srcCount, doneTex1);
            TriMeshAppendElements((unsigned char*)(m_Vertices.tex[1].base), m_Vertices.tex[1].stride,
                                  doneTex1, desc->tex[1].base, desc->tex[1].stride, desc->tex[1].count,
                                  m_Vertices.tex[1].byteSize);
        }
        if (sumColors != 0)
        {
            TriMeshAppendIndices((unsigned long*)m_Vertices.diffuse.indexArray, doneVertices,
                                 desc->diffuse.indexArray, desc->srcCount, doneColors);
            TriMeshAppendElements((unsigned char*)m_Vertices.diffuse.base, m_Vertices.diffuse.stride,
                                  doneColors, desc->diffuse.base, desc->diffuse.stride, desc->diffuse.count,
                                  m_Vertices.diffuse.byteSize);
        }
        doneVertices += desc->srcCount;
        doneNormals += desc->normal.count;
        doneTex0 += desc->tex[0].count;
        doneTex1 += desc->tex[1].count;
        donePositions += desc->position.count;
        doneColors += desc->diffuse.count;
        TriMeshDescFree(desc);
        delete desc;
        group->m_Vertices = &m_Vertices;
        group->Rebase();
    }
    return 0;
}

// ---------------------------------------------------------------------------------------
// Plane split (IRenderComponent::SplitByPlane)
// ---------------------------------------------------------------------------------------

// FUN_06c27ba0.
unsigned long TriMeshGroup::ClassifyTriangle(int triangle, const float* plane, float planeD) const
{
    const RpVertexSrcDesc* desc = m_Vertices;
    const unsigned long* positionIndices = desc->position.indexArray;
    const unsigned long stride = desc->position.stride;
    const unsigned char* base = desc->position.base;
    const unsigned short* corner = m_Indices + triangle * 3;
    const float* p0 = (const float*)(base + positionIndices[corner[0]] * stride);
    const float* p1 = (const float*)(base + positionIndices[corner[1]] * stride);
    const float* p2 = (const float*)(base + positionIndices[corner[2]] * stride);
    const double negD = -(double)planeD;
    const double dot0 = (double)p0[2] * plane[2] + (double)p0[1] * plane[1] +
                        (double)plane[0] * p0[0];
    const double dot1 = (double)p1[2] * plane[2] + (double)p1[1] * plane[1] +
                        (double)plane[0] * p1[0];
    const double dot2 = (double)p2[2] * plane[2] + (double)p2[1] * plane[1] +
                        (double)plane[0] * p2[0];
    const int side0 = (dot0 > negD) ? 1 : 2;
    const int side1 = (dot1 > negD) ? 1 : 2;
    const int side2 = (dot2 > negD) ? 1 : 2;
    if (side0 == 1)
    {
        if (side1 == 1)
            return (side2 == 1) ? TRI_MESH_TRIANGLE_ALL_FRONT : TRI_MESH_TRIANGLE_FRONT_FRONT_BACK;
        return (side2 == 1) ? TRI_MESH_TRIANGLE_FRONT_BACK_FRONT : TRI_MESH_TRIANGLE_FRONT_BACK_BACK;
    }
    if (side1 == 2)
        return (side2 == 2) ? TRI_MESH_TRIANGLE_ALL_BACK : TRI_MESH_TRIANGLE_BACK_BACK_FRONT;
    return (side2 == 2) ? TRI_MESH_TRIANGLE_BACK_FRONT_BACK : TRI_MESH_TRIANGLE_BACK_FRONT_FRONT;
}

// FUN_06c27b00.
void TriMeshGroup::CopyTriangles(const TriMeshGroup* source, const unsigned long* classes, unsigned long wanted, unsigned long count)
{
    m_IndexCount = count * 3;
    m_Indices = (unsigned short*)new unsigned char[m_IndexCount * 2];
    unsigned long written = 0;
    const unsigned long triangles = source->m_IndexCount / 3;
    for (unsigned long triangle = 0; triangle < triangles; ++triangle)
    {
        if (classes[triangle] != wanted)
            continue;
        m_Indices[written] = source->m_Indices[triangle * 3];
        m_Indices[written + 1] = source->m_Indices[triangle * 3 + 1];
        m_Indices[written + 2] = source->m_Indices[triangle * 3 + 2];
        written += 3;
    }
    PrivatizeVertices();
}

// FUN_06c24d00.
int CTriMeshArch::SplitByPlane(const float* plane, float planeD, unsigned char splitFlags,
                               CTriMeshArch** outFront, CTriMeshArch** outBack)
{
    *outFront = new CTriMeshArch();
    *outBack = new CTriMeshArch();
    for (size_t groupIndex = 0; groupIndex < m_Groups.size(); ++groupIndex)
    {
        TriMeshGroup* source = m_Groups[groupIndex];
        const unsigned char strip = (source->m_Type == D3DPT_TRIANGLESTRIP) ? 1 : 0;
        int frontCount = 0;
        int backCount = 0;
        int straddleCount = 0;
        unsigned short* stripIndices = nullptr;
        unsigned long stripCount = 0;
        if (strip != 0)
        {
            stripCount = source->m_IndexCount;
            stripIndices = source->m_Indices;
            const unsigned long slots = stripCount - 2;
            // Retail allocates (n-2)*2 bytes (06c24d9c) for up to 3 * Slots ushorts written; the
            // port allocates 3 * Slots, as ConvertStripToList (FUN_06c29090) does.
            unsigned short* list = (unsigned short*)new unsigned char[slots * 3 * 2];
            source->m_Indices = list;
            source->m_IndexCount = 0;
            for (unsigned long index = 0; index < slots; ++index)
            {
                const unsigned short a = stripIndices[index];
                const unsigned short b = stripIndices[index + 1];
                const unsigned short c = stripIndices[index + 2];
                if (a == b || b == c || c == a)
                    continue;
                list[source->m_IndexCount] = a;
                if ((index & 1) != 0)
                {
                    list[source->m_IndexCount + 1] = c;
                    list[source->m_IndexCount + 2] = b;
                }
                else
                {
                    list[source->m_IndexCount + 1] = b;
                    list[source->m_IndexCount + 2] = c;
                }
                source->m_IndexCount += 3;
            }
            source->m_Type = D3DPT_TRIANGLELIST;
        }

        const int triangles = (int)(source->m_IndexCount / 3);
        unsigned long* classes = (unsigned long*)new unsigned char[(unsigned long)triangles * 4];
        for (int triangle = 0; triangle < triangles; ++triangle)
        {
            const unsigned long classValue = source->ClassifyTriangle(triangle, plane, planeD);
            classes[triangle] = classValue;
            if (classValue == TRI_MESH_TRIANGLE_ALL_FRONT)
                frontCount += 1;
            else if (classValue == TRI_MESH_TRIANGLE_ALL_BACK)
                backCount += 1;
            else if ((splitFlags & 0x1) == 0 && (classValue & TRI_MESH_TRIANGLE_STRADDLES) != 0)
            {
                if ((splitFlags & 0xC) != 0)
                    straddleCount += 1;
                else if ((classValue & (TRI_MESH_PATTERN_FRONT_FRONT_BACK | TRI_MESH_PATTERN_FRONT_BACK_FRONT | TRI_MESH_PATTERN_BACK_FRONT_FRONT)) != 0)
                {
                    classes[triangle] = TRI_MESH_TRIANGLE_ALL_FRONT;
                    frontCount += 1;
                }
                else
                {
                    classes[triangle] = TRI_MESH_TRIANGLE_ALL_BACK;
                    backCount += 1;
                }
            }
        }

        TriMeshGroup* front = TriMeshGroupNew();
        front->CopyHeader(source);
        front->m_Vertices = &(*outFront)->m_Vertices;
        front->m_SharedVertices = front->m_Vertices;
        TriMeshGroup* back = TriMeshGroupNew();
        back->CopyHeader(source);
        back->m_Vertices = &(*outBack)->m_Vertices;
        back->m_SharedVertices = back->m_Vertices;
        if (frontCount > 0)
        {
            front->m_Vertices = source->m_Vertices;
            front->m_SharedVertices = front->m_Vertices;
            front->CopyTriangles(source, classes, TRI_MESH_TRIANGLE_ALL_FRONT, (unsigned long)frontCount);
            front->m_SharedVertices = &(*outFront)->m_Vertices;
        }
        if (backCount > 0)
        {
            back->m_Vertices = source->m_Vertices;
            back->m_SharedVertices = back->m_Vertices;
            back->CopyTriangles(source, classes, TRI_MESH_TRIANGLE_ALL_BACK, (unsigned long)backCount);
            back->m_SharedVertices = &(*outBack)->m_Vertices;
        }
        if (straddleCount > 0)
            source->ClipStraddling(front, back, classes, straddleCount);
        if (front->m_IndexCount > 0)
        {
            (*outFront)->m_Groups.insert((*outFront)->m_Groups.end(), 1, front);
            (*outFront)->m_Cursor = (*outFront)->m_Groups.size();
        }
        else
        {
            front->ReleaseResources();
            delete front;
        }
        if (back->m_IndexCount > 0)
        {
            (*outBack)->m_Groups.insert((*outBack)->m_Groups.end(), 1, back);
            (*outBack)->m_Cursor = (*outBack)->m_Groups.size();
        }
        else
        {
            back->ReleaseResources();
            delete back;
        }
        delete[] (const unsigned char*)classes;
        if (strip == 0)
            continue;

        delete[] (const unsigned char*)source->m_Indices;
        source->m_Indices = stripIndices;
        source->m_IndexCount = stripCount;
        source->m_Type = D3DPT_TRIANGLESTRIP;
    }

    CTriMeshArch* frontArch = *outFront;
    CTriMeshArch* backArch = *outBack;
    if (frontArch->m_Groups.data() != nullptr && !frontArch->m_Groups.empty() && backArch->m_Groups.data() != nullptr &&
        !backArch->m_Groups.empty())
    {
        frontArch->CompactVertices();
        backArch->CompactVertices();
        frontArch->m_Flags = 1;
        backArch->m_Flags = 1;
        frontArch->m_Name[0] = '\0';
        backArch->m_Name[0] = '\0';
        return 0;
    }
    if (frontArch != nullptr)
        delete frontArch;
    *outFront = nullptr;
    if (backArch != nullptr)
        delete backArch;
    *outBack = nullptr;
    return -1;
}

// FUN_06c28ed0 (cdecl; stream, old vertex count, new vertex count): the element buffer grows by
// (New - Old) elements (Count elements copied over), the index array is reallocated to New dwords
// (Old copied over). Count is not changed.
static void TriMeshStreamGrow(RpVertexStream* stream, unsigned long oldCount, unsigned long newCount)
{
    unsigned char* elements = new unsigned char[(newCount - oldCount + stream->count) * stream->stride];
    std::memcpy(elements, stream->base, stream->stride * stream->count);
    delete[] stream->base;
    stream->base = elements;
    unsigned long* indices = (unsigned long*)new unsigned char[newCount * 4];
    std::memcpy(indices, stream->indexArray, oldCount * 4);
    delete[] (const unsigned char*)stream->indexArray;
    stream->indexArray = indices;
}

// One corner of FUN_06c27cc0's output: byteSize bytes appended to the stream, the vertex's index
// slot set to the element just written.
static void TriMeshStreamAppend(RpVertexStream* stream, unsigned long vertex, const unsigned char* source)
{
    std::memcpy((unsigned char*)stream->base + stream->stride * stream->count, source, stream->byteSize);
    ((unsigned long*)stream->indexArray)[vertex] = stream->count;
    stream->count += 1;
}

// The element a vertex names in a stream (base + index[vertex] * stride).
static const unsigned char* TriMeshStreamElement(const RpVertexStream* stream, unsigned short vertex)
{
    const unsigned long* indices = stream->indexArray;
    return stream->base + indices[vertex] * stream->stride;
}

// One output vertex of FUN_06c27cc0: position always, normal / tex0 / tex1 / diffuse per the source FVF, then the group gets the new
// vertex's index and srcCount grows.
static void TriMeshClipEmit(RpVertexSrcDesc* desc, TriMeshGroup* group, const unsigned char* position,
                            const unsigned char* normal, const unsigned char* tex0, const unsigned char* tex1,
                            const unsigned char* color, bool normalFlag, bool tex0Flag, bool tex1Flag, bool colorFlag)
{
    TriMeshStreamAppend(&desc->position, desc->srcCount, position);
    if (normalFlag)
        TriMeshStreamAppend(&desc->normal, desc->srcCount, normal);
    if (tex0Flag)
        TriMeshStreamAppend(&desc->tex[0], desc->srcCount, tex0);
    if (tex1Flag)
        TriMeshStreamAppend(&desc->tex[1], desc->srcCount, tex1);
    if (colorFlag)
        TriMeshStreamAppend(&desc->diffuse, desc->srcCount, color);
    group->m_Indices[group->m_IndexCount] = (unsigned short)desc->srcCount;
    group->m_IndexCount += 1;
    desc->srcCount += 1;
}

// A group still drawing its archetype's shared descriptor gets a zeroed private one carrying the
// source's Flags, srcFvf and the byteSize / Stride of every stream.
static void TriMeshClipPrepareDesc(TriMeshGroup* group, const RpVertexSrcDesc* source)
{
    if (group->m_SharedVertices != group->m_Vertices)
        return;
    RpVertexSrcDesc* desc = TriMeshDescNew();
    group->m_Vertices = desc;
    desc->flags = source->flags;
    desc->srcFvf = source->srcFvf;
    desc->position.byteSize = source->position.byteSize;
    desc->position.stride = source->position.stride;
    desc->normal.byteSize = source->normal.byteSize;
    desc->normal.stride = source->normal.stride;
    desc->tex[0].byteSize = source->tex[0].byteSize;
    desc->tex[0].stride = source->tex[0].stride;
    desc->tex[1].byteSize = source->tex[1].byteSize;
    desc->tex[1].stride = source->tex[1].stride;
    desc->diffuse.byteSize = source->diffuse.byteSize;
    desc->diffuse.stride = source->diffuse.stride;
}

static float TriMeshHalfSum(float a, float b)
{
    return (float)(((double)a + (double)b) * 0.5);
}

// The midpoint's z in all three FUN_06c27cc0 cases: the sum is rounded to a float local first,
// then halved and rounded again.
static float TriMeshHalfSumStored(float a, float b)
{
    const float sum = (float)((double)a + (double)b);
    return (float)((double)sum * 0.5);
}

// FUN_06c27cc0. Retail averages element [2] of the 2-float UVs (06C2828A, 06C2831D) for the
// second tex0 / tex1 midpoint component; the port averages [1]. Retail also gives new clip
// vertices the position midpoint as their normal, and so does the port.
void TriMeshGroup::ClipStraddling(TriMeshGroup* front, TriMeshGroup* back, const unsigned long* classes, int straddleCount) const
{
    if (straddleCount < 1)
        return;
    const unsigned long added = (unsigned long)straddleCount * 3;
    unsigned short* frontIndices = (unsigned short*)new unsigned char[(front->m_IndexCount + added) * 2];
    std::memcpy(frontIndices, front->m_Indices, front->m_IndexCount * 2);
    delete[] (const unsigned char*)front->m_Indices;
    front->m_Indices = frontIndices;
    unsigned short* backIndices = (unsigned short*)new unsigned char[(back->m_IndexCount + added) * 2];
    std::memcpy(backIndices, back->m_Indices, back->m_IndexCount * 2);
    delete[] (const unsigned char*)back->m_Indices;
    back->m_Indices = backIndices;

    const RpVertexSrcDesc* sourceDesc = m_Vertices;
    TriMeshClipPrepareDesc(front, sourceDesc);
    TriMeshClipPrepareDesc(back, sourceDesc);

    RpVertexSrcDesc* frontDesc = front->m_Vertices;
    RpVertexSrcDesc* backDesc = back->m_Vertices;
    const unsigned long fvf = sourceDesc->srcFvf;
    const bool normal = ((fvf >> 4) & 1) != 0;
    const bool tex0 = (fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX1;
    const bool tex1 = (fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX2;
    const bool color = ((fvf >> 6) & 1) != 0;
    TriMeshStreamGrow(&frontDesc->position, frontDesc->srcCount, frontDesc->srcCount + added);
    TriMeshStreamGrow(&backDesc->position, backDesc->srcCount, backDesc->srcCount + added);
    if (normal)
    {
        TriMeshStreamGrow(&frontDesc->normal, frontDesc->srcCount, frontDesc->srcCount + added);
        TriMeshStreamGrow(&backDesc->normal, backDesc->srcCount, backDesc->srcCount + added);
    }
    if (tex0)
    {
        TriMeshStreamGrow(&frontDesc->tex[0], frontDesc->srcCount, frontDesc->srcCount + added);
        TriMeshStreamGrow(&backDesc->tex[0], backDesc->srcCount, backDesc->srcCount + added);
    }
    if (tex1)
    {
        TriMeshStreamGrow(&frontDesc->tex[1], frontDesc->srcCount, frontDesc->srcCount + added);
        TriMeshStreamGrow(&backDesc->tex[1], backDesc->srcCount, backDesc->srcCount + added);
    }
    if (color)
    {
        TriMeshStreamGrow(&frontDesc->diffuse, frontDesc->srcCount, frontDesc->srcCount + added);
        TriMeshStreamGrow(&backDesc->diffuse, backDesc->srcCount, backDesc->srcCount + added);
    }

    // The two corner tables and the midpoint buffers. A stream the FVF lacks keeps whatever its
    // table held; it is never read.
    const unsigned char* positionA[3] = { nullptr, nullptr, nullptr };
    const unsigned char* positionB[3] = { nullptr, nullptr, nullptr };
    const unsigned char* normalA[3] = { nullptr, nullptr, nullptr };
    const unsigned char* normalB[3] = { nullptr, nullptr, nullptr };
    const unsigned char* tex0A[3] = { nullptr, nullptr, nullptr };
    const unsigned char* tex0B[3] = { nullptr, nullptr, nullptr };
    const unsigned char* tex1A[3] = { nullptr, nullptr, nullptr };
    const unsigned char* tex1B[3] = { nullptr, nullptr, nullptr };
    const unsigned char* colorA[3] = { nullptr, nullptr, nullptr };
    const unsigned char* colorB[3] = { nullptr, nullptr, nullptr };
    float midPosition[3] = { 0.0f, 0.0f, 0.0f };
    float midTex0[2] = { 0.0f, 0.0f };
    float midTex1[2] = { 0.0f, 0.0f };
    unsigned long midColor = 0;
    const unsigned char* mid = (const unsigned char*)midPosition;
    const unsigned char* midT0 = (const unsigned char*)midTex0;
    const unsigned char* midT1 = (const unsigned char*)midTex1;
    const unsigned char* midC = (const unsigned char*)(&midColor);

    const unsigned long triangles = m_IndexCount / 3;
    for (unsigned long triangle = 0; triangle < triangles; ++triangle)
    {
        const unsigned long classValue = classes[triangle];
        if ((classValue & TRI_MESH_TRIANGLE_STRADDLES) == 0)
            continue;
        const unsigned short* corner = m_Indices + triangle * 3;
        // Which corner pair is cut, as retail routes it: 0 = (P0, P2), 1 = (P1, P2),
        // 2 = (P0, P1).
        int cut = 0;
        if ((classValue & TRI_MESH_PATTERN_FRONT_BACK_BACK) != 0 || (classValue & TRI_MESH_PATTERN_BACK_FRONT_FRONT) != 0)
            cut = 2;
        else if ((classValue & TRI_MESH_PATTERN_BACK_FRONT_BACK) != 0 || (classValue & TRI_MESH_PATTERN_FRONT_BACK_FRONT) != 0)
            cut = 1;
        // A = (Keep0, Keep1, M) / B = (M, Keep2, Keep3) in corner indices, per the table above
        // (the 0x18 / 0x208 case puts M second in A).
        int a0 = 0;
        int a1 = 0;
        int b1 = 0;
        int b2 = 0;
        int edgeLeft = 0;
        int edgeRight = 0;
        unsigned long sideShift = 0;
        if (cut == 0)
        {
            a0 = 1; a1 = 2; b1 = 0; b2 = 1; edgeLeft = 0; edgeRight = 2; sideShift = 6;
        }
        else if (cut == 1)
        {
            a0 = 0; a1 = 1; b1 = 2; b2 = 0; edgeLeft = 1; edgeRight = 2; sideShift = 5;
        }
        else
        {
            a0 = 0; a1 = 2; b1 = 1; b2 = 2; edgeLeft = 0; edgeRight = 1; sideShift = 4;
        }

        const unsigned char* p[3];
        for (int index = 0; index < 3; ++index)
            p[index] = TriMeshStreamElement(&sourceDesc->position, corner[index]);
        const float* PL = (const float*)p[edgeLeft];
        const float* PR = (const float*)p[edgeRight];
        midPosition[0] = TriMeshHalfSum(PL[0], PR[0]);
        midPosition[1] = TriMeshHalfSum(PL[1], PR[1]);
        midPosition[2] = TriMeshHalfSumStored(PL[2], PR[2]);
        if (cut == 2)
        {
            positionA[0] = p[0]; positionA[1] = mid; positionA[2] = p[2];
        }
        else
        {
            positionA[0] = p[a0]; positionA[1] = p[a1]; positionA[2] = mid;
        }
        positionB[0] = mid; positionB[1] = p[b1]; positionB[2] = p[b2];

        if (normal)
        {
            const unsigned char* n[3];
            for (int index = 0; index < 3; ++index)
                n[index] = TriMeshStreamElement(&sourceDesc->normal, corner[index]);
            if (cut == 2)
            {
                normalA[0] = n[0]; normalA[1] = mid; normalA[2] = n[2];
            }
            else
            {
                normalA[0] = n[a0]; normalA[1] = n[a1]; normalA[2] = mid;
            }
            normalB[0] = mid; normalB[1] = n[b1]; normalB[2] = n[b2];
        }
        if (tex0)
        {
            const unsigned char* t[3];
            for (int index = 0; index < 3; ++index)
                t[index] = TriMeshStreamElement(&sourceDesc->tex[0], corner[index]);
            const float* TL = (const float*)t[edgeLeft];
            const float* TR = (const float*)t[edgeRight];
            midTex0[0] = TriMeshHalfSum(TL[0], TR[0]);
            midTex0[1] = TriMeshHalfSum(TL[1], TR[1]);
            if (cut == 2)
            {
                tex0A[0] = t[0]; tex0A[1] = midT0; tex0A[2] = t[2];
            }
            else
            {
                tex0A[0] = t[a0]; tex0A[1] = t[a1]; tex0A[2] = midT0;
            }
            tex0B[0] = midT0; tex0B[1] = t[b1]; tex0B[2] = t[b2];
        }
        if (tex1)
        {
            const unsigned char* t[3];
            for (int index = 0; index < 3; ++index)
                t[index] = TriMeshStreamElement(&sourceDesc->tex[1], corner[index]);
            const float* TL = (const float*)t[edgeLeft];
            const float* TR = (const float*)t[edgeRight];
            midTex1[0] = TriMeshHalfSum(TL[0], TR[0]);
            midTex1[1] = TriMeshHalfSum(TL[1], TR[1]);
            if (cut == 2)
            {
                tex1A[0] = t[0]; tex1A[1] = midT1; tex1A[2] = t[2];
            }
            else
            {
                tex1A[0] = t[a0]; tex1A[1] = t[a1]; tex1A[2] = midT1;
            }
            tex1B[0] = midT1; tex1B[1] = t[b1]; tex1B[2] = t[b2];
        }
        if (color)
        {
            const unsigned char* c[3];
            for (int index = 0; index < 3; ++index)
                c[index] = TriMeshStreamElement(&sourceDesc->diffuse, corner[index]);
            midColor = (*(const unsigned long*)c[edgeLeft] +
                        *(const unsigned long*)c[edgeRight]) >> 1;
            if (cut == 2)
            {
                colorA[0] = c[0]; colorA[1] = midC; colorA[2] = c[2];
            }
            else
            {
                colorA[0] = c[a0]; colorA[1] = c[a1]; colorA[2] = midC;
            }
            colorB[0] = midC; colorB[1] = c[b1]; colorB[2] = c[b2];
        }

        // The front takes B when that class bit is clear (0x88, 0x108, 0x208), A when it is set.
        const bool frontTakesB = ((classValue >> sideShift) & 1) == 0;
        for (int cornerIndex = 0; cornerIndex < 3; ++cornerIndex)
        {
            if (!frontTakesB)
            {
                TriMeshClipEmit(frontDesc, front, positionA[cornerIndex], normalA[cornerIndex], tex0A[cornerIndex],
                                tex1A[cornerIndex], colorA[cornerIndex], normal, tex0, tex1, color);
                TriMeshClipEmit(backDesc, back, positionB[cornerIndex], normalB[cornerIndex], tex0B[cornerIndex],
                                tex1B[cornerIndex], colorB[cornerIndex], normal, tex0, tex1, color);
            }
            else
            {
                TriMeshClipEmit(frontDesc, front, positionB[cornerIndex], normalB[cornerIndex], tex0B[cornerIndex],
                                tex1B[cornerIndex], colorB[cornerIndex], normal, tex0, tex1, color);
                TriMeshClipEmit(backDesc, back, positionA[cornerIndex], normalA[cornerIndex], tex0A[cornerIndex],
                                tex1A[cornerIndex], colorA[cornerIndex], normal, tex0, tex1, color);
            }
        }
    }
}

