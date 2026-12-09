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

// Delete the element and index arrays, zero all five dwords.
// Retail: 0x06c23dc0
void TriMeshStreamFree(RpVertexStream* stream)
{
    delete[] stream->Base;
    delete[] (const unsigned char*)stream->IndexArray;
    stream->Base = nullptr;
    stream->ByteSize = 0;
    stream->Stride = 0;
    stream->IndexArray = nullptr;
    stream->Count = 0;
}

// ByteSize / Stride / Count copied; the elements (Count * Stride bytes) and the index array
// (indexCount dwords) duplicated when present.
// Retail: 0x06c24c60
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest, unsigned long indexCount)
{
    dest->ByteSize = source->ByteSize;
    dest->Stride = source->Stride;
    dest->Count = source->Count;
    if (source->Base != nullptr)
    {
        unsigned char* elements = new unsigned char[source->Count * source->Stride];
        dest->Base = elements;
        std::memcpy(elements, source->Base, source->Count * source->Stride);
    }
    else
        dest->Base = nullptr;
    if (source->IndexArray != nullptr)
    {
        void* indices = new unsigned char[indexCount * 4];
        dest->IndexArray = (unsigned long*)indices;
        std::memcpy(indices, source->IndexArray, indexCount * 4);
    }
    else
        dest->IndexArray = nullptr;
}

// Free the five streams, then zero the whole descriptor.
// Retail: 0x06c23f90
void TriMeshDescFree(RpVertexSrcDesc* desc)
{
    TriMeshStreamFree(&desc->Position);
    TriMeshStreamFree(&desc->Normal);
    TriMeshStreamFree(&desc->Diffuse);
    TriMeshStreamFree(&desc->Tex[0]);
    TriMeshStreamFree(&desc->Tex[1]);
    std::memset(desc, 0, sizeof(RpVertexSrcDesc));
}

// Flags, SrcFvf and SrcCount copied, each stream duplicated with SrcCount indices. The
// original has two identical copies of this function.
// Retail: 0x06c29190
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest)
{
    dest->Flags = source->Flags;
    dest->SrcFvf = source->SrcFvf;
    dest->SrcCount = source->SrcCount;
    TriMeshStreamCopy(&source->Position, &dest->Position, source->SrcCount);
    TriMeshStreamCopy(&source->Normal, &dest->Normal, source->SrcCount);
    TriMeshStreamCopy(&source->Diffuse, &dest->Diffuse, source->SrcCount);
    TriMeshStreamCopy(&source->Tex[0], &dest->Tex[0], source->SrcCount);
    TriMeshStreamCopy(&source->Tex[1], &dest->Tex[1], source->SrcCount);
}

RpVertexSrcDesc* TriMeshDescNew()
{
    return new RpVertexSrcDesc{};
}

