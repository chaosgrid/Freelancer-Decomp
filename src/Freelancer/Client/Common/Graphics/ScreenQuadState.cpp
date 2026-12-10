// The 2D screen-quad batcher: records quads per material, flushes them through pooled vertex
// buffers, and draws the big-image tiles and text quads of the interface.
//
// The batching scheme and the retail state it mirrors are described in ScreenQuadState.h.
//
// Retail: freelancer.exe, the screen-quad functions.

#include "ScreenQuadState.h"
#include "Port/BitCast.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"        // g_RenderSurfaceWidth / g_RenderSurfaceHeight
#include "Render/IRenderPipeline.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <new>
#include <utility>
#include <windows.h>

// The default texture frame {no texture, u0 0, v0 0, u1 1, v1 1}, never written; see the
// header.
unsigned long const g_ScreenQuadDefaultFrame[5] = {0u, 0u, 0u, 0x3f800000u, 0x3f800000u};

// Types and helpers local to this file.
namespace
{
    static const unsigned SCREEN_QUAD_FVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

    // One SCREEN_QUAD_FVF vertex, as ScreenQuadBatchNode::Flush writes it.
    struct ScreenQuadGPUVert
    {
        float x;
        float y;
        float z;
        float Rhw;
        unsigned Color;
        unsigned Specular;
        float u;
        float v;
    };

    // A material node: the axis-aligned records and the rotated vertices queued for one
    // texture and blend.
    struct ScreenQuadBatchNode
    {
        ScreenQuadBatchNode* Next;
        ScreenQuadBatchNode* Prev;
        ScreenQuadRecord* Records;
        int RecordCount;
        int RecordCapacity;
        ScreenQuadGPUVert* RotatedVerts;
        int RotVertCount;
        int RotVertCapacity;
        void* TextureHandle;
        ScreenQuadBlend BlendMode;

