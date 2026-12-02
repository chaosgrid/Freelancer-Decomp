// The asteroid-field billboard half of the terrain render component: the rock sprites a
// CliAsteroid field draws beyond its real asteroid cubes (FCliAsteroid +0x198 flag, +0x19C
// block, see cli_asteroid.h), and the vertex-buffer batch they are drawn through.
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

#include "Space/Environment/cli_asteroid.h"
#include "render/IRenderPipeline.h"

struct CSpaceCamera;
struct IVertexBufferManager;

namespace Exclusion
{
    class CAsteroidExclusionZoneMgr;
}

// A {write pointer, stride} pair inside the batch (+0x6c / +0x74 / +0x7c). The retail batch
// dtor (FUN_0054db70) zeroes both fields of each in reverse member order, which is what three
// member destructors produce.
struct BillboardVertexCursor
{
    explicit BillboardVertexCursor(int inStride);
    ~BillboardVertexCursor();

    // FUN_00552b10: Ptr += Stride. The argument is never read.
    void Advance(int unused);

    unsigned char* m_Ptr; // +0x00
    int m_Stride;         // +0x04
};

// One saved vertex, 0x18 bytes (batch +0x28 and +0x40).
struct BillboardSavedVertex
{
    Vector pos;         // +0x00
    unsigned color;     // +0x0c
    float u;            // +0x10
    float v;            // +0x14
};

static_assert(sizeof(BillboardSavedVertex) == 0x18, "saved vertex 0x18");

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

    // FUN_0054f960: release the held pipeline (+0x0c) and vertex-buffer manager (+0x10), then
    // hold and AddRef the new ones that are not null.
    void SetInterfaces(IRenderPipeline* inPipeline, IVertexBufferManager* inVBMgr);
    // FUN_0054f9c0: flags bits 0..2, the counters, colour -1, UV 0, primitive 0x7fffffff.
    void Reset();
    // FUN_0054f830: the three cursors from the locked vertex pointer. The strides come from
    // the batch's own lock FVF (+0x18); the offsets from InFvf.
    void BindCursors(unsigned char* base, unsigned inFvf);
    // FUN_0054fd30: one vertex at the current colour and UV.
    void Vertex(float x, float y, float z);

    unsigned m_Prim;                  // +0x00 0x7fffffff when idle, 4 (triangle list) in use
    int m_Count;                      // +0x04 vertices written
    unsigned m_Fvf;                   // +0x08 ctor argument, 0x142
    IRenderPipeline* m_Pipeline;      // +0x0c AddRef'd
    IVertexBufferManager* m_VBMgr;    // +0x10 AddRef'd
    VertexMemoryLock m_Lock;         // +0x14 borrowed listing and locked vertices
    int m_LockedCount;                // +0x24
    BillboardSavedVertex m_Saved[2]; // +0x28
    unsigned char m_Flags;            // +0x58 bit 0 save-first, bit 1 close-loop, bit 2 quads
    unsigned char Pad59[3];
    unsigned m_QuadCounter;           // +0x5c
    float m_U;                        // +0x60
    float m_V;                        // +0x64
    unsigned m_Color;                 // +0x68 D3DCOLOR
    BillboardVertexCursor m_PosCursor;   // +0x6c
    BillboardVertexCursor m_ColorCursor; // +0x74
    BillboardVertexCursor m_UVCursor;    // +0x7c

private:
    AsteroidBillboardBatch(AsteroidBillboardBatch const&) = delete;
    AsteroidBillboardBatch& operator=(AsteroidBillboardBatch const&) = delete;
};

// DAT_006797d0.
extern AsteroidBillboardBatch g_AsteroidBillboardBatch;

// FUN_0054f800 (cdecl): SetRenderState for each {state, value} pair up to a zero state.
void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table);

