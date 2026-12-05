// The loading half of CMeshArchetype, the deformable mesh read from a part's UTF file: face
// groups, geometry (points, normals, UVs, bone weights), the UV deformation tables, and the
// size and vertex stream queries. Skinning and drawing are in DeformPart.cpp.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformablePartArchetype.cpp.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/BitCast.h"
#include "Port/MsvcrtCompat.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    void ExpandTristrip(const unsigned short* strip, int stripCount, unsigned short* out,
                        int* outCount);

    void RebaseFaceIndices(FaceGroup* group);
    void HoldFileSystem(IFileSystem** slot, IFileSystem* fs);
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot);
    void DropFileSystem(IFileSystem** slot);
} // namespace

// The 0x14-byte mapped node, two of which FUN_065f7760 keeps on its stack (Material_name,
// Tristrip_indices): an open handle, its size, a file mapping and a view of it, and the
// FileSystem they came from, AddRef'd (FUN_065f9150).
struct MappedFileNode
{
    int m_Handle;         // +0x00 IFileSystem +0x7C, -1 none
    unsigned long m_Size; // +0x04 IFileSystem +0x28
    int m_Mapping;        // +0x08 IFileSystem +0x3C (h, 0, PAGE_READONLY, 0, 0, 0), -1 none
    void* m_View;         // +0x0C IFileSystem +0x40 (mapping, FILE_MAP_READ, 0, 0, 0)
    IFileSystem* m_Fs;    // +0x10

    // FUN_065f7d10.
    void Close();

    // FUN_065f8360.
    void Init(IFileSystem* fs);

    // FUN_065f8390.
    int Map(const char* nodeName, unsigned long findHandle);
};

// Helpers local to this file.
namespace
{
    // The open-and-map sequence FUN_065f7760 inlines twice.
    void OpenMappedFileNode(MappedFileNode* node, const char* nodeName)
    {
        FileSystemDesc desc;
        desc.Init(nodeName, g_FileSystemName);
        node->m_Handle = node->m_Fs->OpenByDesc(&desc);
        if (node->m_Handle == -1)
            return;
        node->m_Size = node->m_Fs->GetSize((unsigned long)node->m_Handle, 0);
        node->m_Mapping = node->m_Fs->CreateMapping((unsigned long)node->m_Handle, 0, 2, 0, 0, 0);
        if (node->m_Mapping == -1)
            return;
        node->m_View = (void*)((uintptr_t)((unsigned int)(
            node->m_Fs->MapFileView((unsigned long)node->m_Mapping, 4, 0, 0, 0))));
    }

    const char* const g_FdumpFileDeformablePartArchetype =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\DeformablePartArchetype.cpp";
} // namespace

// Return to the parent UTF node after loading a child.
const char* const g_ParentNode = "..";