        // Every field zeroed, then RecordCount and RotVertCount zeroed again.
        void Init();
        // The two buffers freed; the fields are not cleared.
        void ReleaseBuffers();
        // Draw the node's records and rotated vertices.
        void Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm, IRPIndexBuffer* ib,
                   IRPDraw* draw);
    };

    // The batch container of one material-list key: the free and live node lists, the current
    // node and the 5-dword material key.
    struct ScreenQuadBatchContainer
    {
        ScreenQuadBatchNode* FreeHead;
        ScreenQuadBatchNode* FreeTail;
        int FreeCount;
        ScreenQuadBatchNode* LiveHead;
        ScreenQuadBatchNode* LiveTail;
        int LiveCount;
        ScreenQuadBatchNode* Current;
        unsigned MatKey[5];             // [0] texture, [1..4] the UV floats
        int Sentinel;                   // -1

        // Live nodes moved to the free list, then every free node freed.
        void Destroy();
        // Take frame as the key and make a node of its texture current (found among the live
        // nodes when find is set, else a new one).
        ScreenQuadBatchNode* BeginBatch(unsigned long const* frame, ScreenQuadBlend blendMode, bool find);
    };

    // The container of the current material key inside g_BatchMap (defined below, after the
    // container destructor), or null.
    ScreenQuadBatchContainer* g_ActiveContainer = nullptr;

    // The material-list key ScreenQuadSetMaterialKey sets; a change nulls g_ActiveContainer.
    unsigned long g_MaterialListKey = 0;
    // The default key ScreenQuadResetDrawBatchCache and the end of ScreenQuadFlush restore.
    unsigned long g_MaterialListKeyDefault = 0;

    // The lazily acquired 3DMathEngine.
    CI3DMathEngine* g_ScreenQuadMath = nullptr;


    CI3DMathEngine* AcquireScreenQuadMath()
    {
        if (g_ScreenQuadMath == nullptr)
            g_ScreenQuadMath = Acquire3DMathEngine();
        return g_ScreenQuadMath;
    }

    // Every field zeroed, then RecordCount and RotVertCount zeroed again. No null check.
    // Retail: 0x00403160
    void ScreenQuadBatchNode::Init()
    {
        Next = nullptr;
        Prev = nullptr;
        Records = nullptr;
        RecordCount = 0;
        RecordCapacity = 0;
        RotatedVerts = nullptr;
        RotVertCount = 0;
        RotVertCapacity = 0;
        TextureHandle = nullptr;
        BlendMode = SCREEN_QUAD_BLEND_OPAQUE;
        RecordCount = 0;
        RotVertCount = 0;
    }

    // The fields are not cleared (the sole caller, DestroyFreeList, frees the node next). No
    // null check.
    // Retail: 0x004031e0
    void ScreenQuadBatchNode::ReleaseBuffers()
    {
        operator delete(RotatedVerts);
        operator delete(Records);
    }

    // The free head, or a new node zeroed by Init; a failed new returns null (the original's
    // operator new returns null, hence nothrow here).
    // Retail: 0x00402ed0
    ScreenQuadBatchNode* AllocBatchNode(ScreenQuadBatchContainer* pool)
    {
        ScreenQuadBatchNode* node = pool->FreeHead;
        if (node == nullptr)
        {
            node = static_cast<ScreenQuadBatchNode*>(operator new(sizeof(ScreenQuadBatchNode), std::nothrow));
            if (node == nullptr)
                return nullptr;
            node->Init();
            return node;
        }
        if (node->Prev == nullptr)
            pool->FreeHead = node->Next;
        else
            node->Prev->Next = node->Next;
        if (node->Next == nullptr)
            pool->FreeTail = node->Prev;
        else
            node->Next->Prev = node->Prev;
        pool->FreeCount -= 1;
        return node;
    }

    // A null node is ignored (the only check the original makes).
    // Retail: 0x00404580
    void SpliceOntoFreeList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        if (node == nullptr)
            return;
        ScreenQuadBatchNode* oldTail = pool->FreeTail;
        pool->FreeTail = node;
        if (oldTail == nullptr)
        {
            pool->FreeHead = node;
            node->Next = nullptr;
            node->Prev = nullptr;
        }
        else
        {
            oldTail->Next = node;
            node->Next = nullptr;
            node->Prev = oldTail;
        }
        pool->FreeCount += 1;
    }

    // The original works on any {head, tail, count} list; here it is the live list. No null
    // checks.
    // Retail: 0x00404d90
    void UnlinkFromLiveList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        if (node->Prev == nullptr)
            pool->LiveHead = node->Next;
        else
            node->Prev->Next = node->Next;
        if (node->Next == nullptr)
            pool->LiveTail = node->Prev;
        else
            node->Next->Prev = node->Prev;
        pool->LiveCount -= 1;
    }

    // No null check.
    // Retail: 0x00403190
    void DestroyFreeList(ScreenQuadBatchContainer* pool)
    {
        while (pool->FreeHead != nullptr)
        {
            ScreenQuadBatchNode* node = pool->FreeHead;
            if (node->Prev == nullptr)
                pool->FreeHead = node->Next;
            else
                node->Prev->Next = node->Next;
            if (node->Next == nullptr)
                pool->FreeTail = node->Prev;
            else
                node->Next->Prev = node->Prev;
            pool->FreeCount -= 1;
            node->ReleaseBuffers();
            operator delete(node);
        }
    }

    // Live nodes moved to the free list (UnlinkFromLiveList / SpliceOntoFreeList), then every
    // free node freed. No null check, and Current is left as it is.
    // Retail: 0x00403200
    void ScreenQuadBatchContainer::Destroy()
    {
        while (LiveHead != nullptr)
        {
            ScreenQuadBatchNode* node = LiveHead;
            UnlinkFromLiveList(this, node);
            SpliceOntoFreeList(this, node);
        }
        while (FreeHead != nullptr)
        {
            ScreenQuadBatchNode* node = FreeHead;
            if (node->Prev == nullptr)
                FreeHead = node->Next;
            else
                node->Prev->Next = node->Next;
            if (node->Next == nullptr)
                FreeTail = node->Prev;
            else
                node->Next->Prev = node->Prev;
            FreeCount -= 1;
            operator delete(node->RotatedVerts);
            operator delete(node->Records);
            operator delete(node);
        }
    }

    // The value of one g_BatchMap node. The original inserts a copy of a temporary;
    // constructing the entry in place gives the same value. The original leaves the key words
    // of that temporary unset; every insert path overwrites them from g_ScreenQuadDefaultFrame
    // before they are read.
    struct ScreenQuadBatchEntry
    {
        ScreenQuadBatchContainer Container;

        ScreenQuadBatchEntry()
        {
            Container.FreeHead = nullptr;
            Container.FreeTail = nullptr;
            Container.FreeCount = 0;
            Container.LiveHead = nullptr;
            Container.LiveTail = nullptr;
            Container.LiveCount = 0;
            Container.Current = nullptr;
            for (int index = 0; index < 5; ++index)
                Container.MatKey[index] = 0;
            Container.Sentinel = -1;
        }

        ~ScreenQuadBatchEntry()
        {
            Container.Destroy();
        }

        ScreenQuadBatchEntry(ScreenQuadBatchEntry const&) = delete;
        ScreenQuadBatchEntry& operator=(ScreenQuadBatchEntry const&) = delete;
    };

    // The batch containers by material-list key.
    std::map<unsigned long, ScreenQuadBatchEntry> g_BatchMap;


    // The node goes to the live tail.
    // Retail: 0x00404d50
    void AppendToLiveList(ScreenQuadBatchContainer* pool, ScreenQuadBatchNode* node)
    {
        ScreenQuadBatchNode* const oldTail = pool->LiveTail;
        pool->LiveTail = node;
        if (oldTail == nullptr)
            pool->LiveHead = node;
        else
            oldTail->Next = node;
        node->Next = nullptr;
        node->Prev = oldTail;
        pool->LiveCount += 1;
    }

    // The body ScreenQuadBeginBatchFrame runs after EnsureBatchContainer.
    // Retail: 0x004045d0
    ScreenQuadBatchNode* ScreenQuadBatchContainer::BeginBatch(unsigned long const* frame,
                                                              ScreenQuadBlend blendMode, bool find)
    {
        for (int index = 0; index < 5; ++index)
            MatKey[index] = (unsigned)frame[index];
        void* const texture = reinterpret_cast<void*>((uintptr_t)MatKey[0]);
        if (Current != nullptr && Current->TextureHandle != texture)
        {
            if (!find)
            {
                Current = nullptr;
            }
            else
            {
                Current = LiveHead;
                while (Current != nullptr && Current->TextureHandle != texture)
                    Current = Current->Next;
            }
        }
        if (Current != nullptr)
            return Current;

        ScreenQuadBatchNode* const node = AllocBatchNode(this);
        Current = node;
        AppendToLiveList(this, node);
        node->TextureHandle = texture;
        node->BlendMode = blendMode;
        node->RecordCount = 0;
        node->RotVertCount = 0;
        return Current;
    }

    // g_ActiveContainer, found or inserted.
    // Retail: 0x00402f40
    ScreenQuadBatchContainer* EnsureBatchContainer()
    {
        if (g_ActiveContainer != nullptr)
            return g_ActiveContainer;

        // An existing entry for the key is left untouched.
        std::pair<std::map<unsigned long, ScreenQuadBatchEntry>::iterator, bool> const inserted =
            g_BatchMap.try_emplace(g_MaterialListKey);
        ScreenQuadBatchContainer* const c = &inserted.first->second.Container;
        g_ActiveContainer = c;
        if (!inserted.second)
            return c;

        // A new entry takes the default frame as its key.
        for (int index = 0; index < 5; ++index)
            c->MatKey[index] = (unsigned)g_ScreenQuadDefaultFrame[index];
        void* const texture = reinterpret_cast<void*>((uintptr_t)c->MatKey[0]);

        // BeginBatch's search inlined (a new entry has no nodes).
        if (c->Current != nullptr && c->Current->TextureHandle != texture)
        {
            c->Current = c->LiveHead;
            while (c->Current != nullptr && c->Current->TextureHandle != texture)
                c->Current = c->Current->Next;
        }

        if (c->Current != nullptr)
            return c;

        ScreenQuadBatchNode* const node = AllocBatchNode(c);
        c->Current = node;
        AppendToLiveList(c, node);
        node->TextureHandle = texture;
        node->BlendMode = SCREEN_QUAD_BLEND_OPAQUE;
        node->RecordCount = 0;
        node->RotVertCount = 0;
        return c;
    }

    // The container's UV rect, key words 1..4, read as floats. The container always exists
    // when these are read (EnsureBatchContainer never returns null).
    float BatchU0(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->MatKey[1]);
    }
    float BatchV0(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->MatKey[2]);
    }
    float BatchU1(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->MatKey[3]);
    }
    float BatchV1(ScreenQuadBatchContainer* c)
    {
        return BitCast<float>(c->MatKey[4]);
    }
    // The record append the original inlines into its callers. The capacity compare is signed.
    void AppendRecordToNode(ScreenQuadBatchNode* node, ScreenQuadRecord const& record)
    {
        int const count = node->RecordCount;
        node->RecordCount = count + 1;
        if (count + 1 > node->RecordCapacity)
        {
            node->RecordCapacity = count + 1 + 0x20;
            ScreenQuadRecord* const grown = static_cast<ScreenQuadRecord*>(
                operator new((size_t)node->RecordCapacity * sizeof(ScreenQuadRecord)));
            if (node->Records != nullptr)
                memcpy(grown, node->Records, (size_t)count * sizeof(ScreenQuadRecord));
            operator delete(node->Records);
            node->Records = grown;
        }
        node->Records[count] = record;
    }

    // One SCREEN_QUAD_FVF vertex of an axis-aligned record, as Flush writes it: z and rhw from
    // the record, the colour dword copied raw, specular 0.
    void WriteRecordVertex(ScreenQuadGPUVert* out, ScreenQuadRecord const& rec, float x, float y,
                           float u, float v)
    {
        out->x = x;
        out->y = y;
        out->z = rec.z;
        out->Rhw = rec.rhw;
        out->Color = rec.ColorBits;
        out->Specular = 0;
        out->u = u;
        out->v = v;
    }

    // No argument is null-checked.
    // Retail: 0x004042c0
    void ScreenQuadBatchNode::Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm,
                                    IRPIndexBuffer* ib, IRPDraw* draw)
    {
        pipe->SetTextureStageTexture(0, TextureHandle);

        // Any other blend mode leaves the blend factors alone.
        ScreenQuadBlend const mode = BlendMode;
        if (mode == SCREEN_QUAD_BLEND_ONE_ONE)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        }
        else if (mode == SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        }
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, (mode != SCREEN_QUAD_BLEND_OPAQUE) ? 1 : 0);

        unsigned int const vertexCount =
            (unsigned int)(RotVertCount + RecordCount * 4);
        if (vertexCount != 0)
        {
            VertexMemoryLock lock;
            if (vbm->LockVertexMemory(SCREEN_QUAD_FVF, vertexCount, &lock) >= 0)
            {
                // The record count is re-read every pass.
                ScreenQuadGPUVert* dst =
                    static_cast<ScreenQuadGPUVert*>(lock.Vertices);
                for (int index = 0; index < RecordCount; ++index)
                {
                    ScreenQuadRecord const& rec = Records[index];
                    WriteRecordVertex(dst + 0, rec, rec.x0, rec.y0, rec.u0, rec.v0);
                    WriteRecordVertex(dst + 1, rec, rec.x0, rec.y1, rec.u0, rec.v1);
                    WriteRecordVertex(dst + 2, rec, rec.x1, rec.y1, rec.u1, rec.v1);
                    WriteRecordVertex(dst + 3, rec, rec.x1, rec.y0, rec.u1, rec.v0);
                    dst += 4;
                }

                // The rotated vertices follow the records.
                memcpy(dst, RotatedVerts,
                       (size_t)RotVertCount * sizeof(ScreenQuadGPUVert));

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
                    if (ib->SelectIB(scratchIB, (unsigned int)lock.Listing.BaseVertex, 0, 0) >= 0)
                        draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, vertexCount, indexOffset, indexCount);
                }
            }
        }

        // ALPHABLENDENABLE off on every path.
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    }

    // ScreenQuadFlush's drain loop: Flush runs with the DALib globals (not the caller's
    // pipeline); the freed nodes keep their counts.
    void FlushContainer(ScreenQuadBatchContainer* c)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        IVertexBufferManager* const vbm = DALib::g_VertexBuffer;
        IRPIndexBuffer* const ib = DALib::g_RPIndexBuffer;
        IRPDraw* const draw = DALib::g_RPDraw;
        while (c->LiveHead != nullptr)
        {
            ScreenQuadBatchNode* const node = c->LiveHead;
            if (node->RotVertCount + node->RecordCount * 4 != 0)
                node->Flush(pipe, vbm, ib, draw);
            UnlinkFromLiveList(c, node);
            SpliceOntoFreeList(c, node);
        }
        c->Current = nullptr;
    }

} // namespace

