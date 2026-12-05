// The 2D screen-quad batcher: records quads per material, flushes them through pooled vertex
// buffers, and draws the big-image tiles and text quads of the interface.
//
// The batching scheme and the retail state it mirrors are described in ScreenQuadState.h.
//
// Retail: freelancer.exe, the screen-quad cluster (00402d30..004032a0).

#include "ScreenQuadState.h"
#include "Port/BitCast.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"            // DACOM_CRC::GetCRC32
#include "Core/RenderMgr.h"        // g_RenderSurfaceWidth / g_RenderSurfaceHeight (DAT_00610850 / 854)
#include "Render/IRenderPipeline.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"  // Win3DPushProjection / Win3DSetOrtho2D / Win3DPopProjection
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <new>
#include <utility>
#include <windows.h>

// DAT_006101d8 -- the default texture frame {no texture, u0 0, v0 0, u1 1, v1 1} (.data, never
// written); see the header.
unsigned long const g_ScreenQuadDefaultFrame[5] = {0u, 0u, 0u, 0x3f800000u, 0x3f800000u};

// Types and helpers local to this file.
namespace
{
    static const unsigned SCREEN_QUAD_FVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

    // FVF 0x1C4 vertex — FUN_004042c0 expand shape (8 dwords / 0x20).
    struct ScreenQuadGPUVert
    {
        float x;
        float y;
        float z;
        float rhw;
        unsigned color;
        unsigned specular;
        float u;
        float v;
    };

    // Retail material node — exactly 0x28 (FUN_00403160 / FUN_00402ed0).
    // +0x08/+0x0c/+0x10 = AABB record buffer (stride 0x2C); +0x14/+0x18/+0x1c =
    // rotated FVF verts (stride 0x20); +0x20 texture key; +0x24 blend.
    struct ScreenQuadBatchNode
    {
        ScreenQuadBatchNode* m_Next;        // +0x00
        ScreenQuadBatchNode* m_Prev;        // +0x04
        ScreenQuadRecord* m_Records;        // +0x08
        int m_RecordCount;                   // +0x0c
        int m_RecordCapacity;                // +0x10
        ScreenQuadGPUVert* m_RotatedVerts;  // +0x14
        int m_RotVertCount;                  // +0x18
        int m_RotVertCapacity;               // +0x1c
        void* m_TextureHandle;               // +0x20
        int m_BlendMode;                     // +0x24

