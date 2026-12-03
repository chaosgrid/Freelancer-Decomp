// VMeshData, the vertex and face data of a .vms mesh: loading the "VMeshData" leaf of a file
// system, and the cache that shares one VmeshData per name CRC between users.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMeshData.cpp.

#include "RendCompInternal.h"
#include "Render/IMesh.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

static bool VMeshDataMapInsert(VmeshData* data);
static void VMeshDataMapErase(VmeshData* data);

// ---------------------------------------------------------------------------------------
// VMeshData.
// ---------------------------------------------------------------------------------------

// FUN_06c2dd20 (cdecl File, Name). A CRC hit is AddRef'd and returned. Otherwise the
// "VMeshData" leaf of the given (per-.vms) file system is read whole; a failed open or read
// is an ERROR and 0. Old-format leaves (flag bit 0 clear) are refused with a WARNING.
VmeshData* VMeshDataLoad(IFileSystem* file, const char* name)
{
    VmeshKey key;
    key.name = name;
    key.crc = DACOM_CRC::GetCRC32(name);
    VmeshData* found = VMeshDataFind(&key);
    if (found != nullptr)
    {
        found->AddRef();
        return found;
    }

    unsigned long size = 0;
    unsigned char* bytes = nullptr;
    int read = 0;
    FileSystemDesc desc;
    desc.Init("VMeshData", "FileSystem");
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        const unsigned long leafSize = file->GetSize((unsigned long)handle, 0);
        unsigned char* buffer = new unsigned char[leafSize];
        unsigned long readCount = 0;
        read = file->Read((unsigned long)handle, buffer, leafSize, &readCount, 0);
        if (read != 0)
        {
            size = leafSize;
            bytes = buffer;
        }
        else
            delete[] buffer;
        file->CloseFile((unsigned long)handle);
    }
    if (read == 0)
    {
        RendCompFdumpAt(FDUMP_ERROR, g_FileVMeshData, 0x2A,
                        "couldnt load vmesh persistant data; bad version?");
        return nullptr;
    }

    VmeshData* data = (new VmeshData)->Construct(name, size);
    data->m_Header = reinterpret_cast<VmeshDataHeader*>(bytes);
    if ((data->m_Header->flags & 1) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "mesh in old format: %s", name);
        RendCompFdumpAt(FDUMP_WARNING, g_FileVMeshData, 0x3A, message);
        data->Destruct();
        delete data;
        return nullptr;
    }

    const unsigned int faceGroups = data->m_Header->faceGroups;
    IMaterial** materials =
        new IMaterial*[faceGroups];
    for (unsigned int index = 0; index < faceGroups; ++index)
        materials[index] = nullptr;
    data->m_Materials = materials;
    return data;
}

// FUN_06c2df00: map entry, group membership, name, leaf bytes and the material array go (the
// materials themselves are released by the parts, FUN_06c30980), then the negative event.
void VmeshData::Destruct()
{
    VMeshDataMapErase(this);
    if (m_Group != nullptr)
        m_Group->Remove(this);
    if (m_Name != nullptr)
        std::free(m_Name);
    delete[] (const unsigned char*)m_Header;
    delete[] m_Materials;
    LogStream::LogEvent("Memory_VMeshData", -m_SizeKib, 0x610);
}

// FUN_06c2df60 (thiscall): m_SizeKib = (int)Size * (double)1/1024 (DAT_06c36490) stored as float.
VmeshData* VmeshData::Construct(const char* name, unsigned long size)
{
    m_SizeKib = (float)((double)((int)size) * 0.0009765625);
    m_CRC = 0;
    m_Next = nullptr;
    m_Prev = nullptr;
    m_Group = nullptr;
    m_VertexBuffer = nullptr;
    m_Fvf = 0;
    m_BaseVertex = 0;
    m_IndexBuffer = nullptr;
    m_StartIndex = 0;
    m_Materials = nullptr;
    m_Header = nullptr;
    m_RefCount = 1;
    this->m_Name = _strdup(name);
    m_CRC = DACOM_CRC::GetCRC32(this->m_Name);
    VMeshDataMapInsert(this);
    LogStream::LogEvent("Memory_VMeshData", m_SizeKib, 0x610);
    return this;
}

// FUN_06c2dfe0.
int VmeshData::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// FUN_06c2dff0: at <= 0 the object is destroyed; returns the decremented count.
int VmeshData::Release()
{
    m_RefCount -= 1;
    const int count = m_RefCount;
    if (count <= 0)
    {
        Destruct();
        delete this;
    }
    return count;
}

// Channel sizes and FVF masks.
struct VmeshFvfChannel
{
    unsigned int channelID;
    unsigned int fvfMask;
    unsigned int elemBytes;
};

static const VmeshFvfChannel g_FvfChannelTable[] = {
    {MESH_CHANNEL_POSITION, 0xE, 0xC},
    {0x800, 0xC, 0x30},
    {MESH_CHANNEL_NORMAL, D3DFVF_NORMAL, 0xC},
    {MESH_CHANNEL_TEX0, D3DFVF_TEX1, 8},
    {MESH_CHANNEL_TEX1, D3DFVF_TEX2, 8},
    {MESH_CHANNEL_DIFFUSE, D3DFVF_DIFFUSE, 4},
};

static const unsigned int FVF_CHANNEL_COUNT =
    (unsigned int)(sizeof(g_FvfChannelTable) / sizeof(g_FvfChannelTable[0]));