ScreenQuadRenderStateSaver::ScreenQuadRenderStateSaver(IRenderPipeline* inPipe, int inState,
                                                         int value)
    : Pipe(inPipe), State(inState), Saved(0)
{
    Pipe->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
    Pipe->SetRenderState((D3DRENDERSTATETYPE)State, value);
}

// Retail: 0x00405840
ScreenQuadRenderStateSaver::~ScreenQuadRenderStateSaver()
{
    Pipe->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
}

// Retail: 0x00404670
int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span)
{
    // No guard on span: retail divides by it as given. Every compare's unordered outcome is
    // retail's (NaN edges pass both rejection tests).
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
    // Uses the attr0 written above.
    *edge1 = (float)(deltaHi + (double)(*edge1));
    *attr1 = (float)(
        ((double)(*attr1) - (double)(*attr0)) *
            (deltaHi / (double)span) +
        (double)(*attr1));
    return -1;
}

// Retail: 0x00402d30
void ScreenQuadSetMaterialKey(unsigned long key)
{
    // The previous key's container keeps its queued nodes in the map until a
    // flush names that key.
    if (g_MaterialListKey != key)
    {
        g_MaterialListKey = key;
        g_ActiveContainer = nullptr;
    }
}

// Sole caller: the font shutdown. As in the original: with the default key already current,
// g_ActiveContainer is left pointing into the freed node when it was set.
// Retail: 0x00402d50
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
    // One of ScreenQuadEnqueueFlare's two quads (bulb, glow): nothing unless the horizontal radius is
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
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = u0;
        rec.v0 = v0;
        rec.u1 = u1;
        rec.v1 = v1;
        rec.ColorBits = packed;
        AppendRecordToNode(c->Current, rec);
    }
} // namespace