        // FUN_00403160 -- every dword zeroed, then +0xc and +0x18 zeroed again.
        void Init();
        // FUN_004031e0 -- the two buffers freed; the fields are not cleared.
        void ReleaseBuffers();
        // FUN_004042c0 (RET 0x10) -- draw the node's records and rotated vertices.
        void Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm, IRPIndexBuffer* ib,
                   IRPDraw* draw);
    };
    static_assert(sizeof(ScreenQuadBatchNode) == 0x28, "batch node 0x28");

    // DAT_00616498 batch container (map value body). Free list at +0x00,
    // live list at +0x0c, current at +0x18, 5-dword material key at +0x1c.
    struct ScreenQuadBatchContainer
    {
        ScreenQuadBatchNode* m_FreeHead; // +0x00
        ScreenQuadBatchNode* m_FreeTail; // +0x04
        int m_FreeCount;                  // +0x08
        ScreenQuadBatchNode* m_LiveHead; // +0x0c
        ScreenQuadBatchNode* m_LiveTail; // +0x10
        int m_LiveCount;                  // +0x14
        ScreenQuadBatchNode* m_Current;  // +0x18
        unsigned m_MatKey[5];             // +0x1c..+0x2c (key[0]=tex; [1..4]=UV floats)
        int m_Sentinel;                   // +0x30 = -1

        // FUN_00403200 -- live nodes moved to the free list, then every free node freed.
        void Destroy();
        // FUN_004045d0 (RET 0xc) -- take Frame as the key and make a node of its texture
        // current (found among the live nodes when Find, else a new one).
        ScreenQuadBatchNode* BeginBatch(unsigned long const* frame, int blendMode, bool find);
    };

    // DAT_00616498 -- the container of the current material key inside the map DAT_00616478
    // (defined below, after the container destructor), or null.
    ScreenQuadBatchContainer* g_ActiveContainer = nullptr;

    // DAT_00616474 — FUN_00402d30 material-list key; change nulls DAT_00616498.
    unsigned long g_MaterialListKey = 0;
    // DAT_00616490 — default key restored by FUN_00402d50 / FUN_00403ea0 epilogue.
    unsigned long g_MaterialListKeyDefault = 0;

    // DAT_00616494 — lazy 3DMathEngine (FUN_005b73e0 CreateInstance "3DMathEngine").
    CI3DMathEngine* g_ScreenQuadMath = nullptr;


    CI3DMathEngine* AcquireScreenQuadMath()
    {
        // FUN_005b73e0 → CreateInstance("3DMathEngine"); cached as DAT_00616494.
        if (g_ScreenQuadMath == nullptr)
            g_ScreenQuadMath = Acquire3DMathEngine();
        return g_ScreenQuadMath;
    }

    // FUN_00403160 (thiscall on the node) -- every dword zeroed, then +0xc and +0x18 zeroed
    // again. No null check in retail.
    void ScreenQuadBatchNode::Init()
    {
        m_Next = nullptr;
        m_Prev = nullptr;
        m_Records = nullptr;
        m_RecordCount = 0;
        m_RecordCapacity = 0;
        m_RotatedVerts = nullptr;
        m_RotVertCount = 0;
        m_RotVertCapacity = 0;
        m_TextureHandle = nullptr;
        m_BlendMode = 0;
        m_RecordCount = 0;
        m_RotVertCount = 0;
    }

    // FUN_004031e0 (thiscall on the node) -- the fields are not cleared (the sole caller
    // FUN_00403190 frees the node next). No null check in retail.
    void ScreenQuadBatchNode::ReleaseBuffers()
    {
        operator delete(m_RotatedVerts);
        operator delete(m_Records);
    }

    // FUN_00402ed0 (thiscall on the free list at container+0) -- the free head, or a new node
    // zeroed as FUN_00403160; a failed new returns 0 (the VC6 operator new returns null, hence
    // nothrow here).
    ScreenQuadBatchNode* AllocBatchNode(ScreenQuadBatchContainer* pool)
    {
        ScreenQuadBatchNode* node = pool->m_FreeHead;
        if (node == nullptr)
        {
            node = static_cast<ScreenQuadBatchNode*>(operator new(0x28u, std::nothrow));
            if (node == nullptr)
                return nullptr;
            node->Init();
            return node;
        }
        if (node->m_Prev == nullptr)
            pool->m_FreeHead = node->m_Next;
        else
            node->m_Prev->m_Next = node->m_Next;
        if (node->m_Next == nullptr)
            pool->m_FreeTail = node->m_Prev;
        else
            node->m_Next->m_Prev = node->m_Prev;
        pool->m_FreeCount -= 1;
        return node;
    }

    // FUN_00404580 (thiscall on the free list at container+0, RET 4) -- a null node is ignored
    // (the only check retail makes).
    void SpliceOntoFreeList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        if (node == nullptr)
            return;
        ScreenQuadBatchNode* oldTail = pool->m_FreeTail;
        pool->m_FreeTail = node;
        if (oldTail == nullptr)
        {
            pool->m_FreeHead = node;
            node->m_Next = nullptr;
            node->m_Prev = nullptr;
        }
        else
        {
            oldTail->m_Next = node;
            node->m_Next = nullptr;
            node->m_Prev = oldTail;
        }
        pool->m_FreeCount += 1;
    }

    // FUN_00404d90 (thiscall on a {head, tail, count} list, RET 4; here the live list at
    // container+0xc). No null checks in retail.
    void UnlinkFromLiveList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        if (node->m_Prev == nullptr)
            pool->m_LiveHead = node->m_Next;
        else
            node->m_Prev->m_Next = node->m_Next;
        if (node->m_Next == nullptr)
            pool->m_LiveTail = node->m_Prev;
        else
            node->m_Next->m_Prev = node->m_Prev;
        pool->m_LiveCount -= 1;
    }

    // FUN_00403190 (thiscall on the free list). No null check in retail.
    void DestroyFreeList(ScreenQuadBatchContainer* pool)
    {
        while (pool->m_FreeHead != nullptr)
        {
            ScreenQuadBatchNode* node = pool->m_FreeHead;
            if (node->m_Prev == nullptr)
                pool->m_FreeHead = node->m_Next;
            else
                node->m_Prev->m_Next = node->m_Next;
            if (node->m_Next == nullptr)
                pool->m_FreeTail = node->m_Prev;
            else
                node->m_Next->m_Prev = node->m_Prev;
            pool->m_FreeCount -= 1;
            node->ReleaseBuffers();
            operator delete(node);
        }
    }

    // FUN_00403200 (thiscall on the container) -- live nodes moved to the free list (inline
    // FUN_00404d90 / FUN_00404580), then every free node freed. No null check, and +0x18 is
    // left as it is.
    void ScreenQuadBatchContainer::Destroy()
    {
        while (m_LiveHead != nullptr)
        {
            ScreenQuadBatchNode* node = m_LiveHead;
            UnlinkFromLiveList(this, node);
            SpliceOntoFreeList(this, node);
        }
        while (m_FreeHead != nullptr)
        {
            ScreenQuadBatchNode* node = m_FreeHead;
            if (node->m_Prev == nullptr)
                m_FreeHead = node->m_Next;
            else
                node->m_Prev->m_Next = node->m_Next;
            if (node->m_Next == nullptr)
                m_FreeTail = node->m_Prev;
            else
                node->m_Next->m_Prev = node->m_Prev;
            m_FreeCount -= 1;
            operator delete(node->m_RotatedVerts);
            operator delete(node->m_Records);
            operator delete(node);
        }
    }

    // The value of one DAT_00616478 map node: the container at node+0x10. Its destructor is the
    // map's value destructor FUN_00405820 = FUN_004032a0. Retail inserts a copy of a temporary
    // (FUN_004045b0 / the inline copy in FUN_00402f40); constructing the entry in place gives the
    // same value. The key words +0x1c..+0x2c of that temporary are never initialised in retail;
    // every insert path overwrites them from DAT_006101d8 before they are read.
    struct ScreenQuadBatchEntry
    {
        ScreenQuadBatchContainer container;

        ScreenQuadBatchEntry()
        {
            container.m_FreeHead = nullptr;
            container.m_FreeTail = nullptr;
            container.m_FreeCount = 0;
            container.m_LiveHead = nullptr;
            container.m_LiveTail = nullptr;
            container.m_LiveCount = 0;
            container.m_Current = nullptr;
            for (int index = 0; index < 5; ++index)
                container.m_MatKey[index] = 0;
            container.m_Sentinel = -1;
        }

        ~ScreenQuadBatchEntry()
        {
            container.Destroy();
        }

        ScreenQuadBatchEntry(ScreenQuadBatchEntry const&) = delete;
        ScreenQuadBatchEntry& operator=(ScreenQuadBatchEntry const&) = delete;
    };

    // FUN_004032a0 -- FUN_00403200's body on the container at this + 4 (the map node's value).
    void DestroyBatchContainerEmbedded(
        std::pair<unsigned long const, ScreenQuadBatchEntry>* owner)
    {
        ScreenQuadBatchContainer* pool = &owner->second.container;
        pool->Destroy();
    }

    // DAT_00616478 -- std::map<material-list key, container> (head DAT_0061647c, size
    // DAT_00616488). Static init LAB_00402c10 / atexit LAB_00402c40.
    std::map<unsigned long, ScreenQuadBatchEntry> g_BatchMap;


    // FUN_00404d50 as the insert paths use it (the live list at container+0xc, before node 0):
    // Node goes to the live tail.
    void AppendToLiveList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        ScreenQuadBatchNode* const oldTail = pool->m_LiveTail;
        pool->m_LiveTail = node;
        if (oldTail == nullptr)
            pool->m_LiveHead = node;
        else
            oldTail->m_Next = node;
        node->m_Next = nullptr;
        node->m_Prev = oldTail;
        pool->m_LiveCount += 1;
    }

    // FUN_004045d0 (thiscall on a container, RET 0xc: frame, blend, bFind) -- the body
    // FUN_00402e30 inlines after FUN_00402f40.
    ScreenQuadBatchNode* ScreenQuadBatchContainer::BeginBatch(unsigned long const* frame,
                                                              int blendMode, bool find)
    {
        for (int index = 0; index < 5; ++index)
            m_MatKey[index] = (unsigned)frame[index];
        void* const texture = reinterpret_cast<void*>((uintptr_t)m_MatKey[0]);
        if (m_Current != nullptr && m_Current->m_TextureHandle != texture)
        {
            if (!find)
            {
                m_Current = nullptr;
            }
            else
            {
                m_Current = m_LiveHead;
                while (m_Current != nullptr && m_Current->m_TextureHandle != texture)
                    m_Current = m_Current->m_Next;
            }
        }
        if (m_Current != nullptr)
            return m_Current;

        ScreenQuadBatchNode* const node = AllocBatchNode(this);
        m_Current = node;
        AppendToLiveList(this, node);
        node->m_TextureHandle = texture;
        node->m_BlendMode = blendMode;
        node->m_RecordCount = 0;
        node->m_RotVertCount = 0;
        return m_Current;
    }

    // FUN_00402f40 -- DAT_00616498, found or inserted.
    ScreenQuadBatchContainer* EnsureBatchContainer()
    {
        if (g_ActiveContainer != nullptr)
            return g_ActiveContainer;

        // FUN_00404f20; an existing entry for the key is left untouched.
        std::pair<std::map<unsigned long, ScreenQuadBatchEntry>::iterator, bool> const inserted =
            g_BatchMap.try_emplace(g_MaterialListKey);
        ScreenQuadBatchContainer* const c = &inserted.first->second.container;
        g_ActiveContainer = c;
        if (!inserted.second)
            return c;

        // A new entry takes the default frame as its key.
        for (int index = 0; index < 5; ++index)
            c->m_MatKey[index] = (unsigned)g_ScreenQuadDefaultFrame[index];
        void* const texture = reinterpret_cast<void*>((uintptr_t)c->m_MatKey[0]);

        // FUN_004045d0's search inlined (a new entry has no nodes).
        if (c->m_Current != nullptr && c->m_Current->m_TextureHandle != texture)
        {
            c->m_Current = c->m_LiveHead;
            while (c->m_Current != nullptr && c->m_Current->m_TextureHandle != texture)
                c->m_Current = c->m_Current->m_Next;
        }

        if (c->m_Current != nullptr)
            return c;

        ScreenQuadBatchNode* const node = AllocBatchNode(c);
        c->m_Current = node;
        AppendToLiveList(c, node);
        node->m_TextureHandle = texture;
        node->m_BlendMode = 0;
        node->m_RecordCount = 0;
        node->m_RotVertCount = 0;
        return c;
    }

    // The container's UV rect, key words +0x20..+0x2c, read as dwords (FUN_004034a0,
    // FUN_004038f0). The container always exists when these are read (FUN_00402f40 never
    // returns null).
    float BatchU0(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->m_MatKey[1]);
    }
    float BatchV0(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->m_MatKey[2]);
    }
    float BatchU1(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->m_MatKey[3]);
    }
    float BatchV1(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->m_MatKey[4]);
    }
    // The record append retail inlines (FUN_004038f0, FUN_004034a0, LAB_004137a0). The capacity
    // compare is signed.
    void AppendRecordToNode(ScreenQuadBatchNode* node, ScreenQuadRecord const& record)
    {
        int const count = node->m_RecordCount;
        node->m_RecordCount = count + 1;
        if (count + 1 > node->m_RecordCapacity)
        {
            node->m_RecordCapacity = count + 1 + 0x20;
            ScreenQuadRecord* const grown = static_cast<ScreenQuadRecord*>(
                operator new((size_t)node->m_RecordCapacity * 0x2c));
            if (node->m_Records != nullptr)
                memcpy(grown, node->m_Records, (size_t)count * 0x2c);
            operator delete(node->m_Records);
            node->m_Records = grown;
        }
        node->m_Records[count] = record;
    }

    // One FVF 0x1c4 vertex of an axis-aligned record, as FUN_004042c0 writes it: Z = +0x10,
    // RHW = +0x14, the colour dword +0x28 copied raw, specular 0.
    void WriteRecordVertex(ScreenQuadGPUVert* out, ScreenQuadRecord const& rec, float x, float y,
                           float u, float v)
    {
        out->x = x;
        out->y = y;
        out->z = rec.depthA;
        out->rhw = rec.depthB;
        out->color = rec.colorBits;
        out->specular = 0;
        out->u = u;
        out->v = v;
    }

    // FUN_004042c0 (thiscall on a node, RET 0x10: pipeline, vertex-buffer manager, index buffer,
    // draw). No argument is null-checked in retail.
    void ScreenQuadBatchNode::Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm,
                                    IRPIndexBuffer* ib, IRPDraw* draw)
    {
        pipe->SetTextureStageTexture(0, m_TextureHandle);

        // Any other blend mode leaves the blend factors alone.
        int const mode = m_BlendMode;
        if (mode == 1)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        }
        else if (mode == 2)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        }
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, (mode != 0) ? 1 : 0);

        unsigned int const vertexCount =
            (unsigned int)(m_RotVertCount + m_RecordCount * 4);
        if (vertexCount != 0)
        {
            VertexMemoryLock lock;
            if (vbm->LockVertexMemory(SCREEN_QUAD_FVF, vertexCount, &lock) >= 0)
            {
                // The record count is re-read every pass.
                ScreenQuadGPUVert* dst =
                    static_cast<ScreenQuadGPUVert*>(lock.vertices);
                for (int index = 0; index < m_RecordCount; ++index)
                {
                    ScreenQuadRecord const& rec = m_Records[index];
                    WriteRecordVertex(dst + 0, rec, rec.x0, rec.y0, rec.u0, rec.v0);
                    WriteRecordVertex(dst + 1, rec, rec.x0, rec.y1, rec.u0, rec.v1);
                    WriteRecordVertex(dst + 2, rec, rec.x1, rec.y1, rec.u1, rec.v1);
                    WriteRecordVertex(dst + 3, rec, rec.x1, rec.y0, rec.u1, rec.v0);
                    dst += 4;
                }

                // The rotated vertices follow the records.
                memcpy(dst, m_RotatedVerts,
                       (size_t)m_RotVertCount * sizeof(ScreenQuadGPUVert));

                vbm->UnlockVertexMemory(&lock);

                // Six indices per quad from the index buffer's scratch (-1).
                unsigned int const quadCount = vertexCount >> 2;
                unsigned int const indexCount = quadCount * 6;
                void* const scratchIB = reinterpret_cast<void*>((intptr_t)(-1));
                unsigned int indexOffset = 0;
                void* indices = nullptr;
                if (ib->LockIB(scratchIB, &indexOffset, &indices, indexCount) >= 0)
                {
                    unsigned short* out = static_cast<unsigned short*>(indices);
                    unsigned int base = 0;
                    for (unsigned int quad = 0; quad < quadCount; ++quad)
                    {
                        out[0] = (unsigned short)base;
                        out[1] = (unsigned short)(base + 1);
                        out[2] = (unsigned short)(base + 2);
                        out[3] = (unsigned short)base;
                        out[4] = (unsigned short)(base + 2);
                        out[5] = (unsigned short)(base + 3);
                        out += 6;
                        base += 4;
                    }

                    ib->UnlockIB(scratchIB);
                    if (ib->SelectIB(scratchIB, (unsigned int)lock.listing.baseVertex, 0, 0) >= 0)
                        draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, vertexCount, indexOffset, indexCount);
                }
            }
        }

        // ALPHABLENDENABLE off on every path.
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    }

    // FUN_00403ea0's drain loop (inlined twice): FUN_004042c0 runs with the DALib globals (not
    // the caller's pipeline); the freed nodes keep their counts.
    void FlushContainer(ScreenQuadBatchContainer* c)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        IVertexBufferManager* const vbm = DALib::g_VertexBuffer;
        IRPIndexBuffer* const ib = DALib::g_RPIndexBuffer;
        IRPDraw* const draw = DALib::g_RPDraw;
        while (c->m_LiveHead != nullptr)
        {
            ScreenQuadBatchNode* const node = c->m_LiveHead;
            if (node->m_RotVertCount + node->m_RecordCount * 4 != 0)
                node->Flush(pipe, vbm, ib, draw);
            UnlinkFromLiveList(c, node);
            SpliceOntoFreeList(c, node);
        }
        c->m_Current = nullptr;
    }

} // namespace

