// The draw side of the effects: the batch lists, AlDrawContext and the particle vertex
// AlchemyVertex, and the declarations of the draw functions, thunks and draw globals (defined
// in AlDrawContext.cpp).
//
// Not standalone: included from AlchemyInternal.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

struct ICamera;  // DrawCameraFromCookie

namespace AlchemyImpl
{
    // DAT_062578b4: four {head, tail, count} records, stride 0xc. The list is intrusive:
    // FUN_06201c70 / LAB_06202480 link the appearance itself through its outer +4 (prev)
    // and +8 (next) -- CGenericFXObjectBase::m_BatchPrev / m_BatchNext here -- with no
    // AddRef. The records are zeroed at load (LAB_06201030) and by BeginDraw when the
    // batcher is on, never by the flush.
    struct BatchList
    {
        IGenericFx* Head;
        IGenericFx* Tail;
        unsigned long Count;
    };

    // The draw context FUN_06240f50 (begin) / FUN_06241070 (end) / FUN_06241180 (draw) take in
    // ECX. Retail has six of them, one per billboard class, in .data (see g_BeamDrawContext and
    // siblings below); fields in retail order:
    //   +0x00 primitive type, +0x04 / +0x06 vertex / index counters (u16), +0x08 in-begin
    //   flag (byte), +0x0a / +0x0c u16 counters (+0x0c = primitives written: quad stores add 2,
    //   triangle stores 1; both are zeroed by each class's per-frame update and by the
    //   __xc initializer FUN_06240f40 -- neither has a reader in alchemy.dll), +0x10 / +0x14
    //   locked vertex / index write pointers, +0x18 / +0x1c requested vertex / index counts,
    //   +0x20 / +0x24 the offsets the VB and IB Lock calls return (Draw hands the VB offset to
    //   SelectIB as the base vertex and the IB offset to DrawIndexedPrimitive as the start
    //   index). The VB handle Begin fetches is NOT per context: it is the module global
    //   DAT_06257bd4 (g_DrawVBHandle), shared by all six.
    struct AlchemyVertex;

