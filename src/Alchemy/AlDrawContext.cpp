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
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

// CGenericFXObjectBase's definition, for IntegratePool / ApplyFieldsToPool (its friends);
// included here rather than in AlDrawContext.h to avoid an include cycle.
#include "GenericFXObjectBase.h"
#include "FXParticleAppearance.h" // ParticleAppRecord (the g_PoolParticle record)

// The concrete ramp classes the node-lib readers construct with `new`, as retail does
// (FUN_06229eb0 / FUN_06229f00 children, the FUN_06227c70 IAnimatedSingle children).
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
    const unsigned long BATCH_LIST_COUNT = 4; // DAT_062578b4 .. DAT_062578e4 stride 0xC
    const char g_DrawContextCpp[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxDrawContext.cpp";
    const char g_MsgEndBeforeBegin[] = "End() called before Begin()\n";
    const char g_MsgMoreVerts[] =
        "MORE vertices submitted to vertex buffer, than requested at lock";
    const char g_MsgMoreIndices[] =
        "MORE indices submitted to vertex buffer, than requested at lock";
    // FUN_06240f50 0x76/0x7d — DynamicVB/IB capacity pre-checks in Begin().
    // Retail's own text names both overflow cases "vertices" (copy-paste in
    // the retail message table itself); kept byte-accurate.
    const char g_MsgMaxVerticesExceeded[] =
        "Max Vertices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgMaxIndicesExceeded[] =
        "Max Indices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgEndBeforeDraw[] =
        "ALDrawContext::End() must be called before ALDrawContext::Draw()";
    unsigned long g_MaxVertices = 4096; // FUN_06202260 / DAT_06255064
    unsigned long g_MaxIndices = 8192;  // FUN_06202270 / DAT_06255068
    unsigned long g_DrawMaxVertices = 0; // DAT_06257bd8
    unsigned long g_DrawMaxIndices = 0;  // DAT_06257bdc

    bool g_InDraw = false;              // DAT_06257918
    IDAComponent* g_PipelineOuter = nullptr;   // DAT_0625790c desc+8
    IRenderPipeline* g_RenderPipeline = nullptr;  // DAT_06257bc0
    ITextureLibrary2* g_TextureLibrary = nullptr;  // DAT_06257bbc
    IRPVertexBuffer* g_RpVertexBuffer = nullptr;  // DAT_06257bc4
    IRPIndexBuffer* g_RpIndexBuffer = nullptr;   // DAT_06257bc8
    IRPDraw* g_RpDraw = nullptr;          // DAT_06257bcc
    void* g_VBHandle = nullptr;                // DAT_0625791c
    void* g_IBHandle = nullptr;
    // DAT_06257908: the camera, stored from IAlchemy::DrawNodes's first argument
    // (LAB_06201910) before the node walk. Retail dereferences it as a COM object
    // (vt+0xc position, +0x10, +0x40; see DrawCameraFromCookie), e.g. in the dust fade
    // (FUN_0620fcb0) and rect's camera-facing axis (FUN_06238a70). Kept as an integer;
    // the pointer round-trips on the Win32 target.
    unsigned long g_DrawCookie = 0;            // DAT_06257908
    unsigned long g_DrawCounters[9] = {};      // DAT_062578e4
    unsigned char g_DrawFlagA = 1;             // DAT_06255060
    unsigned char g_DrawFlagB = 1;             // DAT_06255061


    BatchList g_BatchLists[BATCH_LIST_COUNT] = {};


    // Zero-initialised .data, then FUN_06240f40 from the __xc table (0x06204ec5 beam,
    // 0x0620f5d5 dust, 0x06215d55 basic, 0x0622bb95 oriented, 0x062329d5 perp, 0x06238025
    // rect) zeroes +8 / +0xa / +0xc again -- no observable difference on zeroed storage.
    AlDrawContext g_BeamDrawContext = {};     // DAT_0625792c
    AlDrawContext g_DustDrawContext = {};     // DAT_0625797c
    AlDrawContext g_BasicDrawContext = {};    // DAT_062579dc
    AlDrawContext g_OrientedDrawContext = {}; // DAT_06257a74
    AlDrawContext g_PerpDrawContext = {};     // DAT_06257aec
    AlDrawContext g_RectDrawContext = {};     // DAT_06257b40
    void* g_DrawVBHandle = nullptr;            // DAT_06257bd4


    // DrawNodes forwards the caller's canonical camera through the draw cookie.
    ICamera* DrawCameraFromCookie()
    {
        return reinterpret_cast<ICamera*>(g_DrawCookie);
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

    // FUN_06202260: the VB hint and draw-context limit have distinct initial values.
    static void SetAlchemyMaxVertices(unsigned long value)
    {
        g_MaxVertices = value;
        g_DrawMaxVertices = value;
    }

    // FUN_06202270: the IB hint and draw-context limit have distinct initial values.
    static void SetAlchemyMaxIndices(unsigned long value)
    {
        g_MaxIndices = value;
        g_DrawMaxIndices = value;
    }

    // FUN_06203480: products wrap to 32 bits before the signed JLE/JG comparisons.
    // Basic/Rect/Perp/Oriented/Dust use *4/*6; Beam uses *5/*0x18.
    void ComputeDrawBufferHints()
    {
        unsigned long vertices = g_Defaults.basicPoolSize * 4;
        unsigned long indices = g_Defaults.basicPoolSize * 6;
        vertices = MaxSignedDword(vertices, g_Defaults.rectPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.rectPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.perpPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.perpPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.orientedPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.orientedPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.dustPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.dustPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.beamPoolSize * 5);
        indices = MaxSignedDword(indices, g_Defaults.beamPoolSize * 0x18);
        SetAlchemyMaxVertices(vertices);
        SetAlchemyMaxIndices(indices);
    }


    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->SelectVB(handle);
    }

    Genresult CallGetRenderState(IRenderPipeline* pipeline, int state, int* out)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->GetRenderState((D3DRENDERSTATETYPE)state, out);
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

    // FUN_06241180 0x062411ee pushes (-1, [ctx+0x20], 0, 0): the base vertex index is the
    // offset the VB Lock returned.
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

    // FUN_06208640, __thiscall with this = A, RET 8 (Out, B): MulTransform (math engine
    // vt+0x1c, lazily cached in DAT_06257978 -- the same engine Acquire3DMath hands out)
    // into a stack local, then a 12-dword copy to Out. Callers: beam 0x0620592d, dust
    // 0x0620fd3f, basic 0x06216629, mesh 0x062253a9, oriented 0x0622d079.
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b)
    {
        Transform result;
        Shared3DMath()->MulTransform(result, *a, b);
        *out = result;
    }

    // FUN_06244f30 (the frame lookup the draws make) is FXTextureWrapper::LookupFrame
    // (GenericFXObjectBase.cpp).

    // FUN_06208aa0 (thiscall on a draw context, RET 0x18), 0x06208aa0..0x06208af4:
    //   (u16 count at +4, zero-extended) > [+0x18] (signed JG) -> return (u16)[+0x18], nothing
    //   written; else the 6 dwords go to [+0x10], [+0x10] += 0x18, [+4] += 1, return the count
    //   before the increment. No null test on the write pointer.
    unsigned short AlDrawContext::SubmitVertex(float x, float y, float z, unsigned long diffuse,
                                               float u, float v)
    {
        const long count = m_VertCount;
        if (count > (long)m_RequestedVerts)
            return (unsigned short)m_RequestedVerts;
        AlchemyVertex* const vert = m_LockedVerts;
        vert->x = x;
        vert->y = y;
        vert->z = z;
        vert->diffuse = diffuse;
        vert->u = u;
        vert->v = v;
        m_LockedVerts = vert + 1;
        m_VertCount = (unsigned short)(count + 1);
        return (unsigned short)count;
    }

    // FUN_06208b50 (thiscall, RET 0x10), 0x06208b50..0x06208bb2: (u16 [+6]) + 5 > [+0x1c]
    // (signed JG) -> nothing; else indices I0, I1, I2, I2, I1, I3 at [+0x14], [+6] += 6,
    // [+0xc] += 2, [+0x14] += 12.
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

    // FUN_06208b00 (thiscall, RET 0xc), 0x06208b00..0x06208b45: (u16 [+6]) + 2 > [+0x1c]
    // (signed JG) -> nothing; else indices I0, I1, I2 at [+0x14], [+6] += 3, [+0xc] += 1,
    // [+0x14] += 6.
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

    // FUN_0623f590. Scalar SSE intrinsics preserve each MULSS/ADDSS store
    // precision and CVTTSS2SI's indefinite result, without C++ conversion UB.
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

    // FUN_0623f6b0: cos to Output[0], sin to Output[1]. Retail uses FCOS and FSIN;
    // the CRT functions can differ in the last bit and for |AngleRadians| >= 2^63
    // (docs/deviations.md, "alchemy.dll: sine and cosine of the particle angle on
    // CPUs without SSE come from the CRT").
    static void ComputeSinCosFpu(float angleRadians, float* output)
    {
        output[0] = std::cos(angleRadians);
        output[1] = std::sin(angleRadians);
    }

    FnAlchemySinCosFn g_AlchemySinCos = ComputeSinCosFpu; // PTR_FUN_062572a0

    // CPUID leaf 1, EDX bit 25: SSE.
    const int CPUID_FEATURE_SSE = 0x02000000;

    void SelectAlchemyMathImplementation()
    {
        int cpuInfo[4];
        __cpuid(cpuInfo, 1);
        if ((cpuInfo[3] & CPUID_FEATURE_SSE) != 0)
            g_AlchemySinCos = ComputeSinCosSse;
    }

    // FUN_06240f50 (thiscall on a draw context):
    //   [+0x18] = verts, [+0x1c] = indices -- stored before the capacity checks;
    //   DAT_06257bd8 (max verts) < verts -> FDUMP 0x76 "Max Vertices exceeded", false;
    //   DAT_06257bdc (max indices) < indices -> FDUMP 0x7d, false (signed JGE both);
    //   [+8] = 1; DAT_06257bd4 = VB handle ([DAT_06257bb8] IAlchemy vt+0x88, whose body
    //     LAB_062024e0 returns DAT_0625791c = g_VBHandle; DAT_06257bd4 is ONE module global
    //     shared by the six contexts, g_DrawVBHandle);
    //   [+0] = prim, [+4] = [+6] = 0, [+0x20] = [+0x24] = 0;
    //   VB vt+0x1c Lock(DAT_06257bd4, &[+0x20], &[+0x10], verts);
    //   IB vt+0x1c Lock(-1, &[+0x24], &[+0x14], indices) -- both always called;
    //   true (AL = 1) only when both results are >= 0, else false.
    // Both overflow returns leave the counters and the locked pointers as they were.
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
        m_VertCount = 0;
        m_VBOffset = 0;
        m_IBOffset = 0;
        const Genresult vbLock = g_RpVertexBuffer->LockVB(
            g_DrawVBHandle, &m_VBOffset, reinterpret_cast<void**>(&m_LockedVerts), verts);
        const Genresult ibLock =
            g_RpIndexBuffer
                ->LockIB(reinterpret_cast<void*>((unsigned int)(-1)),
                         &m_IBOffset, reinterpret_cast<void**>(&m_LockedIndices), indices);
        return vbLock >= 0 && ibLock >= 0;
    }

    // FUN_06241070 (thiscall):
    //   [+8] == 0 -> FDUMP 0x9e "End() called before Begin()", return 0;
    //   VB vt+0x20 Unlock(DAT_06257bd4); IB vt+0x20 Unlock(-1);
    //   requested verts < [+4] -> FDUMP 0xa9, [+6] = 0;
    //   requested indices < [+6] -> FDUMP 0xb1, [+6] = 0 (signed JGE both);
    //   [+8] = 0; return [+6].
    unsigned long AlDrawContext::End()
    {
        if (m_InBegin == 0)
        {
            FdumpDrawContextError(0x9E, g_MsgEndBeforeBegin);
            return 0;
        }
        CallUnlockVB(g_RpVertexBuffer, g_DrawVBHandle);
        CallUnlockIB(g_RpIndexBuffer, reinterpret_cast<void*>((unsigned int)(-1)));
        if ((long)m_RequestedVerts < (long)m_VertCount)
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

    // FUN_06241180 (thiscall):
    //   [+8] != 0 -> FDUMP 0xc2 "End() must be called before Draw()", return -1;
    //   VB vt+0x28 Select(DAT_06257bd4) < 0 -> return 0;
    //   IB vt+0x24 Select(-1, [+0x20], 0, 0) < 0 -> return 0 (the VB offset is the base
    //     vertex index);
    //   Draw vt+0xc DrawIndexedPrimitive([+0], 0, [+4], [+0x24], [+6]); return 0.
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
        CallDrawIndexed(g_RpDraw, m_Prim, 0, m_VertCount, m_IBOffset,
                        m_IndexCount);
        return GR_OK;
    }

    // The four records zeroed, as LAB_06201030 (load) and BeginDraw 0x06201abf do. The list
    // holds no references (FUN_06201c70 does not AddRef), so there is nothing to release.
    void ClearBatchLists()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            g_BatchLists[list].head = nullptr;
            g_BatchLists[list].tail = nullptr;
            g_BatchLists[list].count = 0;
        }
    }

    namespace
    {
        CGenericFXObjectBase* BatchLinksOf(IGenericFx* appearance)
        {
            return static_cast<CGenericFXObjectBase*>(appearance);
        }
    } // namespace

    // FUN_06201c70 (and the IAlchemy slot LAB_06202480, the same body): append to
    // list[ListIndex] through the appearance's own links.
    //   list.Tail = A;
    //   empty (old tail 0): list.Head = A, A.next = 0, A.prev = 0;
    //   else: oldTail.next = A, A.next = 0, A.prev = oldTail;
    //   ++list.Count; return 0.
    // No bounds check, no null check, no AddRef.
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance)
    {
        BatchList& list = g_BatchLists[listIndex];
        IGenericFx* node = AsFXNode(appearance);
        IGenericFx* oldTail = list.tail;
        list.tail = node;
        if (oldTail == nullptr)
            list.head = node;
        else
            BatchLinksOf(oldTail)->m_BatchNext = node;
        BatchLinksOf(node)->m_BatchNext = nullptr;
        BatchLinksOf(node)->m_BatchPrev = oldTail;
        list.count += 1;
        return GR_OK;
    }

    // FUN_06201cc0, called from EndDraw (0x06201bea) when the batcher is on. For each of
    // the four lists with a head:
    //   0x06201ce2: sum +0xd0 / +0xd4 (queued vertex / index counts, locals zeroed before
    //     each call) over the list, following [outer+8];
    //   0x06201d21: head->+0x9C(verts, indices) -- result ignored;
    //   0x06201d27: +0xA4 on every member, head first;
    //   0x06201d3b: head->+0xA0.
    // The lists are not cleared here; BeginDraw clears them.
    void FlushAppearanceBatches()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            IGenericFx* head = g_BatchLists[list].head;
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
                member = BatchLinksOf(member)->m_BatchNext;
            }
            head->BeginBatchedDraw(totalVerts, totalIndices);
            member = head;
            while (member != nullptr)
            {
                member->FillBatchedGeometry();
                member = BatchLinksOf(member)->m_BatchNext;
            }
            head->EndBatchedDraw();
        }
    }
} // namespace AlchemyImpl
