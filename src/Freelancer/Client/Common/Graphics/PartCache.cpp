// Builds the part cache from wire and mesh data: merged CPU vertex and index buffers for an
// engine instance hierarchy, the hidden-part marking, and the drawing of the result.
//
// The structures are declared in PartCache.h.
//
// Retail: freelancer.exe, Client\cmn\cached_wire.cpp (the part cache).

#include "PartCache.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"               // ICamera
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"  // IVertexBufferManager
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Render/Slots.h"          // Render::PipelineState
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    // DAT_0061649c -- this unit's lazily filled CI3DMathEngine (FUN_00405fb0, FUN_00406230 and
    // FUN_00406510 are its only users).
    CI3DMathEngine* g_PartCacheMath = nullptr;

    CI3DMathEngine* PartCacheMath()
    {
        if (g_PartCacheMath == nullptr)
            g_PartCacheMath = Acquire3DMathEngine();
        return g_PartCacheMath;
    }

    // FUN_00526a20: release the held interface, if any, and clear the slot.
    void ReleaseCom(IDAComponent** pp)
    {
        IDAComponent* component = *pp;
        if (component != nullptr)
        {
            component->Release();
            *pp = nullptr;
        }
    }

    // The stack holder FUN_00405b10 keeps its QueryInstance results in: EH-registered, so its
    // destructor (FUN_00526a20) also runs on the unwind path.
    struct PartComHolder
    {
        IDAComponent* ptr = nullptr;

        PartComHolder() = default;
        PartComHolder(PartComHolder const&) = delete;
        PartComHolder& operator=(PartComHolder const&) = delete;
        ~PartComHolder()
        {
            ReleaseCom(&ptr);
        }
    };

    void FillUshortOnes(unsigned short* dest, unsigned count)
    {
        unsigned byteCount = count * 2;
        unsigned dwordCount = byteCount / 4;
        unsigned* dwords = reinterpret_cast<unsigned*>(dest);
        unsigned index = 0;
        for (; index < dwordCount; ++index)
            dwords[index] = 0xFFFFFFFF;
        unsigned char* bytes = reinterpret_cast<unsigned char*>(dwords + dwordCount);
        unsigned rem = byteCount & 3;
        unsigned byteIndex = 0;
        for (; byteIndex < rem; ++byteIndex)
            bytes[byteIndex] = 0xFF;
    }
} // namespace

// FUN_004061a0
int FvfTexcoordBlockBytes(unsigned fvf)
{
    int total = 0;
    unsigned setCount = (fvf >> 8) & 0xF;
    if (setCount == 0)
        return total;

    unsigned shift = 0x10;
    unsigned remaining = setCount;
    do
    {
        unsigned code = (fvf >> (shift & 0x1F)) & 3;
        if (code == D3DFVF_TEXTUREFORMAT2)
            total += 8;
        else if (code == D3DFVF_TEXTUREFORMAT3)
            total += 0xC;
        else if (code == D3DFVF_TEXTUREFORMAT4)
            total += 0x10;
        else if (code == D3DFVF_TEXTUREFORMAT1)
            total += 4;
        shift += 2;
        remaining -= 1;
    } while (remaining != 0);
    return total;
}

// FUN_00406880
void CopyTransform12(Transform* dest, Transform const* source)
{
    unsigned* dst = reinterpret_cast<unsigned*>(dest);
    unsigned const* src = reinterpret_cast<unsigned const*>(source);
    int index = 0xC;
    for (; index != 0; index -= 1)
    {
        *dst = *src;
        src += 1;
        dst += 1;
    }
}

// FUN_004058b0 (thiscall, no test of the entry): free +4, clear it, free +0xc, clear it.
void PartCacheEntry::Destroy()
{
    operator delete(m_Vertices);
    m_Vertices = nullptr;
    operator delete(m_Indices);
    m_Indices = nullptr;
}

// LAB_00405f80
void PartCacheEntry::Construct()
{
    m_VertexCount = 0;
    m_Vertices = nullptr;
    m_IndexCount = 0;
    m_Indices = nullptr;
    m_InstanceID = INVALID_INSTANCE_INDEX;
    m_Tag = 0xFFFFFFFF;
    m_Hidden = 0;
    m_Active = 1;
    m_Field1A = 0;
}