ScreenQuadRenderStateSaver::ScreenQuadRenderStateSaver(IRenderPipeline* inPipe, int inState,
                                                         int value)
    : pipe(inPipe), state(inState), saved(0)
{
    pipe->GetRenderState((D3DRENDERSTATETYPE)state, &saved);
    pipe->SetRenderState((D3DRENDERSTATETYPE)state, value);
}

ScreenQuadRenderStateSaver::~ScreenQuadRenderStateSaver()
{
    // FUN_00405840 (inlined at most sites).
    pipe->SetRenderState((D3DRENDERSTATETYPE)state, saved);
}

int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span)
{
    // FUN_00404670 (cdecl). No guard on Span: retail divides by it as given. Every compare's
    // unordered outcome is retail's (NaN edges pass both rejection tests).
    if (*edge1 < lo)
        return 0;
    if ((double)(*edge0) >= (double)hi)
        return 0;
    int result = 1;
    // The delta stays on the FPU.
    double const deltaLo = (double)lo - (double)(*edge0);
    if (deltaLo > 0.0)
    {
        result = -1;
        *edge0 = (float)(deltaLo + (double)(*edge0));
        *attr0 = (float)(
            ((double)(*attr1) - (double)(*attr0)) *
                (deltaLo / (double)span) +
            (double)(*attr0));
    }
    double const deltaHi = (double)hi - (double)(*edge1);
    if (!(deltaHi < 0.0))
        return result;
    // Uses the Attr0 written above.
    *edge1 = (float)(deltaHi + (double)(*edge1));
    *attr1 = (float)(
        ((double)(*attr1) - (double)(*attr0)) *
            (deltaHi / (double)span) +
        (double)(*attr1));
    return -1;
}