// Helpers local to this file.
namespace
{
    // False when a requested channel has no index array.
    // Retail: 0x06c29250
    bool TriMeshDescHasIndexArrays(const RpVertexSrcDesc* desc, unsigned char channels)
    {
        if ((channels & MESH_CHANNEL_POSITION) != 0 && desc->Position.IndexArray == nullptr)
            return false;
        if ((channels & MESH_CHANNEL_NORMAL) != 0 && desc->Normal.IndexArray == nullptr)
            return false;
        if ((channels & MESH_CHANNEL_TEX0) != 0 && desc->Tex[0].IndexArray == nullptr)
            return false;
        if ((channels & MESH_CHANNEL_TEX1) != 0 && desc->Tex[1].IndexArray == nullptr)
            return false;
        if ((channels & MESH_CHANNEL_DIFFUSE) != 0 && desc->Diffuse.IndexArray == nullptr)
            return false;
        return true;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Face groups
// ---------------------------------------------------------------------------------------

// Retail: 0x06c276a0
void TriMeshGroup::Initialize()
{
    Type = D3DPT_TRIANGLELIST;
    MaterialCRC = 0;
    Material = nullptr;
    MaterialContext = nullptr;
    MinIndex = 0;
    MaxIndex = 0;
    Indices = nullptr;
    IndexCount = 0;
    EdgeIndices = nullptr;
    EdgeAngles = nullptr;
    EdgeCount = 0;
    Bucket = 4;
    Vertices = nullptr;
    SharedVertices = nullptr;
    ExtraIndexCounts = nullptr;
    ExtraStreams = nullptr;
}

TriMeshGroup* TriMeshGroupNew()
{
    TriMeshGroup* group = new TriMeshGroup;
    group->Initialize();
    return group;
}

// With no extra streams yet, a zeroed block of four counts and a zeroed block of four
// streams.
// Retail: 0x06c29000
void TriMeshGroup::AllocateExtraStreams()
{
    if (ExtraStreams != nullptr)
        return;
    ExtraIndexCounts = new unsigned long[EXTRA_STREAM_COUNT]{};
    ExtraStreams = new RpVertexStream[EXTRA_STREAM_COUNT]{};
}

// Retail: 0x06c29040
void TriMeshGroup::FreeExtraStreams()
{
    if (ExtraStreams == nullptr)
        return;
    delete[] ExtraIndexCounts;
    ExtraIndexCounts = nullptr;
    for (unsigned long index = 0; index < EXTRA_STREAM_COUNT; ++index)
        TriMeshStreamFree(&ExtraStreams[index]);
    delete[] ExtraStreams;
    ExtraStreams = nullptr;
}

void TriMeshGroup::AppendIndex(unsigned short index)
{
    Indices[IndexCount] = index;
    IndexCount += 1;
}

// count ushorts and, with angles, count / 2 floats.
// Retail: 0x06c27910
void TriMeshGroup::SetEdges(unsigned long count, const unsigned short* indices, const float* angles)
{
    delete[] (const unsigned char*)EdgeIndices;
    EdgeIndices = nullptr;
    delete[] (const unsigned char*)EdgeAngles;
    EdgeAngles = nullptr;
    EdgeCount = 0;
    if (count == 0)
        return;
    EdgeIndices = (unsigned short*)new unsigned char[count * 2];
    std::memcpy(EdgeIndices, indices, count * 2);
    if (angles != nullptr)
    {
        const unsigned long bytes = (count >> 1) * 4;
        EdgeAngles = (float*)new unsigned char[bytes];
        std::memcpy(EdgeAngles, angles, bytes);
    }
    EdgeCount = count;
}

// Retail: 0x06c278b0
void TriMeshGroup::SetIndices(unsigned long count, const unsigned short* source)
{
    delete[] (const unsigned char*)Indices;
    Indices = nullptr;
    if (count != 0)
    {
        Indices = (unsigned short*)new unsigned char[count * 2];
        std::memcpy(Indices, source, count * 2);
    }
    MinIndex = 0;
    MaxIndex = 0;
    IndexCount = count;
}

// Retail: 0x06c27a20
void TriMeshGroup::Unrebase()
{
    if (MinIndex == 0)
        return;
    for (unsigned long index = 0; index < IndexCount; ++index)
        Indices[index] = (unsigned short)(
            Indices[index] + (unsigned short)MinIndex);
    MinIndex = 0;
}

// Unrebase, then MinIndex/MaxIndex seeded from the first and the last index (read even when
// IndexCount is 0, as in the original), widened over every index, and MinIndex subtracted.
// Retail: 0x06c279a0
void TriMeshGroup::Rebase()
{
    Unrebase();
    unsigned short* indices = this->Indices;
    const unsigned long count = IndexCount;
    const unsigned short first = indices[0];
    const unsigned short last = indices[count - 1];
    MinIndex = (first < last) ? first : last;
    MaxIndex = (first >= last) ? first : last;
    for (unsigned long index = 0; index < count; ++index)
    {
        const unsigned long value = indices[index];
        if (value < MinIndex)
            MinIndex = value;
        else if (value > MaxIndex)
            MaxIndex = value;
    }
    for (unsigned long index = 0; index < count; ++index)
        indices[index] = (unsigned short)(indices[index] - (unsigned short)MinIndex);
}

// Retail: 0x06c27720
void TriMeshGroup::ReleaseResources()
{
    SetEdges(0, nullptr, nullptr);
    if (Vertices != SharedVertices)
    {
        TriMeshDescFree(Vertices);
        delete Vertices;
    }
    Vertices = nullptr;
    SharedVertices = nullptr;
    FreeExtraStreams();
    delete[] (const unsigned char*)Indices;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
}

// Retail: 0x06c27780
void TriMeshGroup::CopyFrom(const TriMeshGroup* source)
{
    SetIndices(source->IndexCount, source->Indices);
    SetEdges(source->EdgeCount, source->EdgeIndices, source->EdgeAngles);
    Type = source->Type;
    MinIndex = source->MinIndex;
    MaxIndex = source->MaxIndex;
    MaterialCRC = source->MaterialCRC;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
    Material = source->Material;
    if (Material != nullptr)
        Material->AddRef();
    MaterialContext = source->MaterialContext;
    SharedVertices = source->SharedVertices;
    Bucket = source->Bucket;
    if (source->Vertices != source->SharedVertices)
    {
        Vertices = TriMeshDescNew();
        TriMeshDescCopy(source->Vertices, Vertices);
    }
    else
        Vertices = source->Vertices;
    if (source->ExtraStreams != nullptr)
    {
        if (ExtraStreams != nullptr)
        {
            for (int index = 0; index < 4; ++index)
                TriMeshStreamFree(&ExtraStreams[index]);
        }
        else
            AllocateExtraStreams();
        for (int index = 0; index < 4; ++index)
        {
            ExtraIndexCounts[index] = source->ExtraIndexCounts[index];
            TriMeshStreamCopy(&source->ExtraStreams[index], &ExtraStreams[index],
                              source->ExtraIndexCounts[index]);
        }
    }
    else if (ExtraStreams != nullptr)
        FreeExtraStreams();
}

// The copy constructor: Initialize, then CopyFrom.
// Retail: 0x06c276e0
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source)
{
    TriMeshGroup* group = TriMeshGroupNew();
    group->CopyFrom(source);
    return group;
}

// Retail: 0x06c27a50
void TriMeshGroup::CopyHeader(const TriMeshGroup* source)
{
    Type = source->Type;
    MaterialCRC = source->MaterialCRC;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
    Material = source->Material;
    if (Material != nullptr)
        Material->AddRef();
    MaterialContext = source->MaterialContext;
}

// Retail: 0x06c28f50
bool TriMeshGroup::HasChannels(unsigned long channels) const
{
    if ((channels & MESH_CHANNEL_EDGE_INDICES) != 0 && EdgeIndices == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_EDGE_ANGLES) != 0 && EdgeAngles == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_EXTRA0) != 0 &&
        (ExtraStreams == nullptr || ExtraStreams[0].IndexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA1) != 0 &&
        (ExtraStreams == nullptr || ExtraStreams[1].IndexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA2) != 0 &&
        (ExtraStreams == nullptr || ExtraStreams[2].IndexArray == nullptr))
        return false;
    if ((channels & MESH_CHANNEL_EXTRA3) != 0 &&
        (ExtraStreams == nullptr || ExtraStreams[3].IndexArray == nullptr))
        return false;
    return TriMeshDescHasIndexArrays(Vertices, (unsigned char)channels);
}

// A type-5 strip becomes a type-4 list. Degenerate triangles are
// dropped, odd strip positions swap the last two corners.
// Retail: 0x06c29090
void TriMeshGroup::ConvertStripToList()
{
    if (Type != D3DPT_TRIANGLESTRIP)
        return;
    const unsigned long triangleSlots = IndexCount - 2;
    unsigned short* list = (unsigned short*)new unsigned char[triangleSlots * 3 * 2];
    const unsigned short* strip = Indices;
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
    IndexCount = written;
    delete[] (const unsigned char*)Indices;
    Indices = (unsigned short*)new unsigned char[written * 2];
    std::memcpy(Indices, list, written * 2);
    delete[] (const unsigned char*)list;
    Type = D3DPT_TRIANGLELIST;
}