// FUN_004058e0 (thiscall, no test of the cache): the count-prefixed entry array through the
// vector destructor iterator (FUN_004058b0 per 0x1c record), then the merged index buffer.
void PartCache::Clear()
{
    PartCacheEntry* entries = this->m_Entries;
    if (entries != nullptr)
    {
        unsigned* prefix = reinterpret_cast<unsigned*>(entries) - 1;
        unsigned count = *prefix;
        unsigned index = 0;
        for (; index < count; ++index)
            (entries + index)->Destroy();
        operator delete(prefix);
    }
    operator delete(m_MergedIndices);
    this->m_Entries = nullptr;
    m_PartCount = 0;
    m_TotalIndices = 0;
    m_TotalVertices = 0;
    m_MergedIndices = nullptr;
}

// FUN_00405fb0 (thiscall on the entry, RET 8: Wire, Xform). The wire is used untested.
void PartCacheEntry::BuildFromWire(IVMeshWire* wire, Transform const* xform)
{
    unsigned char* headerBytes = static_cast<unsigned char*>(wire->GetMeshData());
    unsigned char* partBytes = static_cast<unsigned char*>(wire->GetWireData());
    if (headerBytes == nullptr || partBytes == nullptr)
        return;

    VmeshDataHeader const* meshHeader = reinterpret_cast<VmeshDataHeader*>(headerBytes);
    VwireDataHeader const* partHeader = reinterpret_cast<VwireDataHeader*>(partBytes);

    unsigned remapCount = partHeader->remapCount;
    m_VertexCount = remapCount;
    if (remapCount == 0)
        return;

    unsigned fvf = meshHeader->fvf;
    unsigned extraPos = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        extraPos = 0x1C;
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        extraPos = 0x10;
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        extraPos = 0xC;

    unsigned extraUV2 = 0;
    if ((fvf & D3DFVF_NORMAL) != 0)
        extraUV2 = 0xC;

    unsigned extraTail = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        extraTail = 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        extraTail += 4;

    int texBytes = FvfTexcoordBlockBytes(fvf);
    unsigned stride = (unsigned)texBytes + extraTail + extraUV2 + extraPos;

    m_Vertices = static_cast<PartCacheVertex*>(
        operator new((std::size_t)m_VertexCount << 4));
    m_IndexCount = partHeader->count;
    m_Indices = static_cast<unsigned short*>(
        operator new((std::size_t)m_IndexCount * 2));

    unsigned short const headerVerts = meshHeader->vertices;
    unsigned short* remap = static_cast<unsigned short*>(
        operator new((std::size_t)headerVerts * 2));
    FillUshortOnes(remap, headerVerts);

    unsigned short faceGroups = meshHeader->faceGroups;
    unsigned short meshIndices = meshHeader->indices;
    unsigned char const* vertexPool =
        headerBytes + 0x10
        + ((unsigned)meshIndices + (unsigned)faceGroups * 6) * 2U;

    unsigned short compacted = 0;
    unsigned indexIter = 0;
    unsigned short const* partIndices =
        reinterpret_cast<unsigned short const*>(partBytes + 0x10);

    if (m_IndexCount != 0)
    {
        do
        {
            unsigned short rawIndex = partIndices[indexIter];
            unsigned short ibBias = partHeader->ibBias;
            unsigned short* remapSlot = remap + rawIndex;
            unsigned short mapped = *remapSlot;
            if (mapped == 0xFFFF)
            {
                *remapSlot = compacted;
                Vector const* source = reinterpret_cast<Vector const*>(
                    vertexPool
                    + (unsigned)(unsigned short)(ibBias + rawIndex)
                          * stride);
                Vector transformed;
                PartCacheMath()->TransformXform(transformed, *xform, *source);
                PartCacheVertex* outVert = m_Vertices + compacted;
                outVert->x = transformed.x;
                outVert->y = transformed.y;
                outVert->z = transformed.z;
                outVert->tag = m_Tag;
                mapped = compacted;
                compacted = (unsigned short)(compacted + 1);
            }
            m_Indices[indexIter] = mapped;
            indexIter += 1;
        } while (indexIter < m_IndexCount);
    }

    operator delete(remap);
}