void ScreenQuadSetMaterialKey(unsigned long key)
{
    // FUN_00402d30. The previous key's container keeps its queued nodes in the map until a
    // flush names that key.
    if (g_MaterialListKey != key)
    {
        g_MaterialListKey = key;
        g_ActiveContainer = nullptr;
    }
}

// FUN_00402d50 (sole caller the font shutdown FUN_004174a0). Retail bug kept: with the default
// key already current, DAT_00616498 is left pointing into the freed node when it was set.
void ScreenQuadResetDrawBatchCache()
{
    g_BatchMap.clear();
    if (g_MaterialListKey != g_MaterialListKeyDefault)
    {
        g_MaterialListKey = g_MaterialListKeyDefault;
        g_ActiveContainer = nullptr;
    }
}

// Helpers local to this file.
namespace
{
    // One of FUN_004038f0's two quads (bulb, glow): nothing unless the horizontal radius is
    // above 1 (unordered skips) and the three colour bytes sum (unsigned) above 1. The colour
    // is 0xFFrrggbb from the components' low bytes.
    void EnqueueFlareQuad(ScreenQuadBatchContainer* c, int const* rect, float const* color,
                          float radiusX, float radiusY, float screenX, float screenY,
                          float depthA, float invDepth)
    {
        if (!(radiusX > 1.0f))
            return;
        unsigned int const r = (unsigned int)(
            (int)((double)color[0] * (double)255.0f));
        unsigned int const g = (unsigned int)(
            (int)((double)color[1] * (double)255.0f));
        unsigned int const b = (unsigned int)(
            (int)((double)color[2] * (double)255.0f));
        if (b + g + r <= 1)
            return;
        unsigned int const packed = (((r | 0xffffff00) << 8 | (g & 0xff)) << 8) | (b & 0xff);

        float x0 = (float)((double)screenX - radiusX);
        float x1 = (float)((double)screenX + radiusX);
        float y0 = (float)((double)screenY - radiusY);
        float y1 = (float)((double)screenY + radiusY);
        float u0 = BatchU0(c);
        float v0 = BatchV0(c);
        float u1 = BatchU1(c);
        float v1 = BatchV1(c);
        if (ScreenQuadClip1D(&x0, &x1, &u0, &u1, (float)rect[0],
                             (float)rect[2], radiusX + radiusX) == 0)
            return;
        if (ScreenQuadClip1D(&y0, &y1, &v0, &v1, (float)rect[1],
                             (float)rect[3], radiusY + radiusY) == 0)
            return;

        ScreenQuadRecord rec;
        rec.x0 = x0;
        rec.y0 = y0;
        rec.x1 = x1;
        rec.y1 = y1;
        rec.depthA = depthA;
        rec.depthB = invDepth;
        rec.u0 = u0;
        rec.v0 = v0;
        rec.u1 = u1;
        rec.v1 = v1;
        rec.colorBits = packed;
        AppendRecordToNode(c->m_Current, rec);
    }
} // namespace