// FUN_065f7760 (thiscall on the mesh: Fs).
bool CMeshArchetype::LoadFaceGroups(IFileSystem* fs)
{
    if (fs->OpenNode("Face_groups") == 0)
        return false;

    int count = 0;
    FileSystemDesc countDesc;
    countDesc.Init("Count", g_FileSystemName);
    const int countHandle = fs->OpenByDesc(&countDesc);
    if (countHandle != -1)
    {
        int value = 0;
        unsigned long got = 0;
        if (fs->Read((unsigned long)countHandle, &value, 4, &got, 0) != 0 && got == 4)
            count = value;
        fs->CloseFile((unsigned long)countHandle);
    }
    int* block = (int*)new unsigned char[(size_t)count * sizeof(FaceGroup) + 4];
    *block = count;
    FaceGroup* groups = reinterpret_cast<FaceGroup*>((block + 1));
    int groupIndex = 0;
    while (groupIndex < count)
    {
        groups[groupIndex].Construct();
        groupIndex += 1;
    }
    m_FaceGroups = groups;

    WIN32_FIND_DATAA findData;
    const int finder = FsFindFirst(fs, "Group*", &findData);
    if (finder != -1)
    {
        for (;;)
        {
            FaceGroup* group = &m_FaceGroups[m_FaceGroupCount];
            IFileSystem* child = nullptr;
            DropFileSystem(&child);
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, g_FileSystemName);
            childDesc.m_FindHandle = (unsigned long)finder;
            if (fs->CreateInstance(reinterpret_cast<Aggdesc*>(&childDesc),
                                   (void**)(&child)) < 0)
            {
                char message[0x2000];
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformablePartArchetype,
                      0x37, FormatFdumpText(message, "couldnt open dfm face group"));
                DropFileSystem(&child);
            }
            else
            {
                MappedFileNode materialNode;
                HoldFileSystem(&materialNode.m_Fs, child);
                materialNode.m_Handle = -1;
                materialNode.m_Size = 0;
                materialNode.m_View = nullptr;
                OpenMappedFileNode(&materialNode, "Material_name");
                const char* materialName = (const char*)materialNode.m_View;
                if (materialName == nullptr)
                {
                    materialNode.Close();
                    DropFileSystem(&materialNode.m_Fs);
                    DropFileSystem(&child);
                }
                else
                {
                    group->m_MaterialCRC = DACOM_CRC::GetCRC32(materialName);
                    NameKey query;
                    query.name = materialName;
                    query.crc = DACOM_CRC::GetCRC32(materialName);
                    if (g_MaterialLibrary
                            ->FindMaterialByCRC(&query, &group->m_Material) < 0)
                    {
                        char message[0x2000];
                        // Retail passes the literal "???" (066027E0) and an empty string
                        // (066031AC); the port logs the material name and the face group's node
                        // name (the mesh keeps only the CRC of its own name).
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              g_FdumpFileDeformablePartArchetype, 0x45,
                              FormatFdumpText(message, "couldnt find material %s for %s",
                                                  materialName, findData.cFileName));
                        materialNode.Close();
                        DropFileSystem(&materialNode.m_Fs);
                        DropFileSystem(&child);
                    }
                    else
                    {
                        MappedFileNode indexNode;
                        HoldFileSystem(&indexNode.m_Fs, child);
                        indexNode.m_Handle = -1;
                        indexNode.m_Size = 0;
                        indexNode.m_View = nullptr;
                        OpenMappedFileNode(&indexNode, "Tristrip_indices");
                        if (indexNode.m_Size != 0)
                        {
                            const int stripCount = (int)(indexNode.m_Size >> 1);
                            group->m_Indices = (unsigned short*)new unsigned char[(size_t)(stripCount * 6 - 12)];
                            ExpandTristrip((const unsigned short*)indexNode.m_View,
                                           stripCount, group->m_Indices,
                                           (int*)(&group->m_IndexCount));
                        }
                        else
                        {
                            FileSystemDesc faceDesc;
                            faceDesc.Init("Face_indices", g_FileSystemName);
                            const int faceHandle = child->OpenByDesc(&faceDesc);
                            if (faceHandle != -1)
                            {
                                const unsigned long faceBytes =
                                    child->GetSize((unsigned long)faceHandle, 0);
                                const unsigned long faceCount = faceBytes >> 1;
                                unsigned short* buffer = (unsigned short*)new unsigned char[(size_t)faceCount * 2];
                                unsigned long got = 0;
                                if (child->Read((unsigned long)faceHandle, buffer,
                                                faceBytes, &got, 0) != 0)
                                {
                                    group->m_IndexCount = faceCount;
                                    group->m_Indices = buffer;
                                }
                                else
                                {
                                    delete[] (unsigned char*)buffer;
                                }
                                child->CloseFile((unsigned long)faceHandle);
                            }
                        }
                        group->m_Kind = D3DPT_TRIANGLELIST;
                        RebaseFaceIndices(group);
                        indexNode.Close();
                        materialNode.Close();
                        DropFileSystem(&child);
                    }
                }
            }

            m_FaceGroupCount += 1;
            if (m_FaceGroupCount >= count)
                break;
            if (FsFindNext(fs, finder, &findData) == 0)
                break;
        }
        FsFindClose(fs, finder);
    }
    fs->OpenNode(g_ParentNode);
    return true;
}

// FUN_065f7c70. No tests.
void FaceGroup::Construct()
{
    m_Kind = D3DPT_TRIANGLELIST;
    m_MaterialCRC = 0;
    m_Material = nullptr;
    m_UVBinding = nullptr;
    m_IndexMin = 0;
    m_IndexMax = 0;
    m_Indices = nullptr;
    m_IndexCount = 0;
    m_UVBoneIndex = 0xFFFFFFFF;
}

// FUN_065f7d10 / FUN_065f7ca0, the node's dtor (7ca0 repeats the final release, a no-op after
// the first).
void MappedFileNode::Close()
{
    if (m_Handle != -1)
    {
        if (m_Mapping != -1)
        {
            if (m_View != nullptr)
            {
                m_Fs->UnmapFileView((unsigned long)((uintptr_t)m_View));
                m_View = nullptr;
            }
            m_Fs->CloseFile((unsigned long)m_Mapping);
        }
        m_Fs->CloseFile((unsigned long)m_Handle);
        m_Handle = -1;
    }
    DropFileSystem(&m_Fs);
}

