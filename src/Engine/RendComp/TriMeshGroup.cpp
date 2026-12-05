// The face group records of the TriMesh archetype (TriMeshGroup): the vertex stream and
// descriptor helpers, and the group members that allocate, copy, rebase and convert a group.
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
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest)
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

RpVertexSrcDesc* TriMeshDescNew()
{
    return new RpVertexSrcDesc{};
}

// Helpers local to this file.
namespace
{
    // FUN_06c29250 (cdecl; desc, channel bits): false when a requested channel has no index array
    // (1 position +0x10, 8 normal +0x24, 2 tex0 +0x4C, 4 tex1 +0x60, 0x10 diffuse +0x38).
    bool TriMeshDescHasIndexArrays(const RpVertexSrcDesc* desc, unsigned char channels)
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
} // namespace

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

TriMeshGroup* TriMeshGroupNew()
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

void TriMeshGroup::AppendIndex(unsigned short index)
{
    m_Indices[m_IndexCount] = index;
    m_IndexCount += 1;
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