unsigned char ScreenQuadEnqueueFlare(ICamera* cam, float const* position, ColorRGB const* bulbColor,
                                     ColorRGB const* glowColor, float bulbSize, float glowSize)
{
    // FUN_004038f0 (cdecl). Sole caller FUN_004fdda0. No argument is null-checked in retail.
    const float* const view = reinterpret_cast<const float*>(cam->GetViewTransform());
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *reinterpret_cast<Transform const*>(view),
                         *reinterpret_cast<Vector const*>(position));

    // Depth z - z * 0.001 (double DAT_005c75f8), stored as a float; only in front of the near
    // plane (unordered continues).
    float const depth = (float)((double)camSpace.z -
                                           (double)camSpace.z * 0.001);
    if ((double)depth - (double)cam->GetZNear() >= 0.0)
        return 0;

    // DAT_005c7500 = -1. Each screen scale goes through a float temporary, in retail's call
    // order (slot 11, 8, 12, 8).
    float const invDepth = (float)(-1.0 / (double)depth);
    float const xScaleOverNear = (float)cam->GetXScaleOverNear();
    float const scaleX =
        (float)((double)cam->GetZNear() * xScaleOverNear);
    float const yScaleOverNear = (float)cam->GetYScaleOverNear();
    float const scaleY =
        (float)((double)cam->GetZNear() * yScaleOverNear);

    // Horizontal radii keep their sign, vertical ones are made positive.
    double const perDepthX = (double)scaleX * (double)invDepth;
    double const perDepthY = (double)scaleY * (double)invDepth;
    double const bulbRadiusXOnFpu = (double)bulbSize * perDepthX;
    float const bulbRadiusX = (float)bulbRadiusXOnFpu;
    float const bulbRadiusY =
        (float)std::fabs((double)bulbSize * perDepthY);
    float const glowRadiusX = (float)(perDepthX * (double)glowSize);
    float const glowRadiusY =
        (float)std::fabs(perDepthY * (double)glowSize);

    // Culled when both horizontal radii are below 1 (DAT_005c75dc; unordered continues). The
    // bulb one is compared unrounded, off the FPU.
    if (bulbRadiusXOnFpu < 1.0 && (double)glowRadiusX < 1.0)
        return 0;

    // DAT_005c75e0 = 0.5f.
    int const* const rect = cam->GetViewport();
    double const halfSpanX = (double)(rect[2] - rect[0]) * (double)0.5f;
    float const screenX = (float)(
        (halfSpanX + (double)camSpace.x * scaleX * invDepth) +
        (double)rect[0]);
    double const halfSpanY = (double)(rect[3] - rect[1]) * (double)0.5f;
    float const screenY = (float)(
        (halfSpanY + (double)camSpace.y * scaleY * invDepth) +
        (double)rect[1]);

    float const depthA = (float)(
        1.0 - (double)cam->GetZNear() * (double)invDepth);

    // FUN_00402f40, once for both quads.
    ScreenQuadBatchContainer* const c = EnsureBatchContainer();

    EnqueueFlareQuad(c, rect, &bulbColor->r, bulbRadiusX, bulbRadiusY, screenX, screenY, depthA,
                     invDepth);
    EnqueueFlareQuad(c, rect, &glowColor->r, glowRadiusX, glowRadiusY, screenX, screenY, depthA,
                     invDepth);

    // 1 on every path past the near and size culls.
    return 1;
}