// FUN_00406230 (thiscall on the entry, RET 8: Mesh, Xform). Run twice: a counting pass (no
// index buffer yet) and a filling pass. The Cell* locals are out-arguments the code never
// reads.
unsigned PartCacheEntry::BuildFromMesh(IMesh* mesh, Transform const* xform)
{
    unsigned short* remap = nullptr;
    unsigned returnCursor = 0;
    unsigned compacted = 0;
    unsigned writeCursor = 0;
    float* positions = nullptr;          // written only by the prologue

    // Only while IndexCount is set and the index buffer is not.
    if (this->m_IndexCount != 0 && m_Indices == nullptr)
    {
        m_Indices = static_cast<unsigned short*>(
            operator new((std::size_t)this->m_IndexCount * 2));
        mesh->OpenFaceGroup(0, MESH_OPEN_READ);
        mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES);

        void* cellB4c = nullptr;
        void* cellB48 = nullptr;
        unsigned vertCap = 0;
        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_INDICES, reinterpret_cast<void**>(&positions), &cellB4c, &cellB48,
                     reinterpret_cast<void**>(&vertCap));

        m_Vertices = static_cast<PartCacheVertex*>(
            operator new((std::size_t)vertCap << 4));
        mesh->CloseFaceGroup();
        remap = static_cast<unsigned short*>(
            operator new((std::size_t)vertCap * 2));
        FillUshortOnes(remap, vertCap);
    }

    // Both count tests are unsigned.
    int groupCountCell = 0;
    mesh->GetFaceGroupCount(&groupCountCell);
    unsigned const groupCount = (unsigned)groupCountCell;

    for (unsigned groupIndex = 0; groupIndex < groupCount; ++groupIndex)
    {
        // A negative select result skips the group (no close).
        if (mesh->OpenFaceGroup((int)groupIndex, MESH_OPEN_READ) < 0)
            continue;

        // -8 closes and returns 0 at once. Retail neither frees the remap table nor stores
        // VertexCount on this path.
        if (mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES) == -8)
        {
            mesh->CloseFaceGroup();
            return 0;
        }
        mesh->LockFaceGroupChannels(0x180);

        float* weights = nullptr;
        void* cellB58 = nullptr;
        void* cellB54 = nullptr;
        void* cellB50 = nullptr;
        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_ANGLES, reinterpret_cast<void**>(&weights), &cellB58, &cellB54, &cellB50);

        unsigned short* weightIndex = nullptr;
        void* cellB5c = nullptr;
        mesh->GetFaceGroupIndices(0x100, reinterpret_cast<void**>(&weightIndex), &cellB5c);

        unsigned short* rawIndices = nullptr;
        unsigned indexCount = 0;
        mesh->GetFaceGroupIndices(0x80, reinterpret_cast<void**>(&rawIndices),
                     reinterpret_cast<void**>(&indexCount));

        // Fewer than two indices, no pairs.
        if ((indexCount & 0xFFFFFFFE) != 0)
        {
            unsigned pair = 0;
            do
            {
                // Unless byte +0x1b is set, a pair weight at or below the DOUBLE 0.1
                // (DAT_005c7720) leaves the group; greater and unordered go on.
                if (m_SkipWeightTest == 0)
                {
                    double const weight = (double)weights[weightIndex[pair]];
                    if (weight <= 0.1)
                        break;
                }

                // The counting pass only moves the cursor.
                if (m_Indices != nullptr)
                {
                    unsigned pairOffset = pair * 4;
                    for (int pairLeft = 2; pairLeft != 0; --pairLeft)
                    {
                        unsigned const rawIndex = *reinterpret_cast<unsigned short const*>(
                            reinterpret_cast<unsigned char const*>(rawIndices) + pairOffset);
                        unsigned short mapped = remap[rawIndex];
                        if (mapped == 0xFFFF)
                        {
                            mapped = (unsigned short)compacted;
                            compacted += 1;
                            remap[rawIndex] = mapped;

                            Vector const* source =
                                reinterpret_cast<Vector const*>(positions + rawIndex * 3);
                            Vector transformed;
                            PartCacheMath()->TransformXform(transformed, *xform, *source);

                            PartCacheVertex* outVert = m_Vertices + mapped;
                            outVert->x = transformed.x;
                            outVert->y = transformed.y;
                            outVert->z = transformed.z;
                            outVert->tag = m_Tag;
                        }

                        m_Indices[writeCursor] = mapped;
                        writeCursor += 1;
                        pairOffset += 2;
                    }
                }

                returnCursor += 2;
                pair += 1;
            } while (pair < (indexCount >> 1));
        }

        // Closed after the pairs, including the weight break.
        mesh->CloseFaceGroup();
    }

    if (m_Vertices != nullptr)
        m_VertexCount = compacted;
    if (remap != nullptr)
        operator delete(remap);
    return returnCursor;
}