// Retail: 0x004038f0
unsigned char ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                                     ColorRGB const* glowColor, float bulbSize, float glowSize)
{
    // No argument is null-checked.
    Transform const* const view = cam->GetViewTransform();
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *view, *position);

    // Depth z - z * 0.001 (0.001 as a double), stored as a float; only in front of the near
    // plane (unordered continues).
    float const depth = (float)((double)camSpace.z -
                                           (double)camSpace.z * 0.001);
    if ((double)depth - (double)cam->GetZNear() >= 0.0)
        return 0;

    // Each screen scale goes through a float temporary, in the original's call order.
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

    // Culled when both horizontal radii are below 1 (unordered continues). The bulb one is
    // compared unrounded.
    if (bulbRadiusXOnFpu < 1.0 && (double)glowRadiusX < 1.0)
        return 0;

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

    // EnsureBatchContainer, once for both quads.
    ScreenQuadBatchContainer* const c = EnsureBatchContainer();

    EnqueueFlareQuad(c, rect, &bulbColor->r, bulbRadiusX, bulbRadiusY, screenX, screenY, depthA,
                     invDepth);
    EnqueueFlareQuad(c, rect, &glowColor->r, glowRadiusX, glowRadiusY, screenX, screenY, depthA,
                     invDepth);

    // 1 on every path past the near and size culls.
    return 1;
}