void ScreenQuadBeginBatchFrame(unsigned long const* frame, int blendMode, bool find)
{
    // FUN_00402e30 = FUN_00402f40, then the body FUN_004045d0 has as a container method.
    EnsureBatchContainer()->BeginBatch(frame, blendMode, find);
}

void ScreenQuadAppendRecord(ScreenQuadRecord const& record)
{
    // See the header: the node FUN_00402e30 returned is the container's current node.
    AppendRecordToNode(EnsureBatchContainer()->m_Current, record);
}

void ScreenQuadEnqueueIcon(ICamera* cam, float const* position, unsigned long argb, float size,
                           float angle, int /*Unused*/)
{
    // FUN_004034a0. Retail's FUN_00403350 writes into stack and reused argument slots.
    float screenX = 0.0f;
    float screenY = 0.0f;
    float halfW = 0.0f;
    float halfH = 0.0f;
    float invDepth = 0.0f;
    if (!ScreenQuadProjectObjectExtent(cam, position, size, &screenX, &screenY, &halfW, &halfH,
                                       &invDepth))
        return;
    ScreenQuadBatchContainer* const c = EnsureBatchContainer();
    int const* const rect = cam->GetViewport();
    float const u0 = BatchU0(c);
    float const v0 = BatchV0(c);
    float const u1 = BatchU1(c);
    float const v1 = BatchV1(c);

    // |Angle| above 1e-5 (DAT_005c75f0) rotates; NaN does not.
    if (!(std::fabs(static_cast<double>(angle)) > 1.0e-5))
    {
        // Each edge + 0.5 (DAT_005c75e8).
        float x0 = static_cast<float>(static_cast<double>(screenX) - halfW + 0.5);
        float x1 = static_cast<float>(static_cast<double>(screenX) + halfW + 0.5);
        float y0 = static_cast<float>(static_cast<double>(screenY) - halfH + 0.5);
        float y1 = static_cast<float>(static_cast<double>(screenY) + halfH + 0.5);
        float clipU0 = u0;
        float clipV0 = v0;
        float clipU1 = u1;
        float clipV1 = v1;

        if (ScreenQuadClip1D(&x0, &x1, &clipU0, &clipU1, static_cast<float>(rect[0]),
                             static_cast<float>(rect[2]), halfW + halfW) == 0)
            return;
        if (ScreenQuadClip1D(&y0, &y1, &clipV0, &clipV1, static_cast<float>(rect[1]),
                             static_cast<float>(rect[3]), halfH + halfH) == 0)
            return;

        // The record append inlined.
        float const depthA = static_cast<float>(
            1.0 - static_cast<double>(cam->GetZNear()) * static_cast<double>(invDepth));
        ScreenQuadBatchNode* const node = c->m_Current;
        int const count = node->m_RecordCount;
        node->m_RecordCount = count + 1;
        if (count + 1 > node->m_RecordCapacity)
        {
            node->m_RecordCapacity = count + 1 + 0x20;
            ScreenQuadRecord* const grown = static_cast<ScreenQuadRecord*>(
                operator new((size_t)node->m_RecordCapacity * 0x2c));
            if (node->m_Records != nullptr)
                memcpy(grown, node->m_Records, (size_t)count * 0x2c);
            operator delete(node->m_Records);
            node->m_Records = grown;
        }
        ScreenQuadRecord& rec = node->m_Records[count];
        rec.x0 = x0;
        rec.y0 = y0;
        rec.x1 = x1;
        rec.y1 = y1;
        rec.depthA = depthA;
        rec.depthB = invDepth;
        rec.u0 = clipU0;
        rec.v0 = clipV0;
        rec.u1 = clipU1;
        rec.v1 = clipV1;
        rec.colorBits = argb;
        return;
    }

    double const cosValue = std::cos(static_cast<double>(angle));
    double const sinValue = std::sin(static_cast<double>(angle));
    float const cosHalfW = static_cast<float>(cosValue * halfW);
    float const sinHalfW = static_cast<float>(static_cast<double>(halfW) * sinValue);
    float const cosHalfH = static_cast<float>(cosValue * halfH);
    float const sinHalfH = static_cast<float>(sinValue * halfH);
    float const depthA = static_cast<float>(
        1.0 - static_cast<double>(cam->GetZNear()) * static_cast<double>(invDepth));

    // The corners, in retail's operand order.
    double const x = static_cast<double>(screenX);
    double const y = static_cast<double>(screenY);
    double const xMinusCos = x - cosHalfW;
    double const yMinusSin = y - sinHalfW;
    float cornerX[4];
    float cornerY[4];
    cornerX[0] = static_cast<float>(xMinusCos - sinHalfH);
    cornerY[0] = static_cast<float>((static_cast<double>(sinHalfW) + y) - cosHalfH);
    cornerX[1] = static_cast<float>(xMinusCos + sinHalfH);
    cornerY[1] = static_cast<float>((static_cast<double>(cosHalfH) + sinHalfW) + y);
    cornerX[2] = static_cast<float>((static_cast<double>(sinHalfH) + cosHalfW) + x);
    cornerY[2] = static_cast<float>(static_cast<double>(cosHalfH) + yMinusSin);
    cornerX[3] = static_cast<float>((static_cast<double>(cosHalfW) + x) - sinHalfH);
    cornerY[3] = static_cast<float>(yMinusSin - cosHalfH);

    // Every corner inside [left, right) x [top, bottom), unordered values passing.
    float const left = static_cast<float>(rect[0]);
    for (int index = 0; index < 4; ++index)
    {
        if (cornerX[index] < left)
            return;
        if (static_cast<double>(rect[2]) <= static_cast<double>(cornerX[index]))
            return;
        if (static_cast<double>(rect[1]) > static_cast<double>(cornerY[index]))
            return;
        if (static_cast<double>(rect[3]) <= static_cast<double>(cornerY[index]))
            return;
    }

    // Four vertices appended (grown to count + 0x24 when full).
    ScreenQuadBatchNode* const node = c->m_Current;
    int const count = node->m_RotVertCount;
    node->m_RotVertCount = count + 4;
    if (count + 4 > node->m_RotVertCapacity)
    {
        node->m_RotVertCapacity = count + 4 + 0x20;
        ScreenQuadGPUVert* const grown = static_cast<ScreenQuadGPUVert*>(
            operator new((size_t)node->m_RotVertCapacity * 0x20));
        if (node->m_RotatedVerts != nullptr)
            memcpy(grown, node->m_RotatedVerts, (size_t)count * 0x20);
        operator delete(node->m_RotatedVerts);
        node->m_RotatedVerts = grown;
    }
    float const vertU[4] = {u0, u0, u1, u1};
    float const vertV[4] = {v0, v1, v1, v0};
    for (int index = 0; index < 4; ++index)
    {
        ScreenQuadGPUVert& vert = node->m_RotatedVerts[count + index];
        vert.x = cornerX[index];
        vert.y = cornerY[index];
        vert.z = depthA;
        vert.rhw = invDepth;
        vert.color = (unsigned)argb;
        vert.specular = 0;
        vert.u = vertU[index];
        vert.v = vertV[index];
    }
}

