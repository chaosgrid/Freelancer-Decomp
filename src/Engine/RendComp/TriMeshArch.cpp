// The g_TriMesh archetype (CTriMeshArch): reading the mesh from its UTF file (vertex streams,
// corner indices), the COM faces, the face group editing interface (open a group, set its
// material and indices, lock channels), edge angles and the bounding queries. Declared in
// TriMeshArch.h.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// UTF readers.

// Helpers local to this file.
namespace
{
    const Genresult TRI_MESH_READ_FAILED = (Genresult)0x80004005;

    // FUN_06c249d0 (file, name, buffer size, buffer): at most Size - 1 bytes; success needs the read
    // to report exactly that many, and then terminates the string.
    Genresult TriMeshReadString(IFileSystem* file, const char* name, unsigned long size, char* buffer)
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
    Genresult TriMeshReadInt(IFileSystem* file, const char* name, unsigned long* out)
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
    Genresult TriMeshReadFloat(IFileSystem* file, const char* name, float* out)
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
    Genresult TriMeshReadArray(IFileSystem* file, const char* name, unsigned int shift,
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
} // namespace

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
            NameKey query;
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

// Helpers local to this file.
namespace
{
    void TriMeshStreamWrite(RpVertexStream* stream, const unsigned char* src, unsigned long srcStride,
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
} // namespace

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

// Helpers local to this file.
namespace
{
    // The locked-copy slot of a channel (+0x1F0 + 4 * n): 1 -> 0, 8 -> 1, 2 -> 2, 4 -> 3, 0x10 -> 4,
    // 0x100 -> 5, 0x4000 -> 6, 0x8000 -> 7, 0x10000 -> 8, 0x20000 -> 9.
    int TriMeshLockedSlot(unsigned long channel)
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
} // namespace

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

// Helpers local to this file.
namespace
{
    // One pool of the "Geometry" node, inline in retail: Count = Size / ElementSize, a Count *
    // ElementSize buffer, one read of the whole leaf. A non-zero read keeps the buffer (Pool) and
    // reports the count; a zero read deletes it. Returns false when the leaf is missing.
    template<typename ElementType>
    bool TriMeshReadPool(IFileSystem* file, const char* name, unsigned long elementSize,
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
    void TriMeshReadCornerIndices(IFileSystem* file, const char* name, RpVertexSrcDesc* desc,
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
} // namespace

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
                    FdumpAt(FDUMP_WARNING, g_FileTriMeshArchetype, 0x61A, "No Material_name found");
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