// FUN_00406200
void PartCacheEntry::BuildFromMeshTwice(IMesh* mesh, Transform const* xform)
{
    unsigned first = BuildFromMesh(mesh, xform);
    m_IndexCount = first;
    BuildFromMesh(mesh, xform);
}

// Helpers local to this file.
namespace
{
    // The record search FUN_00405930 / FUN_00405a00 inline for the instance and for every
    // child: PartCount compared SIGNED and re-read per pass.
    PartCacheEntry* PartCacheFindRecord(PartCache* cache, InstanceIndex instance)
    {
        int const partCount = (int)cache->m_PartCount;
        for (int partIndex = 0; partIndex < partCount; ++partIndex)
        {
            PartCacheEntry* entry = cache->m_Entries + partIndex;
            if (entry->m_InstanceID == instance)
                return entry;
        }
        return nullptr;
    }

    // FUN_00405a00's per-record body (inlined twice): VertexCount compared signed and re-read
    // per pass.
    void PartCacheActivateRecord(PartCacheEntry* entry, unsigned tag)
    {
        entry->m_Active = 1;
        if (tag == entry->m_Tag)
            return;
        entry->m_Tag = tag;
        for (int vertIndex = 0; vertIndex < (int)entry->m_VertexCount; ++vertIndex)
            entry->m_Vertices[vertIndex].tag = tag;
    }
} // namespace

// FUN_00405930 (thiscall, RET 8: Instance, bRecurseChildren). No test of the cache or of
// DALib::g_Engine.
void PartCache::MarkHidden(InstanceIndex instance, bool recurseChildren)
{
    const InstanceIndex INVALID = INVALID_INSTANCE_INDEX;

    PartCacheEntry* found = PartCacheFindRecord(this, instance);
    if (found != nullptr)
        found->m_Hidden = 1;

    if (!recurseChildren)
        return;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(instance, 0, INVALID);
    while (child != INVALID)
    {
        found = PartCacheFindRecord(this, child);
        if (found != nullptr)
            found->m_Hidden = 1;
        child = DALib::g_Engine->GetRelatedInstance(instance, 0, child);
    }
}

// FUN_004059d0 (thiscall): from the second record on, a hidden record loses its active flag.
// PartCount (re-read each pass) compared signed.
void PartCache::ClearHiddenActive()
{
    for (int partIndex = 1; partIndex < (int)m_PartCount; ++partIndex)
    {
        PartCacheEntry* entry = m_Entries + partIndex;
        if (entry->m_Hidden != 0)
            entry->m_Active = 0;
    }
}

// FUN_00405a00 (thiscall, RET 0xc: Instance, bRecurseChildren, Tag). Returns whether any
// record matched. No test of the cache, of the vertex array or of DALib::g_Engine.
bool PartCache::ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag)
{
    const InstanceIndex INVALID = INVALID_INSTANCE_INDEX;
    bool foundFlag = false;

    PartCacheEntry* found = PartCacheFindRecord(this, instance);
    if (found != nullptr)
    {
        foundFlag = true;
        PartCacheActivateRecord(found, tag);
    }

    if (!recurseChildren)
        return foundFlag;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(instance, 0, INVALID);
    while (child != INVALID)
    {
        found = PartCacheFindRecord(this, child);
        if (found != nullptr)
        {
            foundFlag = true;
            PartCacheActivateRecord(found, tag);
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, 0, child);
    }
    return foundFlag;
}

