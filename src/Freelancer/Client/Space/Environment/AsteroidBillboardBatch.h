// The asteroid-field billboard half of the terrain render component: the rock sprites a
// CliAsteroid field draws beyond its real asteroid cubes (CliAsteroid::m_HasBillboards and
// m_Billboard, see CliAsteroid.h), and the vertex-buffer batch they are drawn through.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

// Call path: the per-field tick (CliAsteroid::Tick) -> (m_HasBillboards, ASTEROID_EXT > 1,
// [EFFECTS], AsteroidBillboardBlock::NearCamera) -> the ambient pass ->
// AsteroidBillboardBlock::Draw.
//
// The batch is one static object, g_AsteroidBillboardBatch. It is an immediate-mode writer over
// IVertexBufferManager::LockVertexMemory: three {pointer, stride} cursors into the locked
// vertices, a current colour and texture coordinate, and a two-vertex save area for the
// loop-closing and quad-splitting modes (Flags bits 0..2).

#include "CliAsteroid.h"
#include "Render/IRenderPipeline.h"

struct CSpaceCamera;
struct IVertexBufferManager;

namespace Exclusion
{
    class CAsteroidExclusionZoneMgr;
}

// A {write pointer, stride} pair inside the batch. The batch destructor zeroes both fields of
// each in reverse member order, which is what three member destructors produce.
struct BillboardVertexCursor
{
    explicit BillboardVertexCursor(int inStride);
    ~BillboardVertexCursor();

    // Ptr += Stride. The argument is never read.
    void Advance(int unused);

    unsigned char* Ptr;
    int Stride;
};

// One saved vertex (AsteroidBillboardBatch::Saved).
struct BillboardSavedVertex
{
    Vector Pos;
    unsigned Color;
    float u;
    float v;
};

// AsteroidBillboardBatch::Flags.
enum BillboardBatchFlag
{
    BILLBOARD_FLAG_SAVE_FIRST = 0x1, // the next vertex is kept as the loop's first (Saved[0])
    BILLBOARD_FLAG_CLOSE_LOOP = 0x2, // flush writes the saved first vertex once more
    BILLBOARD_FLAG_QUADS = 0x4      // vertices 0 and 2 of each four are saved and rewritten, turning the quad into two triangles
};

// The immediate-mode vertex batch the billboard rocks are drawn through.
class AsteroidBillboardBatch
{
public:
    explicit AsteroidBillboardBatch(unsigned inFvf);
    ~AsteroidBillboardBatch();

    // Release the held pipeline and vertex-buffer manager, then hold and AddRef the new ones
    // that are not null.
    void SetInterfaces(IRenderPipeline* inPipeline, IVertexBufferManager* inVBMgr);
    // Flags bits 0..2, the counters, colour -1, UV 0, primitive D3DPT_FORCE_DWORD.
    void Reset();
    // The three cursors from the locked vertex pointer. The strides come from
    // the batch's own lock FVF; the offsets from inFvf.
    void BindCursors(unsigned char* base, unsigned inFvf);
    // One vertex at the current colour and UV.
    void Vertex(float x, float y, float z);

    unsigned Prim;                  // D3DPT_FORCE_DWORD when idle, D3DPT_TRIANGLELIST in use
    int Count;                      // vertices written
    unsigned Fvf;                   // constructor argument
    IRenderPipeline* Pipeline;      // AddRef'd
    IVertexBufferManager* VBMgr;    // AddRef'd
    VertexMemoryLock Lock;         // borrowed listing and locked vertices
    int LockedCount;
    BillboardSavedVertex Saved[2];
    unsigned char Flags;            // BillboardBatchFlag bits
    unsigned QuadCounter;
    float u;
    float v;
    unsigned Color;                 // D3DCOLOR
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

