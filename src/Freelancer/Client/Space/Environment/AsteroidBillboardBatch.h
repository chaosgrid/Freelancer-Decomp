// The asteroid-field billboard half of the terrain render component: the rock sprites a
// CliAsteroid field draws beyond its real asteroid cubes (FCliAsteroid +0x198 flag, +0x19C
// block, see CliAsteroid.h), and the vertex-buffer batch they are drawn through.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

// Call path: the per-field tick (FCliAsteroid::Tick, FUN_005225d0) -> (m_HasBillboards,
// ASTEROID_EXT > 1, [EFFECTS], AsteroidBillboardBlock::NearCamera) -> the ambient pass -> AsteroidBillboardBlock::Draw.
//
// The batch is one static object, DAT_006797d0 (static init LAB_0054dad0 = FUN_0054daf0(0x142),
// atexit LAB_0054db50 -> FUN_0054db70). It is an immediate-mode writer over
// IVertexBufferManager::LockVertexMemory: three {pointer, stride} cursors into the locked
// vertices, a current colour and texture coordinate, and a two-vertex save area for the
// loop-closing and quad-splitting modes (flags +0x58 bits 0..2).

#include "CliAsteroid.h"
#include "Render/IRenderPipeline.h"

struct CSpaceCamera;
struct IVertexBufferManager;

namespace Exclusion
{
    class CAsteroidExclusionZoneMgr;
}

// A {write pointer, stride} pair inside the batch (+0x6c / +0x74 / +0x7c). The retail batch
// dtor (FUN_0054db70) zeroes both fields of each in reverse member order, which is what three
// member destructors produce.
// Retail size 0x8.
struct BillboardVertexCursor
{
    explicit BillboardVertexCursor(int inStride);
    ~BillboardVertexCursor();

    // Ptr += Stride. The argument is never read.
    void Advance(int unused);

    unsigned char* Ptr;
    int Stride;
};

// One saved vertex, 0x18 bytes (batch +0x28 and +0x40).
struct BillboardSavedVertex
{
    Vector Pos;
    unsigned Color;
    float u;
    float v;
};

// DAT_006797d0, 0x84 bytes.
// AsteroidBillboardBatch::Flags (+0x58).
enum BillboardBatchFlag
{
    BILLBOARD_FLAG_SAVE_FIRST = 0x1, // the next vertex is kept as the loop's first (Saved[0])
    BILLBOARD_FLAG_CLOSE_LOOP = 0x2, // flush writes the saved first vertex once more
    BILLBOARD_FLAG_QUADS = 0x4      // vertices 0 and 2 of each four are saved and rewritten, turning the quad into two triangles
};

class AsteroidBillboardBatch
{
public:
    // FUN_0054daf0.
    explicit AsteroidBillboardBatch(unsigned inFvf);
    // FUN_0054db70.
    ~AsteroidBillboardBatch();

    // Release the held pipeline (+0x0c) and vertex-buffer manager (+0x10), then
    // hold and AddRef the new ones that are not null.
    void SetInterfaces(IRenderPipeline* inPipeline, IVertexBufferManager* inVBMgr);
    // Flags bits 0..2, the counters, colour -1, UV 0, primitive 0x7fffffff.
    void Reset();
    // The three cursors from the locked vertex pointer. The strides come from
    // the batch's own lock FVF (+0x18); the offsets from InFvf.
    void BindCursors(unsigned char* base, unsigned inFvf);
    // One vertex at the current colour and UV.
    void Vertex(float x, float y, float z);

    unsigned Prim;                  // +0x00 0x7fffffff when idle, 4 (triangle list) in use
    int Count;                      // +0x04 vertices written
    unsigned Fvf;                   // +0x08 ctor argument, 0x142
    IRenderPipeline* Pipeline;      // +0x0c AddRef'd
    IVertexBufferManager* VBMgr;    // +0x10 AddRef'd
    VertexMemoryLock Lock;         // +0x14 borrowed listing and locked vertices
    int LockedCount;
    BillboardSavedVertex Saved[2];
    unsigned char Flags;            // +0x58 bit 0 save-first, bit 1 close-loop, bit 2 quads
    unsigned QuadCounter;
    float u;
    float v;
    unsigned Color;                 // +0x68 D3DCOLOR
    BillboardVertexCursor PosCursor;
    BillboardVertexCursor ColorCursor;
    BillboardVertexCursor UVCursor;

private:
    AsteroidBillboardBatch(AsteroidBillboardBatch const&) = delete;
    AsteroidBillboardBatch& operator=(AsteroidBillboardBatch const&) = delete;
};

extern AsteroidBillboardBatch g_AsteroidBillboardBatch;

// SetRenderState for each {state, value} pair up to a zero state.
void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table);