// DAT_0061648c -- the static initializer LAB_00402c00 stores -1; never written again.
unsigned long g_ScreenQuadCurrentListKey = 0xffffffff;

// FUN_00403ea0 (cdecl: pipeline, list key).
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key)
{
    // Three savers on the caller's pipeline, restored in reverse order at the end.
    ScreenQuadRenderStateSaver const saverA(pipe, 0x88, 0);
    ScreenQuadRenderStateSaver const saverB(pipe, 0x8b, -1);
    ScreenQuadRenderStateSaver const saverC(pipe, 0x16, 1);

    // DAT_005c7520.
    pipe->SetRenderState(D3DRS_LIGHTING, 0);
    pipe->SetRenderState(D3DRS_SPECULARENABLE, 0);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    // DAT_005c7540.
    pipe->SetRenderState(D3DRS_COLORVERTEX, 1);
    pipe->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    // Stage 0 type 0xb = 0 (the table loop leaves the register at 0).
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    // DAT_005c7568 on stage 0.
    pipe->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    pipe->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    // DAT_005c75a0 on stage 1.
    pipe->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    pipe->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    pipe->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    pipe->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    pipe->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);

    if (key == g_ScreenQuadCurrentListKey)
    {
        // The current container, created on demand (FUN_00404f00 / FUN_00404e40); a new entry
        // is given the default frame through FUN_004045d0(DAT_006101d8, 0, 1).
        if (g_ActiveContainer == nullptr)
        {
            std::pair<std::map<unsigned long, ScreenQuadBatchEntry>::iterator, bool> const
                inserted = g_BatchMap.try_emplace(g_MaterialListKey);
            g_ActiveContainer = &inserted.first->second.container;
            if (inserted.second)
                g_ActiveContainer->BeginBatch(g_ScreenQuadDefaultFrame, 0, true);
        }
        FlushContainer(g_ActiveContainer);
    }
    else
    {
        // FUN_00432240 (find); no entry -> nothing drawn.
        std::map<unsigned long, ScreenQuadBatchEntry>::iterator const found =
            g_BatchMap.find(key);
        if (found != g_BatchMap.end())
            FlushContainer(&found->second.container);
    }

    // DAT_005c7558.
    pipe->SetRenderState(D3DRS_COLORVERTEX, 0);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    // DAT_00616498 is nulled only on a change.
    if (g_MaterialListKey != g_MaterialListKeyDefault)
    {
        g_MaterialListKey = g_MaterialListKeyDefault;
        g_ActiveContainer = nullptr;
    }
}

// DAT_006101ec -- .data byte, initial 1, never written; sole reader FUN_00404720. Set: the
// big-image tiles are drawn with stage 0 MAGFILTER / MINFILTER forced to point.
unsigned char g_BigImageTilePointFilter = 1;