// Helpers local to this file.
namespace
{
    // FUN_065f7d70: tristrip -> triangle list. Count - 2 is tested unsigned, so only 0 skips and a
    // Count below 2 wraps, as in retail; no pointer tests.
    void ExpandTristrip(const unsigned short* strip, int stripCount, unsigned short* out,
                        int* outCount)
    {
        *outCount = 0;
        const unsigned int limit = (unsigned int)(stripCount - 2);
        if (limit == 0)
            return;
        unsigned int walk = 0;
        const unsigned short* cursor = strip + 2;
        do
        {
            const unsigned short a = cursor[-2];
            const unsigned short b = cursor[-1];
            const unsigned short c = cursor[0];
            if (a != b && b != c && c != a)
            {
                out[*outCount] = a;
                if ((walk & 1) == 0)
                {
                    out[*outCount + 1] = b;
                    out[*outCount + 2] = c;
                }
                else
                {
                    out[*outCount + 1] = c;
                    out[*outCount + 2] = b;
                }
                *outCount += 3;
            }
            walk += 1;
            cursor += 1;
        } while (walk < (unsigned int)(stripCount - 2));
    }

    // FUN_065f7e00: index min/max, then rebase to the min.
    void RebaseFaceIndices(FaceGroup* group)
    {
        unsigned short* indices = group->m_Indices;
        const unsigned long count = group->m_IndexCount;
        const unsigned short last = indices[count - 1];
        const unsigned short first = indices[0];
        group->m_IndexMin = (first < last) ? first : last;
        group->m_IndexMax = (first >= last) ? first : last;
        for (unsigned long index = 0; index < count; ++index)
        {
            const unsigned long value = indices[index];
            if (value < group->m_IndexMin)
                group->m_IndexMin = value;
            else if (value > group->m_IndexMax)
                group->m_IndexMax = value;
        }
        const unsigned short base = (unsigned short)group->m_IndexMin;
        for (unsigned long index = 0; index < count; ++index)
            indices[index] = (unsigned short)(indices[index] - base);
    }
} // namespace

// FUN_065f7e80 (thiscall on the mesh: Fs).
bool CMeshArchetype::LoadGeometry(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    FileSystemDesc desc;
    desc.Init("Point_indices", g_FileSystemName);
    const int indexHandle = fs->OpenByDesc(&desc);
    if (indexHandle != -1)
    {
        const unsigned long indexBytes = fs->GetSize((unsigned long)indexHandle, 0);
        const unsigned long indexCount = indexBytes >> 2;
        unsigned char* indices = new unsigned char[(size_t)indexCount * 4];
        unsigned long got = 0;
        if (fs->Read((unsigned long)indexHandle, indices, indexBytes, &got, 0) != 0)
        {
            m_PointIndexCount = (int)indexCount;
            m_PointIndices = (unsigned long*)indices;
        }
        else
        {
            delete[] indices;
        }
        fs->CloseFile((unsigned long)indexHandle);
    }

    MappedFileNode pointNode;
    HoldFileSystem(&pointNode.m_Fs, fs);
    pointNode.m_Handle = -1;
    pointNode.m_Size = 0;
    pointNode.m_View = nullptr;
    OpenMappedFileNode(&pointNode, "Points");
    const unsigned long* pointView = (const unsigned long*)pointNode.m_View;

    MappedFileNode normalNode;
    HoldFileSystem(&normalNode.m_Fs, fs);
    normalNode.m_Handle = -1;
    normalNode.m_Size = 0;
    normalNode.m_View = nullptr;
    OpenMappedFileNode(&normalNode, "Vertex_normals");
    const unsigned long* normalView = (const unsigned long*)normalNode.m_View;

    const unsigned int vertexCount = (unsigned int)(pointNode.m_Size / 12);
    this->m_VertexCount = (int)vertexCount;
    unsigned long* vertices =
        (unsigned long*)new unsigned char[(size_t)vertexCount * 0x18];
    this->m_Vertices = vertices;
    for (unsigned int index = 0; index < (unsigned int)this->m_VertexCount; ++index)
    {
        unsigned long* out = vertices + index * 6;
        out[0] = pointView[index * 3 + 0];
        out[1] = pointView[index * 3 + 1];
        out[2] = pointView[index * 3 + 2];
        out[3] = normalView[index * 3 + 0];
        out[4] = normalView[index * 3 + 1];
        out[5] = normalView[index * 3 + 2];
    }
    normalNode.Close();
    DropFileSystem(&normalNode.m_Fs);
    pointNode.Close();
    DropFileSystem(&pointNode.m_Fs);

    desc.Init("UV0_indices", g_FileSystemName);
    const int uvIndexHandle = fs->OpenByDesc(&desc);
    if (uvIndexHandle != -1)
    {
        const unsigned long uvIndexBytes =
            fs->GetSize((unsigned long)uvIndexHandle, 0);
        unsigned char* uvIndices = new unsigned char[(size_t)((uvIndexBytes >> 2) << 2)];
        unsigned long got = 0;
        if (fs->Read((unsigned long)uvIndexHandle, uvIndices, uvIndexBytes, &got,
                     0) != 0)
            this->m_UVIndices = (unsigned long*)uvIndices;
        else
            delete[] uvIndices;
        fs->CloseFile((unsigned long)uvIndexHandle);
    }

    desc.Init("UV0", g_FileSystemName);
    const int uvHandle = fs->OpenByDesc(&desc);
    if (uvHandle != -1)
    {
        const unsigned long uvBytes = fs->GetSize((unsigned long)uvHandle, 0);
        const unsigned long uvCount = uvBytes >> 3;
        unsigned char* uvData = new unsigned char[(size_t)uvCount * 8];
        unsigned long got = 0;
        if (fs->Read((unsigned long)uvHandle, uvData, uvBytes, &got, 0) != 0)
        {
            this->m_UVCount = (int)uvCount;
            this->m_UVData = uvData;
        }
        else
        {
            delete[] uvData;
        }
        fs->CloseFile((unsigned long)uvHandle);
    }

    MappedFileNode countNode;
    countNode.Init(fs);
    countNode.Map("Point_bone_count", 0xFFFFFFFF);
    const unsigned long* boneCounts = (const unsigned long*)countNode.m_View;

    MappedFileNode idNode;
    idNode.Init(fs);
    idNode.Map("Bone_id_chain", 0xFFFFFFFF);
    const unsigned long* boneIDs = (const unsigned long*)idNode.m_View;

    MappedFileNode weightNode;
    weightNode.Init(fs);
    weightNode.Map("Bone_weight_chain", 0xFFFFFFFF);
    const unsigned long* weights = (const unsigned long*)weightNode.m_View;

    const unsigned int pairCount = (unsigned int)(idNode.m_Size >> 2);
    m_SkinPairs = new SkinPair[pairCount];
    for (unsigned int index = 0; index < pairCount; ++index)
    {
        m_SkinPairs[index].boneID = (int)boneIDs[index];
        BitCopy(m_SkinPairs[index].weight, weights[index]);
    }

    SkinPair* cursor = m_SkinPairs;
    m_SkinTable = new SkinVertex[(unsigned int)this->m_VertexCount];
    for (unsigned int index = 0; index < (unsigned int)this->m_VertexCount; ++index)
    {
        const unsigned long influence = boneCounts[index];
        m_SkinTable[index].boneCount = (int)influence;
        m_SkinTable[index].pairs = cursor;
        cursor += influence;
    }

    weightNode.Close();
    idNode.Close();
    countNode.Close();
    fs->OpenNode(g_ParentNode);
    return true;
}