// FUN_00405b10 (thiscall on the cache, RET 8: Instance, Tag).
bool PartCache::Build(InstanceIndex instance, unsigned tag)
{
    const InstanceIndex INVALID = INVALID_INSTANCE_INDEX;

    if (instance == INVALID)
        return false;

    IEngine* engine = DALib::g_Engine;

    // FUN_004058e0's body inlined.
    if (this->m_Entries != nullptr)
    {
        unsigned* prefix = reinterpret_cast<unsigned*>(this->m_Entries) - 1;
        unsigned count = *prefix;
        unsigned index = 0;
        for (; index < count; ++index)
            (this->m_Entries + index)->Destroy();
        operator delete(prefix);
    }
    operator delete(m_MergedIndices);
    this->m_Entries = nullptr;
    this->m_PartCount = 0;
    m_TotalIndices = 0;
    m_TotalVertices = 0;
    m_MergedIndices = nullptr;

    // The parts are cached in the instance's identity pose.
    Transform savedTransform;
    const Transform* transformPtr = engine->GetInstanceTransform(instance);
    CopyTransform12(&savedTransform, transformPtr);

    Transform identity;
    TransformSetIdentity(identity);
    engine->SetInstanceMatrix(instance, &identity);
    engine->UpdateInstance(instance, 0, nullptr);

    // Root + children.
    this->m_PartCount = 1;
    InstanceIndex child = engine->GetRelatedInstance(instance, 0, INVALID);
    while (child != INVALID)
    {
        this->m_PartCount += 1;
        child = engine->GetRelatedInstance(instance, 0, child);
    }

    unsigned partCount = this->m_PartCount;
    unsigned* prefix = static_cast<unsigned*>(
        operator new((std::size_t)partCount * sizeof(PartCacheEntry) + 4));
    PartCacheEntry* entries = nullptr;
    if (prefix != nullptr)
    {
        *prefix = partCount;
        entries = reinterpret_cast<PartCacheEntry*>(prefix + 1);
        unsigned index = 0;
        for (; index < partCount; ++index)
            (entries + index)->Construct();
    }

    // No test of the array -- retail writes the root record through it whatever operator new
    // returned.
    this->m_Entries = entries;
    m_TotalVertices = 0;
    m_TotalIndices = 0;

    entries[0].m_Tag = tag;
    entries[0].m_InstanceID = instance;
    entries[0].m_SkipWeightTest = 0;

    Transform worldXform;
    transformPtr = engine->GetInstanceTransform(instance);
    CopyTransform12(&worldXform, transformPtr);

    {
        // EH states 1 and 2: FUN_00526a20 release-and-clear holders, destroyed Mesh first.
        PartComHolder wire;
        if (engine->QueryInstance(entries[0].m_InstanceID, Iids::g_VMeshWire,
                                  reinterpret_cast<void**>(&wire.ptr)) >= 0)
        {
            entries[0].BuildFromWire(static_cast<IVMeshWire*>(wire.ptr), &worldXform);
        }
        else
        {
            PartComHolder mesh;
            if (engine->QueryInstance(entries[0].m_InstanceID, Iids::g_Mesh,
                                      reinterpret_cast<void**>(&mesh.ptr)) >= 0)
                entries[0].BuildFromMeshTwice(static_cast<IMesh*>(mesh.ptr),
                                              &worldXform);
        }
    }

    m_TotalIndices += entries[0].m_IndexCount;
    m_TotalVertices += entries[0].m_VertexCount;

    // No bound against PartCount -- the counting walk above saw the same chain.
    PartCacheEntry* entry = entries + 1;
    child = engine->GetRelatedInstance(instance, 0, INVALID);
    while (child != INVALID)
    {
        entry->m_Tag = tag;
        entry->m_InstanceID = child;
        entry->m_SkipWeightTest = 0;

        transformPtr = engine->GetInstanceTransform(child);
        CopyTransform12(&worldXform, transformPtr);

        {
            PartComHolder wire;
            if (engine->QueryInstance(entry->m_InstanceID, Iids::g_VMeshWire,
                                      reinterpret_cast<void**>(&wire.ptr)) >= 0)
            {
                entry->BuildFromWire(static_cast<IVMeshWire*>(wire.ptr), &worldXform);
            }
            else
            {
                PartComHolder mesh;
                if (engine->QueryInstance(entry->m_InstanceID, Iids::g_Mesh,
                                          reinterpret_cast<void**>(&mesh.ptr)) >= 0)
                    entry->BuildFromMeshTwice(static_cast<IMesh*>(mesh.ptr),
                                              &worldXform);
            }
        }

        m_TotalIndices += entry->m_IndexCount;
        m_TotalVertices += entry->m_VertexCount;

        entry += 1;
        child = engine->GetRelatedInstance(instance, 0, child);
    }

    engine->SetInstanceMatrix(instance, &savedTransform);
    engine->UpdateInstance(instance, 0, nullptr);

    // A SIGNED compare against 16000 indices.
    if ((int)m_TotalIndices > 0x3E80)
    {
        g_Fdump(FDUMP_TRACE1,
              "%s(%d) : TRACE_1:General:%s",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\cached_wire.cpp",
              0xE0,
              "way too many indicies in the wireframe object");
        Clear();
        return false;
    }

    m_MergedIndices = static_cast<unsigned short*>(
        operator new((std::size_t)m_TotalIndices * 2));
    return true;
}