void __cdecl ScreenQuadDrawBigImageTile(void* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad)
{
    // FUN_00404720 (cdecl). No argument is checked. The glMatrixMode(0x1701) call before it is
    // the empty RET at 0x00401e90.
    Win3DPushProjection();
    Win3DSetOrtho2D();

    // EH states 0..2.
    ScreenQuadRenderStateSaver const saverA(DALib::g_Pipeline, 0x88, 0);
    ScreenQuadRenderStateSaver const saverB(DALib::g_Pipeline, 0x8b, -1);
    ScreenQuadRenderStateSaver const saverC(DALib::g_Pipeline, 0x16, 1);

    // DAT_005c7520.
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SPECULARENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    // DAT_005c7540.
    DALib::g_Pipeline->SetRenderState(D3DRS_COLORVERTEX, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    // DAT_005c7568 on stage 0.
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    // DAT_005c75a0 on stage 1.
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);

    int savedStage0Type10 = 0;
    int savedStage0Type11 = 0;
    DALib::g_Pipeline->GetTextureStageState(0, 0x10, &savedStage0Type10);
    DALib::g_Pipeline->GetTextureStageState(0, 0x11, &savedStage0Type11);

    if (g_BigImageTilePointFilter != 0)
    {
        DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
        DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    }

    // EH states 3, 4.
    ScreenQuadRenderStateSaver const saverD(DALib::g_Pipeline, 0x17, 8);
    ScreenQuadRenderStateSaver const saverE(DALib::g_Pipeline, 0xe, 0);

    // FUN_00402d30 inlined.
    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("image"));

    // The UV quad's corners 0, 7, 6, 1 give (u0, v0, u1, v1), copied as dwords.
    unsigned long frame[5];
    frame[0] = (unsigned long)reinterpret_cast<uintptr_t>(textureHandle);
    frame[1] = BitCast<unsigned long>(uvQuad[0]);
    frame[2] = BitCast<unsigned long>(uvQuad[7]);
    frame[3] = BitCast<unsigned long>(uvQuad[6]);
    frame[4] = BitCast<unsigned long>(uvQuad[1]);

    ScreenQuadBatchNode* const node =
        EnsureBatchContainer()->BeginBatch(frame, 2, false);

    float x0 = destXy[0];
    float y0 = destXy[1];
    float x1 = destXy[2];
    float y1 = destXy[3];
    float u0;
    float v0;
    float u1;
    float v1;
    BitCopy(u0, frame[1]);
    BitCopy(v0, frame[2]);
    BitCopy(u1, frame[3]);
    BitCopy(v1, frame[4]);

    // Clipped to the surface; the spans are stored as floats.
    float const spanX = (float)((double)x1 - (double)x0);
    float const hiX = (float)(int)(g_RenderSurfaceWidth - 1);
    if (ScreenQuadClip1D(&x0, &x1, &u0, &u1, 0.0f, hiX, spanX) != 0)
    {
        float const spanY = (float)((double)y1 - (double)y0);
        float const hiY = (float)(int)(g_RenderSurfaceHeight - 1);
        if (ScreenQuadClip1D(&y0, &y1, &v0, &v1, 0.0f, hiY, spanY) != 0)
        {
            // FUN_00404ce0(node + 8, 1).
            ScreenQuadRecord rec;
            rec.x0 = x0;
            rec.y0 = y0;
            rec.x1 = x1;
            rec.y1 = y1;
            rec.depthA = 1.0f;
            rec.depthB = 1.0f;
            rec.u0 = u0;
            rec.v0 = v0;
            rec.u1 = u1;
            rec.v1 = v1;
            rec.colorBits = packedColor;
            AppendRecordToNode(node, rec);

            ScreenQuadFlush(DALib::g_Pipeline, g_ScreenQuadCurrentListKey);
        }
    }

    // DAT_005c7558, then the filters back.
    DALib::g_Pipeline->SetRenderState(D3DRS_COLORVERTEX, 0);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedStage0Type10);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedStage0Type11);

    // FUN_00422ab0; the savers then restore in reverse order.
    Win3DPopProjection();
}

unsigned char ScreenQuadProjectObjectExtent(ICamera* cam, float const* position, float size,
                                            float* outScreenX, float* outScreenY,
                                            float* outHalfW, float* outHalfH,
                                            float* outInvDepth)
{
    // FUN_00403350.
    const float* const view = reinterpret_cast<const float*>(cam->GetViewTransform());
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *reinterpret_cast<Transform const*>(view),
                         *reinterpret_cast<Vector const*>(position));

    // Only in front of the near plane (unordered continues).
    if ((double)camSpace.z - (double)cam->GetZNear() >= 0.0)
        return 0;

    // DAT_005c7500 = -1; each value stored as a float.
    float const invDepth = (float)(-1.0 / (double)camSpace.z);
    *outInvDepth = invDepth;
    float const xScaleOverNear = (float)cam->GetXScaleOverNear();
    float const scaleX = (float)((double)cam->GetZNear() * xScaleOverNear);
    float const yScaleOverNear = (float)cam->GetYScaleOverNear();
    float const scaleY = (float)((double)cam->GetZNear() * yScaleOverNear);

    // DAT_005c75e0 = 0.5f. Culled when the horizontal extent (unrounded) is below 1.
    double const halfW = (double)scaleX * (double)invDepth *
                         (double)size * (double)0.5f;
    *outHalfW = (float)halfW;
    *outHalfH = (float)std::fabs((double)scaleY *
                                             (double)invDepth *
                                             (double)size *
                                             (double)0.5f);
    if (halfW < 1.0)
        return 0;

    // Retail's operand order differs between x and y.
    int const* const rect = cam->GetViewport();
    double const halfSpanY = (double)(rect[3] - rect[1]) * (double)0.5f;
    double const halfSpanX = (double)(rect[2] - rect[0]) * (double)0.5f;
    *outScreenX = (float)(
        (halfSpanX + (double)camSpace.x * scaleX * invDepth) +
        (double)rect[0]);
    *outScreenY = (float)(
        ((double)camSpace.y * scaleY * invDepth + (double)rect[1]) +
        halfSpanY);
    return 1;
}