    struct AlDrawContext
    {
        // FUN_06240f50 (thiscall, RET 0xc).
        bool Begin(unsigned long primitive, unsigned long verts, unsigned long indices);
        // FUN_06241070 (thiscall).
        unsigned long End();
        // FUN_06241180 (thiscall).
        Genresult Draw();
        // FUN_06208aa0 (thiscall, RET 0x18).
        unsigned short SubmitVertex(float x, float y, float z, unsigned long diffuse, float u, float v);
        // FUN_06208b50 (thiscall, RET 0x10).
        void SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);
        // FUN_06208b00 (thiscall, RET 0xc).
        void SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2);

    public:
        unsigned short GetVertCount() const { return m_VertCount; }
        void SetVertCount(unsigned short value) { m_VertCount = value; }
        // One more vertex written.
        void StepVertCount() { ++m_VertCount; }
        // Zeroes Field_0xA and the primitive counter, as each per-frame update does.
        void ResetPrimCounters()
        {
            Field_0xA = 0;
            m_PrimCount = 0;
        }
        AlchemyVertex* GetLockedVerts() const { return m_LockedVerts; }
        void SetLockedVerts(AlchemyVertex* value) { m_LockedVerts = value; }
        unsigned long GetRequestedVerts() const { return m_RequestedVerts; }

    private:
        unsigned long m_Prim;          // +0x00
        unsigned short m_VertCount;    // +0x04
        unsigned short m_IndexCount;   // +0x06
        unsigned char m_InBegin;      // +0x08
        unsigned short Field_0xA;    // +0x0a zeroed with m_PrimCount by each per-frame update and the __xc init
                                     // FUN_06240f40; never read
        unsigned short m_PrimCount;    // +0x0c
        AlchemyVertex* m_LockedVerts;    // +0x10
        unsigned short* m_LockedIndices;  // +0x14
        unsigned long m_RequestedVerts;   // +0x18
        unsigned long m_RequestedIndices; // +0x1c
        unsigned int m_VBOffset;       // +0x20
        unsigned int m_IBOffset;       // +0x24
    };

    struct AlchemyVertex
    {
        float x;
        float y;
        float z;
        unsigned long Diffuse;
        float u;
        float v;
    };

    extern const unsigned int ALCHEMY_VB_FVF; // D3DFVF_XYZ|DIFFUSE|TEX1
    extern const unsigned long BATCH_LIST_COUNT; // DAT_062578b4 .. DAT_062578e4 stride 0xC
    extern const char g_DrawContextCpp[];
    extern const char g_MsgEndBeforeBegin[];
    extern const char g_MsgMoreVerts[];
    extern const char g_MsgMoreIndices[];
    extern const char g_MsgEndBeforeDraw[];
    extern unsigned long g_MaxVertices; // FUN_06202260 / DAT_06255064
    extern unsigned long g_MaxIndices;  // FUN_06202270 / DAT_06255068

    extern bool g_InDraw;              // DAT_06257918
    extern IDAComponent* g_PipelineOuter;   // DAT_0625790c desc+8
    extern IRenderPipeline* g_RenderPipeline;  // DAT_06257bc0
    extern ITextureLibrary2* g_TextureLibrary;  // DAT_06257bbc
    extern IRPVertexBuffer* g_RpVertexBuffer;  // DAT_06257bc4
    extern IRPIndexBuffer* g_RpIndexBuffer;   // DAT_06257bc8
    extern IRPDraw* g_RpDraw;          // DAT_06257bcc
    extern void* g_VBHandle;                // DAT_0625791c
    extern ICamera* g_DrawCookie;            // DAT_06257908
    extern unsigned long g_DrawCounters[9];       // DAT_062578e4
    extern unsigned char g_DrawFlagA;             // DAT_06255060
    extern unsigned char g_DrawFlagB;             // DAT_06255061

    extern BatchList g_BatchLists[];

    // The six draw contexts (each FUN_06240f40-initialised from the __xc table) and the VB
    // handle FUN_06240f50 snapshots for all of them.
    extern AlDrawContext g_BeamDrawContext;     // DAT_0625792c
    extern AlDrawContext g_DustDrawContext;     // DAT_0625797c
    extern AlDrawContext g_BasicDrawContext;    // DAT_062579dc
    extern AlDrawContext g_OrientedDrawContext; // DAT_06257a74
    extern AlDrawContext g_PerpDrawContext;     // DAT_06257aec
    extern AlDrawContext g_RectDrawContext;     // DAT_06257b40
    extern void* g_DrawVBHandle;                 // DAT_06257bd4

    ICamera* DrawCameraFromCookie();
    const Transform* GetDrawCameraTransform();
    // ComputeGeneralInverseTransform is FUN_0622d2e0: CI3DMathEngine::GeneralInverse
    // (vtable+0x5c) on a 12-float transform; used by oriented/perp/rect.
    Vector* TransformOrientedBoundsCenter(const Transform& xform, Vector& out,
                                           const Vector& input);
    Vector* TransformPerpBoundsCenter(const Transform& xform, Vector& out,
                                       const Vector& input);
    Transform* ComputeGeneralInverseTransform(const Transform& source,
                                              Transform& out, float& outW);
    void ComputeDrawBufferHints();

    // ---- Generic COM/VB call-thunk helpers -----------------------------------
    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle);
    Genresult CallSetRenderState(IRenderPipeline* pipeline, int state, int value);
    Genresult CallUnlockVB(IRPVertexBuffer* vb, void* handle);
    Genresult CallUnlockIB(IRPIndexBuffer* ib, void* handle);
    Genresult CallSelectIB(IRPIndexBuffer* ib, void* handle, unsigned int baseVertexIndex);
    Genresult CallDrawIndexed(IRPDraw* draw, unsigned long prim, unsigned int minIndex,
                              unsigned int numVerts, unsigned int startIndex, unsigned int count);
    // FUN_06208640: Out = CI3DMathEngine::MulTransform(A, B), 12-float transforms.
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b);
    void ClearBatchLists();
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance);
    void FlushAppearanceBatches();
    // g_AlchemySinCos: FUN_0623f6b0 (cos -> Out[0], sin -> Out[1]); FUN_0623f590 when the CPU
    // has SSE.
    using FnAlchemySinCosFn = void (*)(float, float*);
    extern FnAlchemySinCosFn g_AlchemySinCos;
    void SelectAlchemyMathImplementation();
}