// FUN_065f8360. Mapping is not touched (every reader tests Handle first).
void MappedFileNode::Init(IFileSystem* fs)
{
    HoldFileSystem(&this->m_Fs, fs);
    m_Handle = -1;
    m_Size = 0;
    m_View = nullptr;
}

// FUN_065f8390 (name, find handle).
int MappedFileNode::Map(const char* nodeName, unsigned long findHandle)
{
    FileSystemDesc desc;
    desc.Init(nodeName, g_FileSystemName);
    desc.m_FindHandle = findHandle;
    m_Handle = m_Fs->OpenByDesc(&desc);
    if (m_Handle == -1)
        return -8;
    m_Size = m_Fs->GetSize((unsigned long)m_Handle, 0);
    m_Mapping = m_Fs->CreateMapping((unsigned long)m_Handle, 0, 2, 0, 0, 0);
    if (m_Mapping == -1)
        return -6;
    m_View = (void*)((uintptr_t)((unsigned int)(
        m_Fs->MapFileView((unsigned long)m_Mapping, 4, 0, 0, 0))));
    if (m_View != nullptr)
        return 0;
    return -1;
}

// FUN_065f8480 (thiscall on the mesh: Fs).
bool CMeshArchetype::LoadUVDeformTables(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    MappedFileNode boneIDNode;
    HoldFileSystem(&boneIDNode.m_Fs, fs);
    boneIDNode.m_Size = 0;
    boneIDNode.m_View = nullptr;
    OpenMappedFileNode(&boneIDNode, "UV_bone_id");

    MappedFileNode vertexCountNode;
    HoldFileSystem(&vertexCountNode.m_Fs, fs);
    vertexCountNode.m_Handle = -1;
    vertexCountNode.m_Size = 0;
    vertexCountNode.m_View = nullptr;
    OpenMappedFileNode(&vertexCountNode, "UV_vertex_count");

    MappedFileNode planeNode;
    HoldFileSystem(&planeNode.m_Fs, fs);
    planeNode.m_Handle = -1;
    planeNode.m_Size = 0;
    planeNode.m_View = nullptr;
    OpenMappedFileNode(&planeNode, "UV_plane_distance");

    MappedFileNode xToUNode;
    HoldFileSystem(&xToUNode.m_Fs, fs);
    xToUNode.m_Handle = -1;
    xToUNode.m_Size = 0;
    xToUNode.m_View = nullptr;
    OpenMappedFileNode(&xToUNode, "Bone_X_to_U_scale");

    MappedFileNode yToVNode;
    HoldFileSystem(&yToVNode.m_Fs, fs);
    yToVNode.m_Handle = -1;
    yToVNode.m_Size = 0;
    yToVNode.m_View = nullptr;
    yToVNode.Map("Bone_Y_to_V_scale", 0xFFFFFFFF);

    MappedFileNode minDuNode;
    HoldFileSystem(&minDuNode.m_Fs, fs);
    minDuNode.m_Handle = -1;
    minDuNode.m_Size = 0;
    minDuNode.m_View = nullptr;
    minDuNode.Map("Min_du", 0xFFFFFFFF);

    MappedFileNode maxDuNode;
    HoldFileSystem(&maxDuNode.m_Fs, fs);
    maxDuNode.m_Handle = -1;
    maxDuNode.m_Size = 0;
    maxDuNode.m_View = nullptr;
    maxDuNode.Map("Max_du", 0xFFFFFFFF);

    MappedFileNode minDvNode;
    HoldFileSystem(&minDvNode.m_Fs, fs);
    minDvNode.m_Handle = -1;
    minDvNode.m_Size = 0;
    minDvNode.m_View = nullptr;
    minDvNode.Map("Min_dv", 0xFFFFFFFF);

    MappedFileNode maxDvNode;
    maxDvNode.Init(fs);
    maxDvNode.Map("Max_dv", 0xFFFFFFFF);

    const unsigned long* const columns[9] = {
        (const unsigned long*)boneIDNode.m_View,
        (const unsigned long*)vertexCountNode.m_View,
        (const unsigned long*)planeNode.m_View,
        (const unsigned long*)xToUNode.m_View,
        (const unsigned long*)yToVNode.m_View,
        (const unsigned long*)minDuNode.m_View,
        (const unsigned long*)maxDuNode.m_View,
        (const unsigned long*)minDvNode.m_View,
        (const unsigned long*)maxDvNode.m_View,
    };
    m_UVDeformCount = (int)(boneIDNode.m_Size >> 2);
    if (m_UVDeformCount != 0)
    {
        m_UVDeform = new UVDeformRecord[(unsigned int)m_UVDeformCount];
        for (unsigned int index = 0; index < (unsigned int)m_UVDeformCount; ++index)
        {
            UVDeformRecord& record = m_UVDeform[index];
            record.boneID = (int)columns[0][index];
            record.vertexCount = (int)columns[1][index];
            BitCopy(record.planeDistance, columns[2][index]);
            BitCopy(record.boneXToU, columns[3][index]);
            BitCopy(record.boneYToV, columns[4][index]);
            BitCopy(record.minDu, columns[5][index]);
            BitCopy(record.maxDu, columns[6][index]);
            BitCopy(record.minDv, columns[7][index]);
            BitCopy(record.maxDv, columns[8][index]);
        }
    }

    maxDvNode.Close();
    minDvNode.Close();
    maxDuNode.Close();
    minDuNode.Close();
    yToVNode.Close();
    xToUNode.Close();
    planeNode.Close();
    vertexCountNode.Close();
    boneIDNode.Close();
    fs->OpenNode(g_ParentNode);
    return true;
}