// Helpers local to this file.
namespace
{
    // DAT_005c7608 / DAT_005c7628 / DAT_005c7640: {render state, value} pairs ended by state 0.
    unsigned long const g_PartDrawStatesOff[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                                D3DRS_ALPHABLENDENABLE, 0, 0};
    unsigned long const g_PartDrawColourVertexOn[] = {D3DRS_COLORVERTEX, 1,
                                                     D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1,
                                                     0};
    unsigned long const g_PartDrawColourVertexOff[] = {D3DRS_COLORVERTEX, 0, 0};
    // DAT_005c7650: {texture stage state, value} pairs for stage 0, ended by type 0.
    unsigned long const g_PartDrawStage0[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                             D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                             D3DTSS_COLORARG2, D3DTA_CURRENT,
                                             D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                             D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                             D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // FUN_00406510's loops: the first pair's state is an immediate, then [cursor + 8] until 0.
    void PartDrawApplyStates(IRenderPipeline* pipeline, unsigned long const* table)
    {
        unsigned long state = table[0];
        unsigned long const* cursor = table;
        while (state != 0)
        {
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, (int)cursor[1]);
            state = cursor[2];
            cursor += 2;
        }
    }
} // namespace

void PartCache::Draw(ICamera* camera, Transform const* xform)
{
    // FUN_00406510.
    PartDrawApplyStates(DALib::g_Pipeline, g_PartDrawStatesOff);
    DALib::g_Pipeline->SetTextureStageTexture(0, nullptr);
    PartDrawApplyStates(DALib::g_Pipeline, g_PartDrawColourVertexOn);
    if (m_TotalVertices == 0)
    {
        return;
    }

    // The result of the lock is not tested. Only the source-block fields below are ever written
    // (retail's normal and texcoord streams stay as the stack left them).
    RpVertexSrcDesc source;
    source.flags = RP_VERTEX_SRC_INTERLEAVED;
    source.position.byteSize = 0xc;
    source.position.stride = 0x10;
    source.position.indexArray = nullptr;
    source.diffuse.byteSize = 4;
    source.diffuse.stride = 0x10;
    source.diffuse.indexArray = nullptr;
    source.srcFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    unsigned indexTotal = 0;
    VertexMemoryLock lockOut; // vertex buffer, FVF, base vertex, memory
    DALib::g_VertexBuffer->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE, m_TotalVertices, &lockOut);

    // The stride of the locked FVF.
    unsigned const fvf = (unsigned)lockOut.listing.fvf;
    int positionBytes = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
    {
        positionBytes = 0x1c;
    }
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
    {
        positionBytes = 0x10;
    }
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
    {
        positionBytes = 0xc;
    }
    int normalBytes = 0;
    if ((fvf & D3DFVF_NORMAL) != 0)
    {
        normalBytes = 0xc;
    }
    int colourBytes = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
    {
        colourBytes = 4;
    }
    if ((fvf & D3DFVF_SPECULAR) != 0)
    {
        colourBytes += 4;
    }
    int const stride = FvfTexcoordBlockBytes(fvf) + colourBytes + normalBytes + positionBytes;

    // Every active part's indices rebased by the vertices already placed (a 16-bit add).
    unsigned vertexTotal = 0;
    PartCacheEntry* entry = m_Entries;
    for (int partIndex = 0; partIndex < (int)m_PartCount; ++partIndex, ++entry)
    {
        if (entry->m_Active == 0)
        {
            continue;
        }
        unsigned short* merged = m_MergedIndices + indexTotal;
        for (int index = 0; index < (int)entry->m_IndexCount; ++index)
        {
            merged[index] = (unsigned short)(
                entry->m_Indices[index] + (unsigned short)vertexTotal);
        }
        indexTotal += entry->m_IndexCount;

        source.position.base = reinterpret_cast<unsigned char const*>(entry->m_Vertices);
        source.position.count = entry->m_VertexCount;
        source.diffuse.base = reinterpret_cast<unsigned char const*>(entry->m_Vertices) + 0xc;
        source.diffuse.count = entry->m_VertexCount;
        source.srcCount = entry->m_VertexCount;
        unsigned char* const dest =
            (unsigned char*)lockOut.vertices + stride * (int)vertexTotal;
        DALib::g_VertexBuffer->CopyVertexData(
            dest, lockOut.listing.fvf, &source, 0, entry->m_VertexCount);
        vertexTotal += entry->m_VertexCount;
    }
    DALib::g_VertexBuffer->UnlockVertexMemory(&lockOut);

    unsigned long const* stage = g_PartDrawStage0;
    unsigned long type = stage[0];
    while (type != 0)
    {
        DALib::g_Pipeline->SetTextureStageState(0, (int)type, (int)stage[1]);
        type = stage[2];
        stage += 2;
    }

    // Pipeline state 7 (seeded 1 before the query) picks one combined modelview or a separate
    // world and view.
    int combined = 1;
    DALib::g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &combined);
    if (combined != 0)
    {
        Transform const* const view =
            camera->GetViewTransform();
        Transform product;
        PartCacheMath()->MulTransform(product, *view, *xform);
        Transform modelview = product;
        DALib::g_Pipeline->SetModelview(&modelview);
    }
    else
    {
        DALib::g_Pipeline->SetWorld(xform);
        DALib::g_Pipeline->SetView(camera->GetViewTransform());
    }

    // D3DPT_LINELIST over everything placed above.
    DALib::g_Pipeline->DrawIndexedPrimitiveVB(2, lockOut.listing.vertexBuffer,
                                            (unsigned)lockOut.listing.baseVertex, vertexTotal,
                                            m_MergedIndices, indexTotal, 0);
    PartDrawApplyStates(DALib::g_Pipeline, g_PartDrawColourVertexOff);
}

