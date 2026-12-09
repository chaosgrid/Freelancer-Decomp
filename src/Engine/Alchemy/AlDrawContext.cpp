// The particle draw side: the draw camera and transform helpers, the buffer hints, the
// pipeline and vertex-buffer thunks, the sin/cos selection, the draw context (begin, submit,
// end, draw) and the appearance batch lists.
// Declared in AlDrawContext.h.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxDrawContext.cpp and Src\Alchemy\Alchemy.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"

// CGenericFXObjectBase's definition, for the batch links; included here rather than in
// AlDrawContext.h to avoid an include cycle.
#include "GenericFXObjectBase.h"
#include "FXParticleAppearance.h"

#include "Ramp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

namespace AlchemyImpl
{
    const unsigned int ALCHEMY_VB_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned long BATCH_LIST_COUNT = 4;
    const char g_DrawContextCpp[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxDrawContext.cpp";
    const char g_MsgEndBeforeBegin[] = "End() called before Begin()\n";
    const char g_MsgMoreVerts[] =
        "MORE vertices submitted to vertex buffer, than requested at lock";
    const char g_MsgMoreIndices[] =
        "MORE indices submitted to vertex buffer, than requested at lock";
    // The dynamic VB and IB capacity checks of AlDrawContext::Begin. As in the original,
    // the text names both overflow cases "vertices".
    const char g_MsgMaxVerticesExceeded[] =
        "Max Vertices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgMaxIndicesExceeded[] =
        "Max Indices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgEndBeforeDraw[] =
        "ALDrawContext::End() must be called before ALDrawContext::Draw()";
    unsigned long g_MaxVertices = 4096;
    unsigned long g_MaxIndices = 8192;
    unsigned long g_DrawMaxVertices = 0;
    unsigned long g_DrawMaxIndices = 0;

    bool g_InDraw = false;
    // The Outer of the descriptor IAlchemy::Initialize receives.
    IDAComponent* g_PipelineOuter = nullptr;
    IRenderPipeline* g_RenderPipeline = nullptr;
    ITextureLibrary2* g_TextureLibrary = nullptr;
    IRPVertexBuffer* g_RpVertexBuffer = nullptr;
    IRPIndexBuffer* g_RpIndexBuffer = nullptr;
    IRPDraw* g_RpDraw = nullptr;
    void* g_VBHandle = nullptr;
    // The camera given as IAlchemy::DrawNodes's first argument, stored before the node walk.
    // The draw code reads its position and view transform, e.g. in the dust fade and the
    // rect appearance's camera-facing axis.
    ICamera* g_DrawCookie = nullptr;
    unsigned long g_DrawCounters[9] = {};
    unsigned char g_UseDynamicVB = 1;
    unsigned char g_CopyToDynamicVB = 1;


    BatchList g_BatchLists[BATCH_LIST_COUNT] = {};


    // One draw context per billboard class, zero-initialised. The original's static
    // initializers zero the in-begin flag and two counters once more, which changes nothing.
    AlDrawContext g_BeamDrawContext = {};
    AlDrawContext g_DustDrawContext = {};
    AlDrawContext g_BasicDrawContext = {};
    AlDrawContext g_OrientedDrawContext = {};
    AlDrawContext g_PerpDrawContext = {};
    AlDrawContext g_RectDrawContext = {};
    void* g_DrawVBHandle = nullptr;


    // DrawNodes forwards the caller's canonical camera through the draw cookie.
    ICamera* DrawCameraFromCookie()
    {
        return g_DrawCookie;
    }

    const Transform* GetDrawCameraTransform()
    {
        ICamera* camera = DrawCameraFromCookie();
        if (camera == nullptr)
            return nullptr;
        return camera->GetViewTransform();
    }

    Vector* TransformPerpBoundsCenter(const Transform& xform, Vector& out,
                                       const Vector& input)
    {
        Vector temporary;
        Shared3DMath()->TransformXform(temporary, xform, input);
        out = temporary;
        return &out;
    }

    Vector* TransformOrientedBoundsCenter(const Transform& xform, Vector& out,
                                           const Vector& input)
    {
        Shared3DMath()->TransformXform(out, xform, input);
        return &out;
    }

    Transform* ComputeGeneralInverseTransform(const Transform& source,
                                              Transform& out, float& outW)
    {
        Transform temporary;
        Shared3DMath()->GeneralInverse(temporary, outW, source);
        out = temporary;
        return &out;
    }

    static unsigned long MaxSignedDword(unsigned long left, unsigned long right)
    {
        return (long)left > (long)right ? left : right;
    }

    // The VB hint and draw-context limit have distinct initial values.
    // Retail: 0x06202260
    static void SetAlchemyMaxVertices(unsigned long value)
    {
        g_MaxVertices = value;
        g_DrawMaxVertices = value;
    }

    // The IB hint and draw-context limit have distinct initial values.
    // Retail: 0x06202270
    static void SetAlchemyMaxIndices(unsigned long value)
    {
        g_MaxIndices = value;
        g_DrawMaxIndices = value;
    }

    // Products wrap to 32 bits before the signed comparisons.
    // Basic/Rect/Perp/Oriented/Dust use *4/*6; Beam uses *5/*0x18.
    // Retail: 0x06203480
    void ComputeDrawBufferHints()
    {
        unsigned long vertices = g_Defaults.BasicPoolSize * 4;
        unsigned long indices = g_Defaults.BasicPoolSize * 6;
        vertices = MaxSignedDword(vertices, g_Defaults.RectPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.RectPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.PerpPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.PerpPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.OrientedPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.OrientedPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.DustPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.DustPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.BeamPoolSize * 5);
        indices = MaxSignedDword(indices, g_Defaults.BeamPoolSize * 0x18);
        SetAlchemyMaxVertices(vertices);
        SetAlchemyMaxIndices(indices);
    }


    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->SelectVB(handle);
    }

