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
    delete[] stream->Base;
    delete[] (const unsigned char*)stream->IndexArray;
    stream->Base = nullptr;
    stream->ByteSize = 0;
    stream->Stride = 0;
    stream->IndexArray = nullptr;
    stream->Count = 0;
}

// FUN_06c24c60 (cdecl; source, dest, index count): byteSize / Stride / Count copied; the elements
// (Count * Stride bytes) and the index array (IndexCount dwords) duplicated when present.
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

// FUN_06c23f90 (cdecl): free the five streams, then zero the whole 0x70 descriptor.
void TriMeshDescFree(RpVertexSrcDesc* desc)
{
    TriMeshStreamFree(&desc->Position);
    TriMeshStreamFree(&desc->Normal);
    TriMeshStreamFree(&desc->Diffuse);
    TriMeshStreamFree(&desc->Tex[0]);
    TriMeshStreamFree(&desc->Tex[1]);
    std::memset(desc, 0, sizeof(RpVertexSrcDesc));
}

// FUN_06c29190 / FUN_06c24be0 (cdecl; source, dest; two identical bodies): Flags, srcFvf and
// srcCount copied, each stream duplicated with srcCount indices.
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
    // FUN_06c29250 (cdecl; desc, channel bits): false when a requested channel has no index array
    // (1 position +0x10, 8 normal +0x24, 2 tex0 +0x4C, 4 tex1 +0x60, 0x10 diffuse +0x38).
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

// FUN_06c276a0.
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

// FUN_06c29000 (thiscall): with no extra streams yet, a zeroed 0x10 count block (+0x34) and a
// zeroed 0x50 block of four streams (+0x38).
void TriMeshGroup::AllocateExtraStreams()
{
    if (ExtraStreams != nullptr)
        return;
    ExtraIndexCounts = new unsigned long[EXTRA_STREAM_COUNT]{};
    ExtraStreams = new RpVertexStream[EXTRA_STREAM_COUNT]{};
}

// FUN_06c29040 (thiscall).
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

// FUN_06c27910 (thiscall): Count ushorts and, with angles, Count / 2 floats.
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

// FUN_06c278b0 (thiscall).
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

// FUN_06c27a20 (thiscall).
void TriMeshGroup::Unrebase()
{
    if (MinIndex == 0)
        return;
    for (unsigned long index = 0; index < IndexCount; ++index)
        Indices[index] = (unsigned short)(
            Indices[index] + (unsigned short)MinIndex);
    MinIndex = 0;
}

// FUN_06c279a0 (thiscall): FUN_06c27a20, then Min/Max seeded from the first and the last index
// (read even when IndexCount is 0, as retail), widened over every index, and Min subtracted.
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

// FUN_06c27720.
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

// FUN_06c27780.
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

// FUN_06c28f50 (thiscall).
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

// FUN_06c29090 (thiscall): a type-5 strip becomes a type-4 list. Degenerate triangles are
// dropped, odd strip positions swap the last two corners.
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
