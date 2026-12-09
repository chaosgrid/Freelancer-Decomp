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
    // Four {head, tail, count} records. The list is intrusive: EnqueueAppearanceToList links
    // the appearance itself through CGenericFXObjectBase::m_BatchPrev / BatchNext, with no
    // AddRef. The records are zeroed at load and by BeginDraw when the batcher is on, never
    // by the flush.
    struct BatchList
    {
        IGenericFx* Head;
        IGenericFx* Tail;
        unsigned long Count;
    };

    struct AlchemyVertex;

    // The draw context of one billboard class (six globals, see g_BeamDrawContext and its
    // siblings below): Begin locks the dynamic VB and IB, the Submit calls write one draw's
    // vertices and indices, End unlocks and Draw draws. m_PrimCount counts the primitives
    // written (quad stores add 2, triangle stores 1); each class's per-frame update zeroes it
    // and nothing in alchemy.dll reads it. Draw hands the VB offset to SelectIB as the base
    // vertex and the IB offset to DrawIndexedPrimitive as the start index. The VB handle
    // Begin fetches is not per context: it is the module global g_DrawVBHandle, shared by
    // all six.
    struct AlDrawContext
    {
        bool Begin(unsigned long primitive, unsigned long verts, unsigned long indices);
        unsigned long End();
        Genresult Draw();
        unsigned short SubmitVertex(float x, float y, float z, unsigned long diffuse, float u, float v);
        void SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);
        void SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2);

        // Zeroes the primitive counter, as each per-frame update does.
        void ResetPrimCounters()
        {
            m_PrimCount = 0;
        }
        unsigned long GetRequestedVerts() const { return m_RequestedVerts; }

    private:
        unsigned long m_Prim;
    public:
        unsigned short VertCount;
    private:
        unsigned short m_IndexCount;
        unsigned char m_InBegin;
        // The original has a word here that each per-frame update zeroes; nothing reads it.
        unsigned short m_PrimCount;
    public:
        AlchemyVertex* LockedVerts;
    private:
        unsigned short* m_LockedIndices;
        unsigned long m_RequestedVerts;
        unsigned long m_RequestedIndices;
        unsigned int m_VBOffset;
        unsigned int m_IBOffset;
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
    extern const unsigned long BATCH_LIST_COUNT;
    extern const char g_DrawContextCpp[];
    extern const char g_MsgEndBeforeBegin[];
    extern const char g_MsgMoreVerts[];
    extern const char g_MsgMoreIndices[];
    extern const char g_MsgEndBeforeDraw[];
    extern unsigned long g_MaxVertices;
    extern unsigned long g_MaxIndices;

    extern bool g_InDraw;
    extern IDAComponent* g_PipelineOuter;
    extern IRenderPipeline* g_RenderPipeline;
    extern ITextureLibrary2* g_TextureLibrary;
    extern IRPVertexBuffer* g_RpVertexBuffer;
    extern IRPIndexBuffer* g_RpIndexBuffer;
    extern IRPDraw* g_RpDraw;
    extern void* g_VBHandle;
    extern ICamera* g_DrawCookie;
    extern unsigned long g_DrawCounters[9];
    extern unsigned char g_UseDynamicVB;
    extern unsigned char g_CopyToDynamicVB;

    extern BatchList g_BatchLists[];

    // The six draw contexts and the VB handle AlDrawContext::Begin fetches for all of them.
    extern AlDrawContext g_BeamDrawContext;
    extern AlDrawContext g_DustDrawContext;
    extern AlDrawContext g_BasicDrawContext;
    extern AlDrawContext g_OrientedDrawContext;
    extern AlDrawContext g_PerpDrawContext;
    extern AlDrawContext g_RectDrawContext;
    extern void* g_DrawVBHandle;

    ICamera* DrawCameraFromCookie();
    const Transform* GetDrawCameraTransform();
    // ComputeGeneralInverseTransform: CI3DMathEngine::GeneralInverse on a 12-float
    // transform; used by oriented/perp/rect.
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
    // out = CI3DMathEngine::MulTransform(a, b), 12-float transforms.
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b);
    void ClearBatchLists();
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance);
    void FlushAppearanceBatches();
    // g_AlchemySinCos: ComputeSinCosFpu (cos -> out[0], sin -> out[1]); ComputeSinCosSse when
    // the CPU has SSE.
    using FnAlchemySinCosFn = void (*)(float, float*);
    extern FnAlchemySinCosFn g_AlchemySinCos;
    void SelectAlchemyMathImplementation();
}