// FUN_00402580
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved)
{
    int largestMax = 0;
    if (instance == INVALID_INSTANCE_INDEX)
        return 0;

    if (saved != nullptr)
    {
        int current = 0;
        if (DALib::g_Renderer->GetInstanceCurrentLOD(instance, &current) >= 0)
            (*saved)[instance] = current;
    }

    int lodCount = 0;
    DALib::g_Renderer->GetInstanceLODCount(instance, &lodCount);
    int maxIndex = 0;
    if (lodCount > 0)
        maxIndex = lodCount - 1;
    int lod = preferredLOD;
    if (preferredLOD > maxIndex)
        lod = maxIndex;
    DALib::g_Renderer->SetInstanceLOD(instance, lod);
    if (maxIndex > 0)
        largestMax = maxIndex;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(instance, 0, -1);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (saved != nullptr)
        {
            int current = 0;
            if (DALib::g_Renderer->GetInstanceCurrentLOD(child, &current) >= 0)
                (*saved)[child] = current;
        }

        int childCount = 0;
        DALib::g_Renderer->GetInstanceLODCount(child, &childCount);
        int childMax = 0;
        if (childCount > 0)
            childMax = childCount - 1;
        // Retail quirk: the child clamp is max index + 1, not max index.
        int childLOD = preferredLOD;
        if (preferredLOD > childMax + 1)
            childLOD = childMax + 1;
        DALib::g_Renderer->SetInstanceLOD(child, childLOD);
        if (childMax > largestMax)
            largestMax = childMax;

        child = DALib::g_Engine->GetRelatedInstance(instance, 0, child);
    }
    return largestMax;
}

// FUN_00402720
void ApplyRendererDetailQueue(InstanceIndex /*UnusedInstance*/, RendererLODMap const* saved)
{
    for (RendererLODMap::const_iterator it = saved->begin(); it != saved->end(); ++it)
    {
        const InstanceIndex inst = it->first;
        int detailIndex = it->second;

        int lodCount = 0;
        DALib::g_Renderer->GetInstanceLODCount(inst, &lodCount);
        int maxIndex = 0;
        if (lodCount > 0)
            maxIndex = lodCount - 1;
        if (detailIndex > maxIndex)
            detailIndex = maxIndex;

        DALib::g_Renderer->SetInstanceLOD(inst, detailIndex);
    }
}