// FUN_065f89e0 tail: a counted array of Holder+8 (the bound bone count) vertex lists.
void CMeshArchetype::BuildBoneVertexLists(FLODHolder* holder, IFileSystem* fs)
{
    const int boneCount = holder->m_BindCursor;
    const unsigned char allocatorByte = (unsigned char)((uintptr_t)fs);
    unsigned char* block = new unsigned char[(size_t)boneCount * sizeof(BoneVertexList) + sizeof(int)];
    *(int*)block = boneCount;
    BoneVertexList* lists = reinterpret_cast<BoneVertexList*>((block + sizeof(int)));
    int listIndex = 0;
    while (listIndex < boneCount)
    {
        lists[listIndex].m_Allocator = allocatorByte;
        lists[listIndex].m_Start = nullptr;
        lists[listIndex].m_Finish = nullptr;
        lists[listIndex].m_CapacityEnd = nullptr;
        listIndex += 1;
    }
    m_BoneVerts = lists;

    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        const SkinVertex* skin = &m_SkinTable[vertex];
        int index = 0;
        while (index < skin->boneCount)
        {
            lists[skin->pairs[index].boneID].PushBack((unsigned short)vertex);
            index += 1;
        }
        vertex += 1;
    }
}

// Constants local to this file.
namespace
{
    const unsigned long PARSE_TAG_UTF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
} // namespace

