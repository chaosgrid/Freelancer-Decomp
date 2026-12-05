// The geometry operations of the TriMesh archetype: vertex compaction into private or shared
// descriptors, and splitting the face groups by a plane with triangle classification and
// clipping. Declared in TriMeshArch.h.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// ---------------------------------------------------------------------------------------
// Vertex compaction (private / shared descriptors)
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // FUN_06c26c40 (cdecl; map, count, sentinel): every entry equal to the sentinel is renumbered
    // 0, 1, 2, ... in order.
    void TriMeshDenseMap(long* map, long count, long sentinel)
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

    long* TriMeshNewMap(unsigned long count)
    {
        long* map = (long*)new unsigned char[count * 4];
        std::memset(map, 0xFF, count * 4);
        return map;
    }

    // FUN_06c26c70 (cdecl).
    void TriMeshCompactStream(const RpVertexStream* source, long sourceVertexCount, RpVertexStream* dest,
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
    int TriMeshCompactInto(TriMeshGroup** list, int groupCount, const RpVertexSrcDesc* source,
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
} // namespace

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

// Helpers local to this file.
namespace
{
    // Copies Count elements of Bytes bytes from Source (at SourceStride) to Dest + (Offset + i) *
    // DestStride -- the element loops of FUN_06c25140.
    void TriMeshAppendElements(unsigned char* dest, unsigned long destStride, unsigned long offset,
                               const unsigned char* source, unsigned long sourceStride, unsigned long count,
                               unsigned long bytes)
    {
        for (unsigned long element = 0; element < count; ++element)
            std::memcpy(dest + (element + offset) * destStride, source + sourceStride * element, bytes);
    }

    // The index loops of FUN_06c25140: Dest[VertexOffset + v] = Source[v] + ElementOffset.
    void TriMeshAppendIndices(unsigned long* dest, unsigned long vertexOffset, const unsigned long* source,
                              unsigned long vertexCount, unsigned long elementOffset)
    {
        unsigned long* out = dest + vertexOffset;
        const unsigned long* in = source;
        for (unsigned long vertex = 0; vertex < vertexCount; ++vertex)
            out[vertex] = in[vertex] + elementOffset;
    }
} // namespace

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

// Helpers local to this file.
namespace
{
    // FUN_06c28ed0 (cdecl; stream, old vertex count, new vertex count): the element buffer grows by
    // (New - Old) elements (Count elements copied over), the index array is reallocated to New dwords
    // (Old copied over). Count is not changed.
    void TriMeshStreamGrow(RpVertexStream* stream, unsigned long oldCount, unsigned long newCount)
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
    void TriMeshStreamAppend(RpVertexStream* stream, unsigned long vertex, const unsigned char* source)
    {
        std::memcpy((unsigned char*)stream->base + stream->stride * stream->count, source, stream->byteSize);
        ((unsigned long*)stream->indexArray)[vertex] = stream->count;
        stream->count += 1;
    }

    // The element a vertex names in a stream (base + index[vertex] * stride).
    const unsigned char* TriMeshStreamElement(const RpVertexStream* stream, unsigned short vertex)
    {
        const unsigned long* indices = stream->indexArray;
        return stream->base + indices[vertex] * stream->stride;
    }

    // One output vertex of FUN_06c27cc0: position always, normal / tex0 / tex1 / diffuse per the source FVF, then the group gets the new
    // vertex's index and srcCount grows.
    void TriMeshClipEmit(RpVertexSrcDesc* desc, TriMeshGroup* group, const unsigned char* position,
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
    void TriMeshClipPrepareDesc(TriMeshGroup* group, const RpVertexSrcDesc* source)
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

    float TriMeshHalfSum(float a, float b)
    {
        return (float)(((double)a + (double)b) * 0.5);
    }

    // The midpoint's z in all three FUN_06c27cc0 cases: the sum is rounded to a float local first,
    // then halved and rounded again.
    float TriMeshHalfSumStored(float a, float b)
    {
        const float sum = (float)((double)a + (double)b);
        return (float)((double)sum * 0.5);
    }
} // namespace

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