// Retail: 0x00402e30
void ScreenQuadBeginBatchFrame(unsigned long const* frame, ScreenQuadBlend blendMode, bool find)
{
    EnsureBatchContainer()->BeginBatch(frame, blendMode, find);
}

void ScreenQuadAppendRecord(ScreenQuadRecord const& record)
{
    // See the header: the node ScreenQuadBeginBatchFrame selected is the container's current
    // node.
    AppendRecordToNode(EnsureBatchContainer()->Current, record);
}

// Retail: 0x004034a0
void ScreenQuadEnqueueIcon(ICamera* cam, float const* position, unsigned long argb, float size,
                           float angle, int /*Unused*/)
{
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

    // |angle| above 1e-5 rotates; NaN does not.
    if (!(std::fabs(static_cast<double>(angle)) > 1.0e-5))
    {
        // Each edge + 0.5.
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
        ScreenQuadBatchNode* const node = c->Current;
        int const count = node->RecordCount;
        node->RecordCount = count + 1;
        if (count + 1 > node->RecordCapacity)
        {
            node->RecordCapacity = count + 1 + 0x20;
            ScreenQuadRecord* const grown = static_cast<ScreenQuadRecord*>(
                operator new((size_t)node->RecordCapacity * sizeof(ScreenQuadRecord)));
            if (node->Records != nullptr)
                memcpy(grown, node->Records, (size_t)count * sizeof(ScreenQuadRecord));
            operator delete(node->Records);
            node->Records = grown;
        }
        ScreenQuadRecord& rec = node->Records[count];
        rec.x0 = x0;
        rec.y0 = y0;
        rec.x1 = x1;
        rec.y1 = y1;
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = clipU0;
        rec.v0 = clipV0;
        rec.u1 = clipU1;
        rec.v1 = clipV1;
        rec.ColorBits = argb;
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
    ScreenQuadBatchNode* const node = c->Current;
    int const count = node->RotVertCount;
    node->RotVertCount = count + 4;
    if (count + 4 > node->RotVertCapacity)
    {
        node->RotVertCapacity = count + 4 + 0x20;
        ScreenQuadGPUVert* const grown = static_cast<ScreenQuadGPUVert*>(
            operator new((size_t)node->RotVertCapacity * sizeof(ScreenQuadGPUVert)));
        if (node->RotatedVerts != nullptr)
            memcpy(grown, node->RotatedVerts, (size_t)count * sizeof(ScreenQuadGPUVert));
        operator delete(node->RotatedVerts);
        node->RotatedVerts = grown;
    }
    float const vertU[4] = {u0, u0, u1, u1};
    float const vertV[4] = {v0, v1, v1, v0};
    for (int index = 0; index < 4; ++index)
    {
        ScreenQuadGPUVert& vert = node->RotatedVerts[count + index];
        vert.x = cornerX[index];
        vert.y = cornerY[index];
        vert.z = depthA;
        vert.Rhw = invDepth;
        vert.Color = (unsigned)argb;
        vert.Specular = 0;
        vert.u = vertU[index];
        vert.v = vertV[index];
    }
}

// Starts at -1; never written again.
unsigned long g_ScreenQuadCurrentListKey = 0xffffffff;

// Retail: 0x00403ea0
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key)
{
    // Three savers on the caller's pipeline, restored in reverse order at the end.
    ScreenQuadRenderStateSaver const saverA(pipe, 0x88, 0);
    ScreenQuadRenderStateSaver const saverB(pipe, 0x8b, -1);
    ScreenQuadRenderStateSaver const saverC(pipe, 0x16, 1);

    pipe->SetRenderState(D3DRS_LIGHTING, 0);
    pipe->SetRenderState(D3DRS_SPECULARENABLE, 0);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    pipe->SetRenderState(D3DRS_COLORVERTEX, 1);
    pipe->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    // The stage 0 table.
    pipe->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    pipe->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    pipe->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    // The stage 1 table.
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
        // The current container, created on demand; a new entry is given the default frame
        // through BeginBatch.
        if (g_ActiveContainer == nullptr)
        {
            std::pair<std::map<unsigned long, ScreenQuadBatchEntry>::iterator, bool> const
                inserted = g_BatchMap.try_emplace(g_MaterialListKey);
            g_ActiveContainer = &inserted.first->second.Container;
            if (inserted.second)
                g_ActiveContainer->BeginBatch(g_ScreenQuadDefaultFrame, SCREEN_QUAD_BLEND_OPAQUE, true);
        }
        FlushContainer(g_ActiveContainer);
    }
    else
    {
        // No entry -> nothing drawn.
        std::map<unsigned long, ScreenQuadBatchEntry>::iterator const found =
            g_BatchMap.find(key);
        if (found != g_BatchMap.end())
            FlushContainer(&found->second.Container);
    }

    pipe->SetRenderState(D3DRS_COLORVERTEX, 0);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    // g_ActiveContainer is nulled only on a change.
    if (g_MaterialListKey != g_MaterialListKeyDefault)
    {
        g_MaterialListKey = g_MaterialListKeyDefault;
        g_ActiveContainer = nullptr;
    }
}