// FUN_065f89e0 (thiscall on the mesh: Holder, Fs).
bool CMeshArchetype::LoadTables(FLODHolder* holder, IFileSystem* fs)
{
    if (!LoadFaceGroups(fs))
        return false;
    if (!LoadGeometry(fs))
        return false;
    if (!LoadUVDeformTables(fs))
        return false;
    BindUVBoneIDsToFaceGroups(this);
    BuildVertexRemap(this);
    BuildBoneVertexLists(holder, fs);

    m_FaceFlagCount = m_VertexCount;
    m_FaceFlags = new unsigned char[(size_t)m_FaceFlagCount];
    std::memset(m_FaceFlags, 0, (size_t)m_FaceFlagCount);
    m_ParseTag = PARSE_TAG_UTF;
    return true;
}

// FUN_065f8b00, on the calloc(1, 0x84) block of FUN_065f26f0.
CMeshArchetype::CMeshArchetype(const char* name)
    : CDeformMesh(name)
{
    m_ParseTag = 0;
    m_PointIndexCount = 0;
    m_PointIndices = nullptr;
    m_FaceGroupCount = 0;
    m_FaceGroups = nullptr;
    m_ExtraVertexCount = 0;
    m_VertexCount = 0;
    m_Vertices = nullptr;
    m_SkinPairs = nullptr;
    m_SkinTable = nullptr;
    m_BoneVerts = nullptr;
    m_FaceFlags = nullptr;
    m_FaceFlagCount = 0;
    m_SkinnedVertexCount = 0;
    m_SkinnedBoneCount = 0;
    m_EyeUVTransformCount = 0;
    m_UVCount = 0;
    m_UVData = nullptr;
    m_UVIndices = nullptr;
    m_UVDeformCount = 0;
    m_UVDeform = nullptr;
    m_RemapStart = nullptr;
    m_RemapFinish = nullptr;
    m_RemapCapacity = nullptr;
    m_Skinned = 0;
    m_SphereReady = 0;
    m_SphereCenter = {0.0f, 0.0f, 0.0f};
    m_SphereRadius = 0.0f;
    m_RemapAllocator = (unsigned char)((uintptr_t)name);
}

// PTR_LAB_0660135c slot 0 (LAB_065f8b40) and slot 1 (LAB_065f8b60).
// PTR_LAB_0660135c slot 0 LAB_065f8b40. Retail does not test the mesh or the group array for
// null.
int CMeshArchetype::GetIndexCount()
{
    int total = 0;
    for (int index = 0; index < m_FaceGroupCount; ++index)
        total += (int)(m_FaceGroups[index].m_IndexCount);
    return total;
}

// PTR_LAB_0660135c slot 1 LAB_065f8b60: [this+0x20] + [this+0x10] (see Field_0x20). Retail
// does not test the mesh for null.
int CMeshArchetype::GetVertexCapacity()
{
    return (int)m_ExtraVertexCount + m_PointIndexCount;
}

// FUN_065f8b90 (via FUN_065f8b70, vtable slot 6). The stream buffers are deleted unconditionally.
CMeshArchetype::~CMeshArchetype()
{
    if (m_FaceGroups != nullptr)
    {
        int* header = (int*)m_FaceGroups - 1;
        int count = *header;
        int index = count - 1;
        while (index >= 0)
        {
            FaceGroup* group = &m_FaceGroups[index];
            delete[] (unsigned char*)group->m_Indices;
            ReleaseFaceGroupMaterialSlot(&group->m_Material);
            index -= 1;
        }
        delete[] (unsigned char*)header;
        m_FaceGroups = nullptr;
        m_FaceGroupCount = 0;
    }

    delete[] (unsigned char*)m_PointIndices;
    delete[] (unsigned char*)m_Vertices;
    delete[] m_SkinPairs;
    delete[] m_SkinTable;
    delete[] (unsigned char*)m_UVIndices;
    delete[] (unsigned char*)m_UVData;
    delete[] m_UVDeform;

    if (m_BoneVerts != nullptr)
    {
        int* header = (int*)m_BoneVerts - 1;
        int count = *header;
        int index = count - 1;
        while (index >= 0)
        {
            m_BoneVerts[index].Destroy();
            index -= 1;
        }
        delete[] (unsigned char*)header;
        m_BoneVerts = nullptr;
    }

    VertexRemapList* remapCursor = m_RemapStart;
    VertexRemapList* remapEnd = m_RemapFinish;
    while (remapCursor != remapEnd)
    {
        remapCursor->Destroy();
        remapCursor += 1;
    }
    delete[] m_RemapStart;
    m_RemapStart = nullptr;
    m_RemapFinish = nullptr;
    m_RemapCapacity = nullptr;

    delete[] m_FaceFlags;
    m_FaceFlags = nullptr;
    m_PointIndices = nullptr;
    m_Vertices = nullptr;
    m_SkinPairs = nullptr;
    m_SkinTable = nullptr;
    m_UVIndices = nullptr;
    m_UVData = nullptr;
    m_UVDeform = nullptr;
}