    Genresult CallSetRenderState(IRenderPipeline* pipeline, int state, int value)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }

    Genresult CallUnlockVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->UnlockVB(handle);
    }

    Genresult CallUnlockIB(IRPIndexBuffer* ib, void* handle)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->UnlockIB(handle);
    }

    // AlDrawContext::Draw passes the offset the VB Lock returned as the base vertex index.
    Genresult CallSelectIB(IRPIndexBuffer* ib, void* handle, unsigned int baseVertexIndex)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->SelectIB(handle, baseVertexIndex, 0, 0);
    }

    Genresult CallDrawIndexed(IRPDraw* draw, unsigned long prim, unsigned int minIndex,
                              unsigned int numVerts, unsigned int startIndex, unsigned int count)
    {
        if (draw == nullptr)
            return GR_GENERIC;
        return draw->DrawIndexedPrimitive(prim, minIndex, numVerts,
                                                                  startIndex, count);
    }

    // MulTransform of the shared math engine (the one Acquire3DMath hands out) into a local,
    // then a copy to out. Callers: the beam, dust, basic, mesh and oriented draws.
    // Retail: 0x06208640
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b)
    {
        Transform result;
        Shared3DMath()->MulTransform(result, *a, b);
        *out = result;
    }

    // A vertex count above the requested count (signed) returns the requested count and
    // writes nothing; otherwise the vertex is written, the write pointer and the count
    // advance, and the count before the increment is returned. No null test on the write
    // pointer.
    // Retail: 0x06208aa0
    unsigned short AlDrawContext::SubmitVertex(float x, float y, float z, unsigned long diffuse,
                                               float u, float v)
    {
        const long count = VertCount;
        if (count > (long)m_RequestedVerts)
            return (unsigned short)m_RequestedVerts;
        AlchemyVertex* const vert = LockedVerts;
        vert->x = x;
        vert->y = y;
        vert->z = z;
        vert->Diffuse = diffuse;
        vert->u = u;
        vert->v = v;
        LockedVerts = vert + 1;
        VertCount = (unsigned short)(count + 1);
        return (unsigned short)count;
    }

    // Two triangles (i0, i1, i2) and (i2, i1, i3); nothing is written when they do not fit
    // the requested index count (signed comparison).
    // Retail: 0x06208b50
    void AlDrawContext::SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2,
                                          unsigned short i3)
    {
        if ((long)m_IndexCount + 5 > (long)m_RequestedIndices)
            return;
        unsigned short* const index = m_LockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        index[3] = i2;
        index[4] = i1;
        index[5] = i3;
        m_IndexCount = (unsigned short)(m_IndexCount + 6);
        m_PrimCount = (unsigned short)(m_PrimCount + 2);
        m_LockedIndices = index + 6;
    }

    // One triangle; nothing is written when it does not fit the requested index count
    // (signed comparison).
    // Retail: 0x06208b00
    void AlDrawContext::SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2)
    {
        if ((long)m_IndexCount + 2 > (long)m_RequestedIndices)
            return;
        unsigned short* const index = m_LockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        m_IndexCount = (unsigned short)(m_IndexCount + 3);
        m_PrimCount = (unsigned short)(m_PrimCount + 1);
        m_LockedIndices = index + 3;
    }

    // Scalar SSE intrinsics keep every multiply and add at float precision and the
    // truncating conversion's out-of-range result, without C++ conversion UB.
    // Retail: 0x0623f590
    static void ComputeSinCosSse(float angleRadians, float* out)
    {
        const unsigned long angleBits = BitCast<unsigned long>(angleRadians);
        const unsigned long absBits = angleBits & 0x7FFFFFFF;
        const float absAngle = BitCast<float>(absBits);
        __m128 cosValue = _mm_load_ss(&absAngle);
        cosValue = _mm_mul_ss(cosValue, _mm_set_ss(BitCast<float>(0x3F22F983u)));
        __m128 sinValue = cosValue;
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(1.0f));
        const int cosQuadrant = _mm_cvtt_ss2si(cosValue);
        const int sinQuadrant = _mm_cvtt_ss2si(sinValue);
        const unsigned long cosSign =
            ((unsigned long)cosQuadrant << 30) & 0x80000000;
        const unsigned long sinSign = (angleBits & 0x80000000) ^
            (((unsigned long)sinQuadrant << 30) & 0x80000000);
        const __m128 cosQuadrantFloat = _mm_cvtsi32_ss(_mm_setzero_ps(), cosQuadrant);
        const __m128 sinQuadrantFloat = _mm_cvtsi32_ss(_mm_setzero_ps(), sinQuadrant);
        cosValue = _mm_sub_ss(cosValue, cosQuadrantFloat);
        if ((cosQuadrant & 1) != 0)
            cosValue = _mm_sub_ss(_mm_set_ss(1.0f), cosValue);
        sinValue = _mm_sub_ss(sinValue, sinQuadrantFloat);
        if ((sinQuadrant & 1) != 0)
            sinValue = _mm_sub_ss(_mm_set_ss(1.0f), sinValue);

        __m128 cosFactor = cosValue;
        cosValue = _mm_mul_ss(cosValue, cosValue);
        __m128 sinFactor = sinValue;
        sinValue = _mm_mul_ss(sinValue, sinValue);
        BitCopy(out[0], cosSign);
        const __m128 cosSquare = cosValue;
        cosValue = _mm_mul_ss(cosValue, _mm_set_ss(BitCast<float>(0xBB996966)));
        const __m128 sinSquare = sinValue;
        sinValue = _mm_mul_ss(sinValue, _mm_set_ss(BitCast<float>(0xBB996966)));
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0x3DA335E3u)));
        BitCopy(out[1], sinSign);
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0x3DA335E3u)));
        cosValue = _mm_mul_ss(cosValue, cosSquare);
        const __m128 cosSignValue = _mm_load_ss(&out[0]);
        sinValue = _mm_mul_ss(sinValue, sinSquare);
        const __m128 sinSignValue = _mm_load_ss(&out[1]);
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0xBF255DE7)));
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0xBF255DE7)));
        cosValue = _mm_mul_ss(cosValue, cosSquare);
        cosFactor = _mm_or_ps(cosFactor, cosSignValue);
        sinValue = _mm_mul_ss(sinValue, sinSquare);
        sinFactor = _mm_or_ps(sinFactor, sinSignValue);
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0x3FC90FDBu)));
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0x3FC90FDBu)));
        cosValue = _mm_mul_ss(cosValue, cosFactor);
        sinValue = _mm_mul_ss(sinValue, sinFactor);
        _mm_store_ss(&out[0], cosValue);
        _mm_store_ss(&out[1], sinValue);
    }

    // Cos to output[0], sin to output[1]. The original uses the x87 cosine and sine;
    // the CRT functions can differ in the last bit and for |angleRadians| >= 2^63
    // (docs/deviations.md, "alchemy.dll: sine and cosine of the particle angle on
    // CPUs without SSE come from the CRT").
    // Retail: 0x0623f6b0
    static void ComputeSinCosFpu(float angleRadians, float* output)
    {
        output[0] = std::cos(angleRadians);
        output[1] = std::sin(angleRadians);
    }

    FnAlchemySinCosFn g_AlchemySinCos = ComputeSinCosFpu;

    // CPUID leaf 1, EDX bit 25: SSE.
    const int CPUID_FEATURE_SSE = 0x02000000;

    void SelectAlchemyMathImplementation()
    {
        int cpuInfo[4];
        __cpuid(cpuInfo, 1);
        if ((cpuInfo[3] & CPUID_FEATURE_SSE) != 0)
            g_AlchemySinCos = ComputeSinCosSse;
    }

    // The requested counts are stored before the capacity checks (signed comparisons); an
    // overflow reports through FDUMP and returns false, leaving the counters and the locked
    // pointers as they were. Otherwise the VB handle goes to g_DrawVBHandle (one module
    // global shared by the six contexts), the counters and offsets are reset, and the VB
    // and the IB are locked, both always. True only when both locks succeed.
    // Retail: 0x06240f50
    bool AlDrawContext::Begin(unsigned long primitive, unsigned long verts, unsigned long indices)
    {
        m_RequestedVerts = verts;
        m_RequestedIndices = indices;
        if ((long)g_DrawMaxVertices < (long)verts)
        {
            char message[256];
            _snprintf(message, sizeof(message), g_MsgMaxVerticesExceeded, verts,
                      g_DrawMaxVertices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(0x76, message);
            return false;
        }
        if ((long)g_DrawMaxIndices < (long)indices)
        {
            char message[256];
            _snprintf(message, sizeof(message), g_MsgMaxIndicesExceeded, indices,
                      g_DrawMaxIndices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(0x7D, message);
            return false;
        }

        m_InBegin = 1;
        g_DrawVBHandle = g_InitializedAlchemy->GetVertexBufferHandle();
        m_Prim = primitive;
        m_IndexCount = 0;
        VertCount = 0;
        m_VBOffset = 0;
        m_IBOffset = 0;
        const Genresult vbLock = g_RpVertexBuffer->LockVB(
            g_DrawVBHandle, &m_VBOffset, reinterpret_cast<void**>(&LockedVerts), verts);
        const Genresult ibLock =
            g_RpIndexBuffer
                ->LockIB(reinterpret_cast<void*>((unsigned int)(-1)),
                         &m_IBOffset, reinterpret_cast<void**>(&m_LockedIndices), indices);
        return vbLock >= 0 && ibLock >= 0;
    }

    // Without Begin: FDUMP and return 0. Unlocks the VB and the IB; more vertices or more
    // indices than requested (signed comparisons) report through FDUMP and zero
    // m_IndexCount. Returns m_IndexCount.
    // Retail: 0x06241070
    unsigned long AlDrawContext::End()
    {
        if (m_InBegin == 0)
        {
            FdumpDrawContextError(0x9E, g_MsgEndBeforeBegin);
            return 0;
        }
        CallUnlockVB(g_RpVertexBuffer, g_DrawVBHandle);
        CallUnlockIB(g_RpIndexBuffer, reinterpret_cast<void*>((unsigned int)(-1)));
        if ((long)m_RequestedVerts < (long)VertCount)
        {
            FdumpDrawContextError(0xA9, g_MsgMoreVerts);
            m_IndexCount = 0;
        }
        if ((long)m_RequestedIndices < (long)m_IndexCount)
        {
            FdumpDrawContextError(0xB1, g_MsgMoreIndices);
            m_IndexCount = 0;
        }
        m_InBegin = 0;
        return m_IndexCount;
    }

    // Inside Begin: FDUMP and return GR_GENERIC. A failed VB or IB select returns GR_OK
    // without drawing; the VB offset is the base vertex index and the IB offset the start
    // index of DrawIndexedPrimitive.
    // Retail: 0x06241180
    Genresult AlDrawContext::Draw()
    {
        if (m_InBegin != 0)
        {
            FdumpDrawContextError(0xC2, g_MsgEndBeforeDraw);
            return GR_GENERIC;
        }
        if (CallSelectVB(g_RpVertexBuffer, g_DrawVBHandle) < 0)
            return GR_OK;
        if (CallSelectIB(g_RpIndexBuffer, reinterpret_cast<void*>((unsigned int)(-1)),
                         m_VBOffset) < 0)
            return GR_OK;
        CallDrawIndexed(g_RpDraw, m_Prim, 0, VertCount, m_IBOffset,
                        m_IndexCount);
        return GR_OK;
    }

    // The four records zeroed, as at load and in BeginDraw. The list holds no references
    // (EnqueueAppearanceToList does not AddRef), so there is nothing to release.
    void ClearBatchLists()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            g_BatchLists[list].Head = nullptr;
            g_BatchLists[list].Tail = nullptr;
            g_BatchLists[list].Count = 0;
        }
    }

    // Helpers local to this file.
    namespace
    {
        CGenericFXObjectBase* BatchLinksOf(IGenericFx* appearance)
        {
            return static_cast<CGenericFXObjectBase*>(appearance);
        }
    } // namespace

    // Also the body of IAlchemy::EnqueueAppearance: append to list[listIndex] through the
    // appearance's own links. No bounds check, no null check, no AddRef.
    // Retail: 0x06201c70
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance)
    {
        BatchList& list = g_BatchLists[listIndex];
        IGenericFx* node = AsFXNode(appearance);
        IGenericFx* oldTail = list.Tail;
        list.Tail = node;
        if (oldTail == nullptr)
            list.Head = node;
        else
            BatchLinksOf(oldTail)->BatchNext = node;
        BatchLinksOf(node)->BatchNext = nullptr;
        BatchLinksOf(node)->SetBatchPrev(oldTail);
        list.Count += 1;
        return GR_OK;
    }

    // Called from EndDraw when the batcher is on. For each of the four lists with a head:
    // sum the queued vertex and index counts over the list (the locals zeroed before each
    // call), BeginBatchedDraw on the head (result ignored), FillBatchedGeometry on every
    // member, head first, then EndBatchedDraw on the head. The lists are not cleared here;
    // BeginDraw clears them.
    // Retail: 0x06201cc0
    void FlushAppearanceBatches()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            IGenericFx* head = g_BatchLists[list].Head;
            if (head == nullptr)
                continue;
            unsigned long totalVerts = 0;
            unsigned long totalIndices = 0;
            IGenericFx* member = head;
            while (member != nullptr)
            {
                unsigned long verts = 0;
                unsigned long indices = 0;
                member->GetQueuedVertCount(&verts);
                member->GetQueuedIndexCount(&indices);
                totalVerts += verts;
                totalIndices += indices;
                member = BatchLinksOf(member)->BatchNext;
            }
            head->BeginBatchedDraw(totalVerts, totalIndices);
            member = head;
            while (member != nullptr)
            {
                member->FillBatchedGeometry();
                member = BatchLinksOf(member)->BatchNext;
            }
            head->EndBatchedDraw();
        }
    }
} // namespace AlchemyImpl