// Starts at 1, never written; sole reader ScreenQuadDrawBigImageTile. Set: the big-image tiles
// are drawn with stage 0 MAGFILTER / MINFILTER forced to point.
unsigned char g_BigImageTilePointFilter = 1;

// Retail: 0x00404720
void __cdecl ScreenQuadDrawBigImageTile(void* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad)
{
    // No argument is checked. The original's glMatrixMode call before the push does nothing.
    Win3DPushProjection();
    Win3DSetOrtho2D();

    ScreenQuadRenderStateSaver const saverA(DALib::g_Pipeline, 0x88, 0);
    ScreenQuadRenderStateSaver const saverB(DALib::g_Pipeline, 0x8b, -1);
    ScreenQuadRenderStateSaver const saverC(DALib::g_Pipeline, 0x16, 1);

    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SPECULARENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_COLORVERTEX, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    // The stage 0 table.
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    // The stage 1 table.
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

    ScreenQuadRenderStateSaver const saverD(DALib::g_Pipeline, 0x17, 8);
    ScreenQuadRenderStateSaver const saverE(DALib::g_Pipeline, 0xe, 0);

    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("image"));

    // The UV quad's corners 0, 7, 6, 1 give (u0, v0, u1, v1), copied as dwords.
    unsigned long frame[5];
    frame[0] = (unsigned long)reinterpret_cast<uintptr_t>(textureHandle);
    frame[1] = BitCast<unsigned long>(uvQuad[0]);
    frame[2] = BitCast<unsigned long>(uvQuad[7]);
    frame[3] = BitCast<unsigned long>(uvQuad[6]);
    frame[4] = BitCast<unsigned long>(uvQuad[1]);

    ScreenQuadBatchNode* const node =
        EnsureBatchContainer()->BeginBatch(frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);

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
            ScreenQuadRecord rec;
            rec.x0 = x0;
            rec.y0 = y0;
            rec.x1 = x1;
            rec.y1 = y1;
            rec.z = 1.0f;
            rec.rhw = 1.0f;
            rec.u0 = u0;
            rec.v0 = v0;
            rec.u1 = u1;
            rec.v1 = v1;
            rec.ColorBits = packedColor;
            AppendRecordToNode(node, rec);

            ScreenQuadFlush(DALib::g_Pipeline, g_ScreenQuadCurrentListKey);
        }
    }

    // The colour-vertex and address states back, then the filters.
    DALib::g_Pipeline->SetRenderState(D3DRS_COLORVERTEX, 0);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedStage0Type10);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedStage0Type11);

    // The savers then restore in reverse order.
    Win3DPopProjection();
}

// Retail: 0x00403350
unsigned char ScreenQuadProjectObjectExtent(ICamera* cam, float const* position, float size,
                                            float* outScreenX, float* outScreenY,
                                            float* outHalfW, float* outHalfH,
                                            float* outInvDepth)
{
    Transform const* const view = cam->GetViewTransform();
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *view, *reinterpret_cast<Vector const*>(position));

    // Only in front of the near plane (unordered continues).
    if ((double)camSpace.z - (double)cam->GetZNear() >= 0.0)
        return 0;

    // Each value stored as a float.
    float const invDepth = (float)(-1.0 / (double)camSpace.z);
    *outInvDepth = invDepth;
    float const xScaleOverNear = (float)cam->GetXScaleOverNear();
    float const scaleX = (float)((double)cam->GetZNear() * xScaleOverNear);
    float const yScaleOverNear = (float)cam->GetYScaleOverNear();
    float const scaleY = (float)((double)cam->GetZNear() * yScaleOverNear);

    // Culled when the horizontal extent (unrounded) is below 1.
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