// LAB_065f8ca0.
int CDeformMesh::GetIndexCount()
{
    return 0;
}

// LAB_065f8ca0 (the same body in slot 1).
int CDeformMesh::GetVertexCapacity()
{
    return 0;
}

// LAB_065f8cb0.
unsigned char CDeformMesh::FillIndexBuffer(DeformIBDesc* /*Ib*/)
{
    return 0;
}

// LAB_065f8cc0: three arguments (RET 0xC), as FUN_065f69d0 pushes them.
unsigned char CDeformMesh::Skin(FLODHolder* /*Holder*/, DeformVBDesc* /*Vb*/,
                                unsigned char /*bForce*/)
{
    return 0;
}

// LAB_065f8cd0.
unsigned char CDeformMesh::GetBoundSphere(float* /*OutRadius*/, Vector* /*OutCenter*/)
{
    return 0;
}

// FUN_065f8ce0: no fields to free.
CDeformMesh::~CDeformMesh()
{
}

// Slot 4 (LAB_065f8d00).
// LAB_065f8d00, the DFM mesh's slot 4.
unsigned char CMeshArchetype::GetBoundSphere(float* outRadius, Vector* outCenter)
{
    if (m_SphereReady == 0)
    {
        const unsigned int count = (unsigned int)m_VertexCount;
        const float* const points = (const float*)m_Vertices;
        m_SphereCenter.z = 0.0f;
        m_SphereCenter.y = 0.0f;
        m_SphereCenter.x = 0.0f;
        m_SphereRadius = 0.0f;
        const unsigned char nonEmpty = (count != 0) ? 1 : 0;
        if (nonEmpty != 0)
        {
            unsigned int minX = 0;
            unsigned int maxX = 0;
            unsigned int minY = 0;
            unsigned int maxY = 0;
            unsigned int minZ = 0;
            unsigned int maxZ = 0;
            unsigned int index = 1;
            while (index < count)
            {
                const float* const p = points + index * 3;
                if ((double)p[0] < points[minX * 3])
                    minX = index;
                else if ((double)p[0] > points[maxX * 3])
                    maxX = index;
                if ((double)p[1] < points[minY * 3 + 1])
                    minY = index;
                else if ((double)p[1] > points[maxY * 3 + 1])
                    maxY = index;
                if ((double)p[2] < points[minZ * 3 + 2])
                    minZ = index;
                else if ((double)p[2] > points[maxZ * 3 + 2])
                    maxZ = index;
                index += 1;
            }
            const float dx = points[maxX * 3] - points[minX * 3];
            const float dy = points[maxY * 3 + 1] - points[minY * 3 + 1];
            const float dz = points[maxZ * 3 + 2] - points[minZ * 3 + 2];
            float sum[3];
            sum[0] = points[minX * 3] + points[maxX * 3];
            sum[1] = points[maxY * 3 + 1] + points[minY * 3 + 1];
            sum[2] = points[maxZ * 3 + 2] + points[minZ * 3 + 2];
            float center[3];
            ScaleVec3(center, sum, 0.5f);
            m_SphereCenter = {center[0], center[1], center[2]};
            float extent = (dx > dy) ? dx : dy;
            if (!(extent > dz))
                extent = dz;
            const double radius = (double)extent * 0.5;
            m_SphereRadius = (float)radius;
            float radiusSq = (float)(radius * radius);

            index = 0;
            while (index < count)
            {
                const float* const p = points + index * 3;
                float d[3];
                SubVec3(d, p, &m_SphereCenter.x);
                const double distSq = ((double)d[1] * d[1] + (double)d[2] * d[2]) +
                                      (double)d[0] * d[0];
                if (distSq > (double)radiusSq)
                {
                    const double dist = std::sqrt(distSq);
                    const float distF = (float)dist;
                    const double newRadius =
                        (dist + (double)m_SphereRadius) * 0.5;
                    m_SphereRadius = (float)newRadius;
                    radiusSq = (float)(newRadius * newRadius);
                    const float shift = (float)((double)distF - newRadius);
                    float toward[3];
                    ScaleVec3(toward, p, shift);
                    float kept[3];
                    ScaleVec3(kept, &m_SphereCenter.x, m_SphereRadius);
                    float blend[3];
                    WriteVec3(blend, toward[0] + kept[0], toward[1] + kept[1], toward[2] + kept[2]);
                    const double inv = 1.0 / (double)distF;
                    float newCenter[3];
                    WriteVec3(newCenter, (float)((double)blend[0] * inv),
                              (float)((double)blend[1] * inv),
                              (float)((double)blend[2] * inv));
                    m_SphereCenter = {newCenter[0], newCenter[1], newCenter[2]};
                }
                index += 1;
            }

            // Retail's passes above step through the 0x18-byte position+normal records with a
            // 0xC stride (first pass 065f8e2f, 065f8e32; second pass 065f9072, looping back to
            // 065f8f60), so they read the first half of the records with their normals as
            // points. The sphere stays as retail computes it; the
            // port then enlarges the radius, centre unchanged, until every position lies inside,
            // so that nothing retail draws is culled by it. A sphere that already holds every
            // position is not touched.
            double farthestSq = 0.0;
            for (unsigned int record = 0; record < count; ++record)
            {
                const float* const position = points + record * 6;
                const double ex = (double)position[0] - m_SphereCenter.x;
                const double ey = (double)position[1] - m_SphereCenter.y;
                const double ez = (double)position[2] - m_SphereCenter.z;
                const double distSq = (ex * ex + ey * ey) + ez * ez;
                if (distSq > farthestSq)
                    farthestSq = distSq;
            }
            if (farthestSq > (double)m_SphereRadius * (double)m_SphereRadius)
            {
                const double farthest = std::sqrt(farthestSq);
                float needed = (float)farthest;
                if ((double)needed < farthest)
                    needed = std::nextafter(needed, FLT_MAX);
                m_SphereRadius = needed;
            }
        }
        m_SphereReady = nonEmpty;
    }
    *outCenter = m_SphereCenter;
    *outRadius = m_SphereRadius;
    return 1;
}