bool VMeshChannelPresent(unsigned long fvf, unsigned int channelID)
{
    bool present = false;
    for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
    {
        const VmeshFvfChannel* entry = &g_FvfChannelTable[index];
        if (channelID != entry->channelID)
            continue;
        if ((entry->fvfMask & D3DFVF_TEXCOUNT_MASK) == 0)
            present = (fvf & entry->fvfMask) != 0;
        else if ((fvf & D3DFVF_TEXCOUNT_MASK) == 0)
            present = false;
        else
            present = ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) >= (channelID - 2);
        if (present)
            return true;
    }
    return present;
}

// FUN_06c31280 / the offset loop of FUN_06c2e020: absent channel -> 0; otherwise the element
// sizes of every present channel that precedes it in the table.
int VMeshChannelByteOffset(unsigned long fvf, unsigned int channelID)
{
    int offset = 0;
    if (!VMeshChannelPresent(fvf, channelID))
        return offset;
    for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
    {
        const VmeshFvfChannel* entry = &g_FvfChannelTable[index];
        if (channelID == entry->channelID)
            break;
        if (VMeshChannelPresent(fvf, entry->channelID))
            offset += (int)entry->elemBytes;
    }
    return offset;
}

static int VMeshChannelElemBytes(unsigned int channelID)
{
    for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
    {
        if (g_FvfChannelTable[index].channelID == channelID)
            return (int)(g_FvfChannelTable[index].elemBytes);
    }
    return 0;
}

// FUN_06c2e020 / FUN_06c31500. Vertices start after the facegroups and the index array:
// header + 0x10 + 12 * FaceGroups + 2 * Indices; the VMeshRef variant adds VertexStart*stride.
// +0x0C of the record is never written.
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            VmeshChannelRecord* out)
{
    const unsigned long fvf = header->fvf;
    if (!VMeshChannelPresent(fvf, channelID))
        return false;
    const unsigned int stride = VMeshFvfStride(fvf);
    const unsigned char* vertices = (const unsigned char*)header + 0x10 +
                                    (unsigned long)header->faceGroups * 0xC +
                                    (unsigned long)header->indices * 2;
    out->pointer = (unsigned char*)(vertices + vertexStart * stride +
                                              VMeshChannelByteOffset(fvf, channelID));
    out->elemBytes = VMeshChannelElemBytes(channelID);
    out->stride = (int)stride;
    out->vertexCount = (int)vertexCount;
    return true;
}

// FUN_06c2e290 (texture part) plus the position/normal/colour terms inlined in FUN_06c2e020 /
// FUN_06c31500. Texture formats (jump table 06c2e2e0): 0 -> 8, 1 -> 0xC, 2 -> 0x10, 3 -> 4.
unsigned int VMeshFvfStride(unsigned long fvf)
{
    unsigned int position = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        position = 0x1C;
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        position = 0x10;
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        position = 0xC;

    unsigned int normal = 0;
    if ((fvf & D3DFVF_NORMAL) != 0)
        normal = 0xC;

    unsigned int colours = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        colours = 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        colours += 4;

    unsigned int textures = 0;
    const int texCount = (int)((fvf >> 8) & 0xF);
    unsigned int shift = 0x10;
    for (int texIndex = 0; texIndex < texCount; ++texIndex)
    {
        switch ((fvf >> shift) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            textures += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            textures += 0xC;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            textures += 0x10;
            break;
        case D3DFVF_TEXTUREFORMAT1:
            textures += 4;
            break;
        }
        shift += 2;
    }
    return textures + colours + normal + position;
}

// FUN_06c2e510 / FUN_06c31730: zero 0x70 bytes, channel records 1 @+4, 8 @+0x18, 2 @+0x40,
// 4 @+0x54, 0x10 @+0x2C, [0] = 2, +0x68 = FVF, +0x6C = vertex count.
static void VMeshFillVertexStream(const VmeshDataHeader* header, unsigned long vertexStart,
                                  unsigned long vertexCount, unsigned int channelID,
                                  RpVertexStream* out)
{
    VmeshChannelRecord record;
    if (!VMeshFillChannelRecord(header, vertexStart, vertexCount, channelID, &record))
        return;

    out->base = (const unsigned char*)record.pointer;
    out->byteSize = record.elemBytes;
    out->stride = record.stride;
    out->count = record.vertexCount;
}

void VMeshBuildVertexDesc(const VmeshDataHeader* header, unsigned long vertexStart,
                          unsigned long vertexCount, RpVertexSrcDesc* out)
{
    *out = RpVertexSrcDesc{};
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_POSITION, &out->position);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_NORMAL, &out->normal);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_TEX0, &out->tex[0]);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_TEX1, &out->tex[1]);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_DIFFUSE, &out->diffuse);
    out->flags = RP_VERTEX_SRC_INTERLEAVED;
    out->srcFvf = header->fvf;
    out->srcCount = vertexCount;
}

// Mesh data indexed by CRC.
static std::map<unsigned long, VmeshData*> g_VmeshDataMap;

VmeshData* VMeshDataFind(const VmeshKey* key)
{
    std::map<unsigned long, VmeshData*>::iterator it = g_VmeshDataMap.find(key->crc);
    if (it == g_VmeshDataMap.end())
        return nullptr;
    return it->second;
}

// FUN_06c2e780: map[data->Crc] = data (an existing node keeps its key and gets the new value).
static bool VMeshDataMapInsert(VmeshData* data)
{
    if (data == nullptr)
        return false;
    g_VmeshDataMap[data->m_CRC] = data;
    return true;
}

// FUN_06c2e8b0: erase every node keyed by data->Crc.
static void VMeshDataMapErase(VmeshData* data)
{
    if (data == nullptr)
        return;
    g_VmeshDataMap.erase(data->m_CRC);
}
