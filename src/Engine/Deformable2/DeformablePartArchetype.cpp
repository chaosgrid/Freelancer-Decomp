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
    int Handle;         // +0x00 IFileSystem +0x7C, -1 none
    unsigned long Size; // +0x04 IFileSystem +0x28
    int Mapping;        // +0x08 IFileSystem +0x3C (h, 0, PAGE_READONLY, 0, 0, 0), -1 none
    void* View;         // +0x0C IFileSystem +0x40 (mapping, FILE_MAP_READ, 0, 0, 0)
    IFileSystem* Fs;

    // FUN_065f7d10.
    void Close();

    void Init(IFileSystem* fs);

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
        node->Handle = node->Fs->OpenByDesc(&desc);
        if (node->Handle == -1)
            return;
        node->Size = node->Fs->GetSize((unsigned long)node->Handle, 0);
        node->Mapping = node->Fs->CreateMapping((unsigned long)node->Handle, 0, 2, 0, 0, 0);
        if (node->Mapping == -1)
            return;
        node->View = (void*)((uintptr_t)((unsigned int)(
            node->Fs->MapFileView((unsigned long)node->Mapping, 4, 0, 0, 0))));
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
            childDesc.FindHandle = (unsigned long)finder;
            if (fs->CreateInstance(&childDesc,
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
                HoldFileSystem(&materialNode.Fs, child);
                materialNode.Handle = -1;
                materialNode.Size = 0;
                materialNode.View = nullptr;
                OpenMappedFileNode(&materialNode, "Material_name");
                const char* materialName = (const char*)materialNode.View;
                if (materialName == nullptr)
                {
                    materialNode.Close();
                    DropFileSystem(&materialNode.Fs);
                    DropFileSystem(&child);
                }
                else
                {
                    group->MaterialCRC = DACOM_CRC::GetCRC32(materialName);
                    NameKey query;
                    query.Name = materialName;
                    query.CRC = DACOM_CRC::GetCRC32(materialName);
                    if (g_MaterialLibrary
                            ->FindMaterialByCRC(&query, &group->Material) < 0)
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
                        DropFileSystem(&materialNode.Fs);
                        DropFileSystem(&child);
                    }
                    else
                    {
                        MappedFileNode indexNode;
                        HoldFileSystem(&indexNode.Fs, child);
                        indexNode.Handle = -1;
                        indexNode.Size = 0;
                        indexNode.View = nullptr;
                        OpenMappedFileNode(&indexNode, "Tristrip_indices");
                        if (indexNode.Size != 0)
                        {
                            const int stripCount = (int)(indexNode.Size >> 1);
                            group->Indices = (unsigned short*)new unsigned char[(size_t)(stripCount * 6 - 12)];
                            ExpandTristrip((const unsigned short*)indexNode.View,
                                           stripCount, group->Indices,
                                           (int*)(&group->IndexCount));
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
                                    group->IndexCount = faceCount;
                                    group->Indices = buffer;
                                }
                                else
                                {
                                    delete[] (unsigned char*)buffer;
                                }
                                child->CloseFile((unsigned long)faceHandle);
                            }
                        }
                        group->Kind = D3DPT_TRIANGLELIST;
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

// No tests.
// Retail: 0x065f7c70
void FaceGroup::Construct()
{
    Kind = D3DPT_TRIANGLELIST;
    MaterialCRC = 0;
    Material = nullptr;
    UVBinding = nullptr;
    IndexMin = 0;
    IndexMax = 0;
    Indices = nullptr;
    IndexCount = 0;
    UVBoneIndex = 0xFFFFFFFF;
}

// FUN_065f7d10 / FUN_065f7ca0, the node's dtor (7ca0 repeats the final release, a no-op after
// the first).
void MappedFileNode::Close()
{
    if (Handle != -1)
    {
        if (Mapping != -1)
        {
            if (View != nullptr)
            {
                Fs->UnmapFileView((unsigned long)((uintptr_t)View));
                View = nullptr;
            }
            Fs->CloseFile((unsigned long)Mapping);
        }
        Fs->CloseFile((unsigned long)Handle);
        Handle = -1;
    }
    DropFileSystem(&Fs);
}

// Helpers local to this file.
namespace
{
    // Tristrip -> triangle list. Count - 2 is tested unsigned, so only 0 skips and a
    // Count below 2 wraps, as in retail; no pointer tests.
    // Retail: 0x065f7d70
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

    // Index min/max, then rebase to the min.
    // Retail: 0x065f7e00
    void RebaseFaceIndices(FaceGroup* group)
    {
        unsigned short* indices = group->Indices;
        const unsigned long count = group->IndexCount;
        const unsigned short last = indices[count - 1];
        const unsigned short first = indices[0];
        group->IndexMin = (first < last) ? first : last;
        group->IndexMax = (first >= last) ? first : last;
        for (unsigned long index = 0; index < count; ++index)
        {
            const unsigned long value = indices[index];
            if (value < group->IndexMin)
                group->IndexMin = value;
            else if (value > group->IndexMax)
                group->IndexMax = value;
        }
        const unsigned short base = (unsigned short)group->IndexMin;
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
    HoldFileSystem(&pointNode.Fs, fs);
    pointNode.Handle = -1;
    pointNode.Size = 0;
    pointNode.View = nullptr;
    OpenMappedFileNode(&pointNode, "Points");
    const unsigned long* pointView = (const unsigned long*)pointNode.View;

    MappedFileNode normalNode;
    HoldFileSystem(&normalNode.Fs, fs);
    normalNode.Handle = -1;
    normalNode.Size = 0;
    normalNode.View = nullptr;
    OpenMappedFileNode(&normalNode, "Vertex_normals");
    const unsigned long* normalView = (const unsigned long*)normalNode.View;

    const unsigned int vertexCount = (unsigned int)(pointNode.Size / 12);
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
    DropFileSystem(&normalNode.Fs);
    pointNode.Close();
    DropFileSystem(&pointNode.Fs);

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
    const unsigned long* boneCounts = (const unsigned long*)countNode.View;

    MappedFileNode idNode;
    idNode.Init(fs);
    idNode.Map("Bone_id_chain", 0xFFFFFFFF);
    const unsigned long* boneIDs = (const unsigned long*)idNode.View;

    MappedFileNode weightNode;
    weightNode.Init(fs);
    weightNode.Map("Bone_weight_chain", 0xFFFFFFFF);
    const unsigned long* weights = (const unsigned long*)weightNode.View;

    const unsigned int pairCount = (unsigned int)(idNode.Size >> 2);
    m_SkinPairs = new SkinPair[pairCount];
    for (unsigned int index = 0; index < pairCount; ++index)
    {
        m_SkinPairs[index].BoneID = (int)boneIDs[index];
        BitCopy(m_SkinPairs[index].Weight, weights[index]);
    }

    SkinPair* cursor = m_SkinPairs;
    m_SkinTable = new SkinVertex[(unsigned int)this->m_VertexCount];
    for (unsigned int index = 0; index < (unsigned int)this->m_VertexCount; ++index)
    {
        const unsigned long influence = boneCounts[index];
        m_SkinTable[index].BoneCount = (int)influence;
        m_SkinTable[index].Pairs = cursor;
        cursor += influence;
    }

    weightNode.Close();
    idNode.Close();
    countNode.Close();
    fs->OpenNode(g_ParentNode);
    return true;
}

// Mapping is not touched (every reader tests Handle first).
// Retail: 0x065f8360
void MappedFileNode::Init(IFileSystem* fileSystem)
{
    HoldFileSystem(&this->Fs, fileSystem);
    Handle = -1;
    Size = 0;
    View = nullptr;
}

// FUN_065f8390 (name, find handle).
int MappedFileNode::Map(const char* nodeName, unsigned long findHandle)
{
    FileSystemDesc desc;
    desc.Init(nodeName, g_FileSystemName);
    desc.FindHandle = findHandle;
    Handle = Fs->OpenByDesc(&desc);
    if (Handle == -1)
        return -8;
    Size = Fs->GetSize((unsigned long)Handle, 0);
    Mapping = Fs->CreateMapping((unsigned long)Handle, 0, 2, 0, 0, 0);
    if (Mapping == -1)
        return -6;
    View = (void*)((uintptr_t)((unsigned int)(
        Fs->MapFileView((unsigned long)Mapping, 4, 0, 0, 0))));
    if (View != nullptr)
        return 0;
    return -1;
}

// FUN_065f8480 (thiscall on the mesh: Fs).
bool CMeshArchetype::LoadUVDeformTables(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    MappedFileNode boneIDNode;
    HoldFileSystem(&boneIDNode.Fs, fs);
    boneIDNode.Size = 0;
    boneIDNode.View = nullptr;
    OpenMappedFileNode(&boneIDNode, "UV_bone_id");

    MappedFileNode vertexCountNode;
    HoldFileSystem(&vertexCountNode.Fs, fs);
    vertexCountNode.Handle = -1;
    vertexCountNode.Size = 0;
    vertexCountNode.View = nullptr;
    OpenMappedFileNode(&vertexCountNode, "UV_vertex_count");

    MappedFileNode planeNode;
    HoldFileSystem(&planeNode.Fs, fs);
    planeNode.Handle = -1;
    planeNode.Size = 0;
    planeNode.View = nullptr;
    OpenMappedFileNode(&planeNode, "UV_plane_distance");

    MappedFileNode xToUNode;
    HoldFileSystem(&xToUNode.Fs, fs);
    xToUNode.Handle = -1;
    xToUNode.Size = 0;
    xToUNode.View = nullptr;
    OpenMappedFileNode(&xToUNode, "Bone_X_to_U_scale");

    MappedFileNode yToVNode;
    HoldFileSystem(&yToVNode.Fs, fs);
    yToVNode.Handle = -1;
    yToVNode.Size = 0;
    yToVNode.View = nullptr;
    yToVNode.Map("Bone_Y_to_V_scale", 0xFFFFFFFF);

    MappedFileNode minDuNode;
    HoldFileSystem(&minDuNode.Fs, fs);
    minDuNode.Handle = -1;
    minDuNode.Size = 0;
    minDuNode.View = nullptr;
    minDuNode.Map("Min_du", 0xFFFFFFFF);

    MappedFileNode maxDuNode;
    HoldFileSystem(&maxDuNode.Fs, fs);
    maxDuNode.Handle = -1;
    maxDuNode.Size = 0;
    maxDuNode.View = nullptr;
    maxDuNode.Map("Max_du", 0xFFFFFFFF);

    MappedFileNode minDvNode;
    HoldFileSystem(&minDvNode.Fs, fs);
    minDvNode.Handle = -1;
    minDvNode.Size = 0;
    minDvNode.View = nullptr;
    minDvNode.Map("Min_dv", 0xFFFFFFFF);

    MappedFileNode maxDvNode;
    maxDvNode.Init(fs);
    maxDvNode.Map("Max_dv", 0xFFFFFFFF);

    const unsigned long* const columns[9] = {
        (const unsigned long*)boneIDNode.View,
        (const unsigned long*)vertexCountNode.View,
        (const unsigned long*)planeNode.View,
        (const unsigned long*)xToUNode.View,
        (const unsigned long*)yToVNode.View,
        (const unsigned long*)minDuNode.View,
        (const unsigned long*)maxDuNode.View,
        (const unsigned long*)minDvNode.View,
        (const unsigned long*)maxDvNode.View,
    };
    m_UVDeformCount = (int)(boneIDNode.Size >> 2);
    if (m_UVDeformCount != 0)
    {
        m_UVDeform = new UVDeformRecord[(unsigned int)m_UVDeformCount];
        for (unsigned int index = 0; index < (unsigned int)m_UVDeformCount; ++index)
        {
            UVDeformRecord& record = m_UVDeform[index];
            record.BoneID = (int)columns[0][index];
            record.VertexCount = (int)columns[1][index];
            BitCopy(record.PlaneDistance, columns[2][index]);
            BitCopy(record.BoneXToU, columns[3][index]);
            BitCopy(record.BoneYToV, columns[4][index]);
            BitCopy(record.MinDu, columns[5][index]);
            BitCopy(record.MaxDu, columns[6][index]);
            BitCopy(record.MinDv, columns[7][index]);
            BitCopy(record.MaxDv, columns[8][index]);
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
    const int boneCount = holder->GetBindCursor();
    const unsigned char allocatorByte = (unsigned char)((uintptr_t)fs);
    unsigned char* block = new unsigned char[(size_t)boneCount * sizeof(BoneVertexList) + sizeof(int)];
    *(int*)block = boneCount;
    BoneVertexList* lists = reinterpret_cast<BoneVertexList*>((block + sizeof(int)));
    int listIndex = 0;
    while (listIndex < boneCount)
    {
        lists[listIndex].Allocator = allocatorByte;
        lists[listIndex].Start = nullptr;
        lists[listIndex].Finish = nullptr;
        lists[listIndex].CapacityEnd = nullptr;
        listIndex += 1;
    }
    m_BoneVerts = lists;

    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        const SkinVertex* skin = &m_SkinTable[vertex];
        int index = 0;
        while (index < skin->BoneCount)
        {
            lists[skin->Pairs[index].BoneID].PushBack((unsigned short)vertex);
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
    BindUVBoneIDsToFaceGroups();
    BuildVertexRemap();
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
        total += (int)(m_FaceGroups[index].IndexCount);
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
            delete[] (unsigned char*)group->Indices;
            ReleaseFaceGroupMaterialSlot(&group->Material);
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

// Retail: 0x065f8ca0
int CDeformMesh::GetIndexCount()
{
    return 0;
}

// LAB_065f8ca0 (the same body in slot 1).
int CDeformMesh::GetVertexCapacity()
{
    return 0;
}

// Retail: 0x065f8cb0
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

// Retail: 0x065f8cd0
unsigned char CDeformMesh::GetBoundSphere(float* /*OutRadius*/, Vector* /*OutCenter*/)
{
    return 0;
}

// No fields to free.
// Retail: 0x065f8ce0
CDeformMesh::~CDeformMesh()
{
}

// The DFM mesh's slot 4.
// Retail: 0x065f8d00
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

// No tests.
// Retail: 0x065f90c0
void CMeshArchetype::FillStreamDesc(RpVertexSrcDesc* out)
{
    std::memset(out, 0, sizeof(RpVertexSrcDesc));
    out->SrcFvf = m_ParseTag;
    out->Flags = RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED;
    out->SrcCount = m_PointIndexCount;
    out->Position.Base = (const unsigned char*)m_Vertices;
    out->Position.ByteSize = 0xC;
    out->Position.Stride = 0x18;
    out->Position.IndexArray = m_PointIndices;
    out->Position.Count = m_VertexCount;
    out->Normal.Base = (unsigned char*)m_Vertices + 0xC;
    out->Normal.ByteSize = 0xC;
    out->Normal.Stride = 0x18;
    out->Normal.IndexArray = m_PointIndices;
    out->Normal.Count = m_VertexCount;
    if (m_UVData == nullptr)
        return;

    out->Tex[0].Base = (const unsigned char*)m_UVData;
    out->Tex[0].ByteSize = 8;
    out->Tex[0].Stride = 8;
    out->Tex[0].IndexArray = m_UVIndices;
    out->Tex[0].Count = m_UVCount;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x065f9150
    void HoldFileSystem(IFileSystem** slot, IFileSystem* fs)
    {
        *slot = fs;
        if (fs != nullptr)
            fs->AddRef();
    }

    // Retail does not test the slot pointer itself for null.
    // Retail: 0x065f9170
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot)
    {
        if (*materialSlot == nullptr)
            return;
        IMaterial* material = *materialSlot;
        material->Release();
        *materialSlot = nullptr;
    }

    // Retail: 0x065f9170
    void DropFileSystem(IFileSystem** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Release();
            *slot = nullptr;
        }
    }
} // namespace

// Retail does not test the list pointer for null.
// Retail: 0x065f9430
void BoneVertexList::Destroy()
{
    delete[] (unsigned char*)Start;
    Start = nullptr;
    Finish = nullptr;
    CapacityEnd = nullptr;
}

// FUN_065f96b0 as FUN_065f89e0 calls it: one ushort inserted at the vector's finish.
void BoneVertexList::PushBack(unsigned short vertexIndex)
{
    int used = 0;
    int cap = 0;
    if (Start != nullptr && Finish != nullptr)
        used = (int)(Finish - Start);
    if (Start != nullptr && CapacityEnd != nullptr)
        cap = (int)(CapacityEnd - Start);
    if (used >= cap)
    {
        int newCap = (cap <= 0) ? 4 : cap * 2;
        unsigned short* newBuf = (unsigned short*)new (std::nothrow) unsigned char[(size_t)newCap * sizeof(unsigned short)];
        if (newBuf == nullptr)
            return;
        if (Start != nullptr && used > 0)
            std::memcpy(newBuf, Start, (size_t)used * sizeof(unsigned short));
        if (Start != nullptr)
            delete[] (unsigned char*)Start;
        Start = newBuf;
        Finish = newBuf + used;
        CapacityEnd = newBuf + newCap;
    }
    if (Finish == nullptr)
        return;
    *Finish = vertexIndex;
    Finish += 1;
}

// FUN_065f9ba0 with flags 0 (bit 0 would also delete the list). Retail does not test the list
// pointer for null.
void VertexRemapList::Destroy()
{
    delete[] (unsigned char*)Start;
    Start = nullptr;
    Finish = nullptr;
    CapacityEnd = nullptr;
}