// FUN_065f90c0. No tests.
void CMeshArchetype::FillStreamDesc(RpVertexSrcDesc* out)
{
    std::memset(out, 0, sizeof(RpVertexSrcDesc));
    out->srcFvf = m_ParseTag;
    out->flags = RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED;
    out->srcCount = m_PointIndexCount;
    out->position.base = (const unsigned char*)m_Vertices;
    out->position.byteSize = 0xC;
    out->position.stride = 0x18;
    out->position.indexArray = m_PointIndices;
    out->position.count = m_VertexCount;
    out->normal.base = (unsigned char*)m_Vertices + 0xC;
    out->normal.byteSize = 0xC;
    out->normal.stride = 0x18;
    out->normal.indexArray = m_PointIndices;
    out->normal.count = m_VertexCount;
    if (m_UVData == nullptr)
        return;

    out->tex[0].base = (const unsigned char*)m_UVData;
    out->tex[0].byteSize = 8;
    out->tex[0].stride = 8;
    out->tex[0].indexArray = m_UVIndices;
    out->tex[0].count = m_UVCount;
}

// Helpers local to this file.
namespace
{
    // FUN_065f9150.
    void HoldFileSystem(IFileSystem** slot, IFileSystem* fs)
    {
        *slot = fs;
        if (fs != nullptr)
            fs->AddRef();
    }

    // FUN_065f9170. Retail does not test the slot pointer itself for null.
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot)
    {
        if (*materialSlot == nullptr)
            return;
        IMaterial* material = *materialSlot;
        material->Release();
        *materialSlot = nullptr;
    }

    // FUN_065f9170.
    void DropFileSystem(IFileSystem** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Release();
            *slot = nullptr;
        }
    }
} // namespace

// FUN_065f9430. Retail does not test the list pointer for null.
void BoneVertexList::Destroy()
{
    delete[] (unsigned char*)m_Start;
    m_Start = nullptr;
    m_Finish = nullptr;
    m_CapacityEnd = nullptr;
}

// FUN_065f96b0 as FUN_065f89e0 calls it: one ushort inserted at the vector's finish.
void BoneVertexList::PushBack(unsigned short vertexIndex)
{
    int used = 0;
    int cap = 0;
    if (m_Start != nullptr && m_Finish != nullptr)
        used = (int)(m_Finish - m_Start);
    if (m_Start != nullptr && m_CapacityEnd != nullptr)
        cap = (int)(m_CapacityEnd - m_Start);
    if (used >= cap)
    {
        int newCap = (cap <= 0) ? 4 : cap * 2;
        unsigned short* newBuf = (unsigned short*)new (std::nothrow) unsigned char[(size_t)newCap * sizeof(unsigned short)];
        if (newBuf == nullptr)
            return;
        if (m_Start != nullptr && used > 0)
            std::memcpy(newBuf, m_Start, (size_t)used * sizeof(unsigned short));
        if (m_Start != nullptr)
            delete[] (unsigned char*)m_Start;
        m_Start = newBuf;
        m_Finish = newBuf + used;
        m_CapacityEnd = newBuf + newCap;
    }
    if (m_Finish == nullptr)
        return;
    *m_Finish = vertexIndex;
    m_Finish += 1;
}

// FUN_065f9ba0 with flags 0 (bit 0 would also delete the list). Retail does not test the list
// pointer for null.
void VertexRemapList::Destroy()
{
    delete[] (unsigned char*)m_Start;
    m_Start = nullptr;
    m_Finish = nullptr;
    m_CapacityEnd = nullptr;
}
