// The keyed ramps: key access, evaluation by interpolation mode for single and colour values,
// nested ramps, the animated single and the transform composer. Declared in Ramp.h.
//
// Retail: alchemy.dll.

#include "Ramp.h"

#include "Shared.h"
#include "FXBillboardAppearance.h"
#include "MathKernels.h"
#include "Port/BitCast.h"
#include "Port/OptionalFixes.h"  // FL_FIX_FX_COLOR_RAMP_WEIGHT, FL_FIX_FX_ANIMATED_TRANSFORM_KEYS

#include <intrin.h>
#include <xmmintrin.h>

#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
    } // namespace

    // ---- Shared helpers ---------------------------------------------------------------

    // MSVCRT ftol: truncation toward zero of the x87 value, low 32 bits of the 64-bit
    // result (a NaN or an out-of-range value gives 0x80000000'00000000, low half 0).
    // The value arrives unrounded from the x87 stack; the process runs at 53-bit
    // precision control (exe DAT_00610848 = 0x35), so the port passes a double.
    static long RampFtol(double value)
    {
        return (long)static_cast<long long>(value);
    }

    // CPUID leaf 1, EDX bit 25: SSE.
    static const int CPUID_FEATURE_SSE = 0x2000000;

    // SetMode's CPUID test (06242930 / 06241c0a): EDX bit 25, SSE. Executed on every
    // SetMode call, as retail does.
    static bool RampCPUHasSse()
    {
        int registers[4] = {0, 0, 0, 0};
        __cpuid(registers, 1);
        return (registers[3] & CPUID_FEATURE_SSE) != 0;
    }

    // DAT_0624bac4 = 1.0f, DAT_0624bb14 = 3.0f, DAT_0624babc = 255.0f,
    // DAT_0624bc98 = 0x3b808081 (1/255 rounded up), DAT_0624bc38 = 0.0f.
    static const float RAMP_ONE = 1.0f;
    static const float RAMP_THREE = 3.0f;
    static const float RAMP255 = 255.0f;
    static const float RAMP_INV255 = 0.003921568859368563f;

    // ---- FxRampSingle interpolators (cdecl, (A, B, T) -> ST0) ----------------------------
    // x87 bodies 06242970..06242a70; the SSE table swaps only mode 4 for 06242ac0. Every
    // x87 body keeps its intermediates on the FPU stack and returns ST0 unrounded, so the
    // port computes in double and returns double.

    // [0] 06242970: step.
    static double RampSingleStep(float a, float /*B*/, float /*T*/)
    {
        return a;
    }

    // Retail: 0x06242980
    static double RampSingleLinear(float a, float b, float t)
    {
        return ((double)b - a) * t + a;
    }

    // Retail: 0x062429a0
    static double RampSingleEaseIn(float a, float b, float t)
    {
        return ((double)b - a) * ((double)t * t) + a;
    }

    // Retail: 0x062429c0
    static double RampSingleEaseOut(float a, float b, float t)
    {
        const double oneMinusT = (double)RAMP_ONE - t;
        const double w = (double)RAMP_ONE - oneMinusT * oneMinusT;
        return ((double)b - a) * w + a;
    }

    // Retail: 0x062429f0
    static double RampSingleSmooth(float a, float b, float t)
    {
        const double w = ((double)RAMP_THREE - ((double)t + t)) * t * t;
        return ((double)b - a) * w + a;
    }

    // [5] 06242a20: equal and unordered take the ease-out body.
    static double RampSingleEaseByRise(float a, float b, float t)
    {
        if (a < b)
            return RampSingleEaseIn(a, b, t);
        return RampSingleEaseOut(a, b, t);
    }

    // [6] 06242a70: the same with the operands swapped.
    static double RampSingleEaseByFall(float a, float b, float t)
    {
        if (b < a)
            return RampSingleEaseIn(a, b, t);
        return RampSingleEaseOut(a, b, t);
    }

    // SSE [4] 06242ac0 (DAT_0624fa84 = -2.0f, DAT_0624fa88 = 3.0f): all single precision,
    // so this one returns a float-rounded value.
    static double RampSingleSmoothSse(float a, float b, float t)
    {
        const float w = (t * -2.0f + 3.0f) * t * t;
        const float result = (b - a) * w + a;
        return result;
    }

    // SetMode 06242880 fills two seven-entry tables once (guard bits 1 and 2 of
    // DAT_06257c1c): x87 at DAT_06257c20, SSE at DAT_06257c3c, and stores
    // table[Mode] into +0x24 with no bound on Mode. The tables are adjacent in retail
    // .data, so they are one array here: x87 entries 0..6, SSE entries 7..13. A Mode above
    // 6 therefore reads on into the next table exactly as retail does (x87 mode 7 lands on
    // the SSE step entry); retail has no check and neither does the port.
    typedef double (*RampSingleInterpolatorFn)(float a, float b, float t);
    static const RampSingleInterpolatorFn g_RampSingleInterpolators[14] = {
        RampSingleStep,     RampSingleLinear, RampSingleEaseIn,     RampSingleEaseOut,
        RampSingleSmooth,   RampSingleEaseByRise, RampSingleEaseByFall,
        RampSingleStep,     RampSingleLinear, RampSingleEaseIn,     RampSingleEaseOut,
        RampSingleSmoothSse, RampSingleEaseByRise, RampSingleEaseByFall,
    };

    // ---- FxRampColor interpolators (cdecl, (A, B, T) -> 0x00RRGGBB) ----------------------
    // x87 bodies 06241cc0..06241fc0; SSE table 06242070..06242360 repeats them byte for
    // byte except mode 4 (06242230, MMX).

    // The shared channel blend of every x87 body: W = ftol(w * 255), then per channel
    // ((b - a) * W >> 8) + a with an arithmetic shift, masked back into R (<<16), G (<<8)
    // and B; the top byte comes out 0. The weight never leaves the x87 stack, hence double.
    static unsigned long RampColorBlend(unsigned long a, unsigned long b, double weight)
    {
        const long w = RampFtol(weight * RAMP255);
        const long redA = (long)((a >> 16) & 0xFF);
        const long greenA = (long)((a >> 8) & 0xFF);
        const long blueA = (long)(a & 0xFF);
        const long redB = (long)((b >> 16) & 0xFF);
        const long greenB = (long)((b >> 8) & 0xFF);
        const long blueB = (long)(b & 0xFF);
        const long red = (((redB - redA) * w) >> 8) + redA;
        const long green = (((greenB - greenA) * w) >> 8) + greenA;
        const long blue = (((blueB - blueA) * w) >> 8) + blueA;
        return (((unsigned long)red << 16) & 0xFF0000) |
               (((unsigned long)green << 8) & 0xFF00) |
               ((unsigned long)blue & 0xFF);
    }

    // [0] 06241cc0 / 06242070: step, the whole dword including its top byte.
    static unsigned long RampColorStep(unsigned long a, unsigned long /*B*/, float /*T*/)
    {
        return a;
    }

    // [1] 06241cd0 / 06242080: W = T.
    static unsigned long RampColorLinear(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(a, b, t);
    }

    // [2] 06241d50 / 06242100: W = T * T.
    static unsigned long RampColorEaseIn(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(a, b, (double)t * t);
    }

    // [3] 06241de0 / 06242190: W = 1 - (1 - T)^2.
    static unsigned long RampColorEaseOut(unsigned long a, unsigned long b, float t)
    {
        const double oneMinusT = (double)RAMP_ONE - t;
        return RampColorBlend(a, b, (double)RAMP_ONE - oneMinusT * oneMinusT);
    }

    // Retail: 0x06241e80
    static unsigned long RampColorSmooth(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(
            a, b, ((double)RAMP_THREE - ((double)t + t)) * t * t);
    }

    // [5] 06241f10 / 062422b0: unsigned compare of the packed dwords.
    static unsigned long RampColorEaseByRise(unsigned long a, unsigned long b, float t)
    {
        if (a < b)
            return RampColorEaseIn(a, b, t);
        return RampColorEaseOut(a, b, t);
    }

    // [6] 06241fc0 / 06242360.
    static unsigned long RampColorEaseByFall(unsigned long a, unsigned long b, float t)
    {
        if (b < a)
            return RampColorEaseIn(a, b, t);
        return RampColorEaseOut(a, b, t);
    }

    // SSE [4] 06242230: W = cvtss2si((T * -2 + 3) * T * T * 255) (DAT_0624fa68/6c/70,
    // rounded to nearest by MXCSR, not truncated). MMX: mm3 = {W, W, W, 0} words,
    // mm4 = {0xFF, 0xFF, 0xFF, 0} - mm3 (DAT_062575e0), the colours unpacked to words;
    // per word (b * W) and (a * (255 - W)) keep their low 16 bits (PMULLW), shift right 8
    // (PSRLW), add with signed saturation (PADDSW), pack with unsigned saturation
    // (PACKUSWB). The alpha word has both weights 0, so the top byte comes out 0.
    static unsigned long RampColorSmoothMmx(unsigned long a, unsigned long b, float t)
    {
        const float weight = (t * -2.0f + 3.0f) * t * t * RAMP255;
        const int w = _mm_cvtss_si32(_mm_set_ss(weight));
        const unsigned short weightB = (unsigned short)w;
        const unsigned short weightA = (unsigned short)(0xFF - weightB);
        unsigned long result = 0;
        for (int channel = 0; channel < 3; ++channel)
        {
            const unsigned int byteA = (a >> (channel * 8)) & 0xFF;
            const unsigned int byteB = (b >> (channel * 8)) & 0xFF;
            const unsigned int partB = (unsigned short)(byteB * weightB) >> 8;
            const unsigned int partA = (unsigned short)(byteA * weightA) >> 8;
            int sum = (int)(short)partB +
                      (int)(short)partA;
            if (sum > 0x7FFF)
                sum = 0x7FFF;
            if (sum < 0)
                sum = 0;
            if (sum > 0xFF)
                sum = 0xFF;
            result |= (unsigned long)sum << (channel * 8);
        }
        return result;
    }

    // SetMode 06241b50: the same two adjacent seven-entry tables (x87 at DAT_06257be4,
    // SSE at DAT_06257c00, guard DAT_06257be0), stored into +0x24 unchecked.
    typedef unsigned long (*RampColorInterpolatorFn)(unsigned long a, unsigned long b, float t);
    static const RampColorInterpolatorFn g_RampColorInterpolators[14] = {
        RampColorStep,   RampColorLinear, RampColorEaseIn,     RampColorEaseOut,
        RampColorSmooth, RampColorEaseByRise, RampColorEaseByFall,
        RampColorStep,   RampColorLinear, RampColorEaseIn,     RampColorEaseOut,
        RampColorSmoothMmx, RampColorEaseByRise, RampColorEaseByFall,
    };

    // The float-to-packed conversion AddKey (062098e0) and SetKeyRGB (06209a70) inline:
    // G, R, B each ftol(c * 255), combined as ((R << 8 | G) << 8) | B with no masking,
    // so an out-of-range channel bleeds into its neighbours exactly as in retail.
    static unsigned long RampPackRGB(const float* rgb)
    {
        const unsigned long green =
            (unsigned long)RampFtol((double)rgb[1] * RAMP255);
        const unsigned long red =
            (unsigned long)RampFtol((double)rgb[0] * RAMP255);
        unsigned long packed = green | (red << 8);
        packed <<= 8;
        const unsigned long blue =
            (unsigned long)RampFtol((double)rgb[2] * RAMP255);
        return packed | blue;
    }

    // GetKeyRGB (062099f0) / EvalRGB (06242410): each byte as a float times
    // DAT_0624bc98.
    static void RampUnpackRGB(unsigned long packed, float* out)
    {
        out[0] = (float)((packed >> 16) & 0xFF) * RAMP_INV255;
        out[1] = (float)((packed >> 8) & 0xFF) * RAMP_INV255;
        out[2] = (float)(packed & 0xFF) * RAMP_INV255;
    }

    // ---- FxRampSingle (vtable 0x0624bbf0) -------------------------------------------------

    // The inline constructor of FUN_06208bc0 / 06242c90: Mode 4, empty keys, RefCount 1.
    // Retail leaves InvSpan, the cached segment and the interpolator uninitialised until
    // SetMode / AddKey write them; every retail construction runs both before any Eval.
    CRampSingle::CRampSingle()
        : m_Mode(4), m_InvSpan(0.0f), m_Cache(0), m_Interpolator(nullptr), m_RefCount(1)
    {
    }

    // 0620a950: interface table 0x0624bcf0 {"1.11_IRampSingle", 0},
    // {"1.11_IDAComponent", 0}.
    Genresult DACOM_API CRampSingle::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_RampSingle) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IRampSingle*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // 0620aa00 (count at +0x28).
    unsigned long DACOM_API CRampSingle::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // 0620aa10: guarded decrement; at zero RefCount = 1, then the key container's
    // destructor (FUN_0620cce0) and the free.
    unsigned long DACOM_API CRampSingle::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // 06208c50: resize the keys to 0 (FUN_0620a260(0)), free the buffer when Capacity is
    // non-zero. Mode, InvSpan, the cache and the interpolator are untouched.
    Genresult DACOM_API CRampSingle::Reset()
    {
        m_Keys.Free();
        return GR_OK;
    }

    // Retail: 0x06242810
    Genresult DACOM_API CRampSingle::CopyFrom(IRampSingle* other)
    {
        Reset();
        SetMode(other->GetMode());
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            float value = 0.0f;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &value);
            AddKey(time, &value);
        }
        return GR_OK;
    }

    void CRampSingle::ResetEvalCache()
    {
        // Only an exactly-zero span skips the divide (unordered divides).
        m_Cache = 0;
        m_InvSpan = 0.0f;
        if (m_Keys.Count() > 1)
        {
            // The span stays on the x87 stack; only the quotient is stored as a float.
            const double span = (double)m_Keys.At(1).Time - m_Keys.At(0).Time;
            if (!(span == 0.0))
                m_InvSpan = (float)((double)RAMP_ONE / span);
        }
    }

    // Inserts after keys of equal time (see UpperBound); returns the index.
    // Retail: 0x06208c90
    int DACOM_API CRampSingle::AddKey(float time, const float* value)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, *value);
        ResetEvalCache();
        return index;
    }

    // No bounds check.
    // Retail: 0x06208d80
    Genresult DACOM_API CRampSingle::RemoveKey(int index)
    {
        m_Keys.EraseAt(index);
        ResetEvalCache();
        return GR_OK;
    }

    // No guard for an empty ramp: retail reads key 0 unconditionally. Every
    // compare is ordered: an unordered time falls through to the cached segment.
    // Retail: 0x06242b10
    double DACOM_API CRampSingle::Eval(float time)
    {
        if (time <= m_Keys.At(0).Time)
            return m_Keys.At(0).Value;
        const int last = m_Keys.LastIndex();
        if (time >= m_Keys.At(last).Time)
            return m_Keys.At(last).Value;

        int index = m_Cache;
        bool recompute = false;
        if (time < m_Keys.At(index).Time)
        {
            --index;
            m_Cache = index;
            while (time < m_Keys.At(index).Time)
            {
                --index;
                m_Cache = index;
            }
            recompute = true;
        }
        else if (m_Keys.At(index + 1).Time < time)
        {
            ++index;
            m_Cache = index;
            while (m_Keys.At(index + 1).Time < time)
            {
                ++index;
                m_Cache = index;
            }
            recompute = true;
        }
        if (recompute)
        {
            // The span stays on the x87 stack; only the quotient is stored as a float.
            const double span =
                (double)m_Keys.At(index + 1).Time - m_Keys.At(index).Time;
            if (span == 0.0)
                m_InvSpan = 0.0f;
            else
                m_InvSpan = (float)((double)RAMP_ONE / span);
        }
        const float u =
            (float)(((double)time - m_Keys.At(index).Time) * m_InvSpan);
        // The interpolator's ST0 is returned as it is.
        return m_Interpolator(m_Keys.At(index).Value, m_Keys.At(index + 1).Value, u);
    }

    // Retail: 0x06208e00
    Genresult DACOM_API CRampSingle::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // Retail: 0x06208e20
    Genresult DACOM_API CRampSingle::GetKeyValue(int index, float* out)
    {
        *out = m_Keys.At(index).Value;
        return GR_OK;
    }

    // Retail: 0x06208e40
    Genresult DACOM_API CRampSingle::SetKeyTime(int index, float time, int* outNewIndex)
    {
        const int newIndex = m_Keys.Reposition(index, time);
        ResetEvalCache();
        *outNewIndex = newIndex;
        return GR_OK;
    }

    // No eval-cache reset.
    // Retail: 0x062090f0
    Genresult DACOM_API CRampSingle::SetKeyValue(int index, const float* value)
    {
        m_Keys.At(index).Value = *value;
        return GR_OK;
    }

    // Retail: 0x06209110
    unsigned long DACOM_API CRampSingle::GetMode()
    {
        return m_Mode;
    }

    // 06242880 (see g_RampSingleInterpolators).
    Genresult DACOM_API CRampSingle::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        const unsigned long tableBase = RampCPUHasSse() ? 7 : 0;
        m_Interpolator = g_RampSingleInterpolators[tableBase + mode];
        return GR_OK;
    }

    // LastIndex + 1.
    // Retail: 0x06209120
    int DACOM_API CRampSingle::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Out is not written.
    // Retail: 0x06209130
    Genresult DACOM_API CRampSingle::GetKeyFactoryName(const char** /*Out*/)
    {
        return RAMP_NO_KEY_FACTORY;
    }

    // Called only by the factory.
    // Retail: 0x06209210
    Genresult DACOM_API CRampSingle::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        SetMode(4);
        const float zero = 0.0f;
        AddKey(0.0f, &zero);
        return GR_OK;
    }

    // ---- FxRampColor (vtable 0x0624bc40) --------------------------------------------------

    // FUN_06209240 / 06242630 inline constructor: Mode 4, empty keys, RefCount 1.
    CRampColor::CRampColor()
        : m_Mode(4), m_InvSpan(0.0f), m_Cache(0), m_Interpolator(nullptr), m_RefCount(1)
    {
    }

    // 0620aa50: interface table 0x0624bd08 {"1.11_IRampColor", 0},
    // {"1.11_IDAComponent", 0}.
    Genresult DACOM_API CRampColor::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_RampColor) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IRampColor*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620ab00
    unsigned long DACOM_API CRampColor::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // The FxRampSingle Release shape.
    // Retail: 0x0620ab10
    unsigned long DACOM_API CRampColor::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // 062092d0: FUN_0620a380(0), free when Capacity is non-zero.
    Genresult DACOM_API CRampColor::Reset()
    {
        m_Keys.Free();
        return GR_OK;
    }

    // The packed value round-trips through RGB floats, as in retail.
    // Retail: 0x06241ae0
    Genresult DACOM_API CRampColor::CopyFrom(IRampColor* other)
    {
        Reset();
        SetMode(other->GetMode());
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            float rgb[3] = {0.0f, 0.0f, 0.0f};
            other->GetKeyTime(index, &time);
            other->GetKeyRGB(index, rgb);
            AddKey(time, rgb);
        }
        return GR_OK;
    }

    void CRampColor::ResetEvalCache()
    {
        m_Cache = 0;
        m_InvSpan = 0.0f;
        if (m_Keys.Count() > 1)
        {
            // The span stays on the x87 stack; only the quotient is stored as a float.
            const double span = (double)m_Keys.At(1).Time - m_Keys.At(0).Time;
            if (!(span == 0.0))
                m_InvSpan = (float)((double)RAMP_ONE / span);
        }
    }

    // Pack the RGB floats (RampPackRGB), then the AddKeyPacked body.
    // Retail: 0x062098e0
    int DACOM_API CRampColor::AddKey(float time, const float* rgb)
    {
        const unsigned long packed = RampPackRGB(rgb);
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, packed);
        ResetEvalCache();
        return index;
    }

    // The FxRampSingle RemoveKey body.
    // Retail: 0x06209400
    Genresult DACOM_API CRampColor::RemoveKey(int index)
    {
        m_Keys.EraseAt(index);
        ResetEvalCache();
        return GR_OK;
    }

    // EvalPacked through the vtable.
    // Retail: 0x06242410
    float* DACOM_API CRampColor::EvalRGB(float* out, float time)
    {
        const unsigned long packed = EvalPacked(time);
        RampUnpackRGB(packed, out);
        return out;
    }

    // 062424b0: FxRampSingle::Eval's search and cache (06242b10) over packed values.
    unsigned long DACOM_API CRampColor::EvalPacked(float time)
    {
        if (time <= m_Keys.At(0).Time)
            return m_Keys.At(0).Value;
        const int last = m_Keys.LastIndex();
        if (time >= m_Keys.At(last).Time)
            return m_Keys.At(last).Value;

        int index = m_Cache;
        bool recompute = false;
        if (time < m_Keys.At(index).Time)
        {
            --index;
            m_Cache = index;
            while (time < m_Keys.At(index).Time)
            {
                --index;
                m_Cache = index;
            }
            recompute = true;
        }
        else if (m_Keys.At(index + 1).Time < time)
        {
            ++index;
            m_Cache = index;
            while (m_Keys.At(index + 1).Time < time)
            {
                ++index;
                m_Cache = index;
            }
            recompute = true;
        }
        if (recompute)
        {
            // The span stays on the x87 stack; only the quotient is stored as a float.
            const double span =
                (double)m_Keys.At(index + 1).Time - m_Keys.At(index).Time;
            if (span == 0.0)
                m_InvSpan = 0.0f;
            else
                m_InvSpan = (float)((double)RAMP_ONE / span);
        }
        const float u =
            (float)(((double)time - m_Keys.At(index).Time) * m_InvSpan);
        return m_Interpolator(m_Keys.At(index).Value, m_Keys.At(index + 1).Value, u);
    }

    // Retail: 0x06209480
    Genresult DACOM_API CRampColor::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // The stored packed value unpacked into three floats.
    // Retail: 0x062099f0
    Genresult DACOM_API CRampColor::GetKeyRGB(int index, float* out)
    {
        RampUnpackRGB(m_Keys.At(index).Value, out);
        return GR_OK;
    }

    // 062094c0: the FxRampSingle SetKeyTime body (06208e40).
    Genresult DACOM_API CRampColor::SetKeyTime(int index, float time, int* outNewIndex)
    {
        const int newIndex = m_Keys.Reposition(index, time);
        ResetEvalCache();
        *outNewIndex = newIndex;
        return GR_OK;
    }

    // Retail: 0x06209a70
    Genresult DACOM_API CRampColor::SetKeyRGB(int index, const float* rgb)
    {
        m_Keys.At(index).Value = RampPackRGB(rgb);
        return GR_OK;
    }

    // Retail: 0x06209790
    unsigned long DACOM_API CRampColor::GetMode()
    {
        return m_Mode;
    }

    // 06241b50 (see g_RampColorInterpolators).
    Genresult DACOM_API CRampColor::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        const unsigned long tableBase = RampCPUHasSse() ? 7 : 0;
        m_Interpolator = g_RampColorInterpolators[tableBase + mode];
        return GR_OK;
    }

    // Retail: 0x062097a0
    int DACOM_API CRampColor::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Out is not written.
    // Retail: 0x062097b0
    Genresult DACOM_API CRampColor::GetKeyFactoryName(const char** /*Out*/)
    {
        return RAMP_NO_KEY_FACTORY;
    }

    // The AddKey body over a caller-packed value.
    // Retail: 0x06209310
    int DACOM_API CRampColor::AddKeyPacked(float time, const unsigned long* packed)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, *packed);
        ResetEvalCache();
        return index;
    }

    // Retail: 0x062094a0
    Genresult DACOM_API CRampColor::GetKeyPacked(int index, unsigned long* out)
    {
        *out = m_Keys.At(index).Value;
        return GR_OK;
    }

    // Retail: 0x06209770
    Genresult DACOM_API CRampColor::SetKeyPacked(int index, const unsigned long* packed)
    {
        m_Keys.At(index).Value = *packed;
        return GR_OK;
    }

    // 06209890, called only by the factory 06242630.
    Genresult DACOM_API CRampColor::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        SetMode(4);
        const float grey[3] = {0.8f, 0.8f, 0.8f};
        AddKey(0.0f, grey);
        return GR_OK;
    }

    // ---- Nested scalar ramps (FxRampSingleRamp 0x0624bb18, FxAnimatedSingleRamp
    // 0x0624bac8) -------------------------------------------------------------------------
    // Addresses are given as g_RampSingleRamp / g_AnimatedSingleRamp.

    // FUN_06207490 / FUN_06210860 (and the inline copies in the factories 062414e0 /
    // 06241900 and in FUN_06210900): Mode 4, empty keys, RefCount 1.
    template <typename TraitsType>
    CNestedSingleRamp<TraitsType>::CNestedSingleRamp() : m_Mode(4), m_RefCount(1)
    {
    }

    // Release's teardown (FUN_0620cf20 / FUN_0620cde0): every stored child released,
    // then the buffer freed by the key container's destructor.
    template <typename TraitsType>
    CNestedSingleRamp<TraitsType>::~CNestedSingleRamp()
    {
        ReleaseChildren();
    }

    template <typename TraitsType>
    void CNestedSingleRamp<TraitsType>::ReleaseChildren()
    {
        // FUN_062086e0 / FUN_06208910 per key: release a non-null child and null the slot.
        const int last = m_Keys.LastIndex();
        for (int index = 0; index <= last; ++index)
        {
            Child* child = m_Keys.At(index).Value;
            if (child != nullptr)
            {
                child->Release();
                m_Keys.At(index).Value = nullptr;
            }
        }
    }

    // 0620ad40 / 0620ac40: "1.11_IRampSingleRamp" / "1.11_IAnimatedSingleRamp", then
    // "1.11_IDAComponent".
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, TraitsType::IID()) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<typename TraitsType::CInterface*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // 0620adf0 / 0620acf0 (count at +0x1C).
    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // 0620ae00 / 0620ad00: the FxRampSingle Release shape.
    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // 062074f0 / 06206d40: releases every child (FUN_0620a4c0(0)) and frees the buffer.
    // Mode is untouched.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::Reset()
    {
        ReleaseChildren();
        m_Keys.Free();
        return GR_OK;
    }

    // 06207530 / 06206d80: Mode is written straight into +4 (not SetMode); each key is
    // deep-copied through a fresh child from CreateKeyValue. Retail's two smart-pointer
    // locals (EH state 06247520 / 062474c0) are plain pointers here, released in the same
    // order. CreateKeyValue's result is not checked, as in retail.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::CopyFrom(INestedSingleRamp* other)
    {
        Reset();
        m_Mode = other->GetMode();
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            IDAComponent* source = nullptr;
            IDAComponent* copy = nullptr;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &source);
            CreateKeyValue(&copy);
            TraitsType::CopyChild(static_cast<Child*>(copy), static_cast<Child*>(source));
            AddKey(time, copy);
            if (copy != nullptr)
                copy->Release();
            if (source != nullptr)
                source->Release();
        }
        return GR_OK;
    }

    // 06207650 / 06206ea0: inserts after keys of equal time; the stored copy AddRefs a
    // non-null child. No eval cache in the nested ramps.
    template <typename TraitsType>
    int DACOM_API CNestedSingleRamp<TraitsType>::AddKey(float time, IDAComponent* child)
    {
        Child* typed = static_cast<Child*>(child);
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, typed);
        if (typed != nullptr)
            typed->AddRef();
        return index;
    }

    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::RemoveKey(int index)
    {
        Child* child = m_Keys.At(index).Value;
        if (child != nullptr)
        {
            child->Release();
            m_Keys.At(index).Value = nullptr;
        }
        m_Keys.EraseAt(index);
        return GR_OK;
    }

    // 06207740 / 06206f90 (child evaluation: IRampSingle::Eval at child +0x1C /
    // IFxAnimatedSingle::Eval at child +0x28). No eval cache and no empty-ramp guard; all
    // compares are ordered. Next is evaluated before Floor. The segment divide has no
    // zero guard. Modes other than 2..6 (and 1) blend linearly.
    template <typename TraitsType>
    double DACOM_API CNestedSingleRamp<TraitsType>::Eval(float outerTime, float innerTime)
    {
        if (outerTime <= m_Keys.At(0).Time)
            return TraitsType::EvalChild(m_Keys.At(0).Value, innerTime);
        const int last = m_Keys.LastIndex();
        if (last + 1 == 1)
            return TraitsType::EvalChild(m_Keys.At(0).Value, innerTime);
        if (outerTime >= m_Keys.At(last).Time)
            return TraitsType::EvalChild(m_Keys.At(last).Value, innerTime);

        int index = 0;
        while (index < last && !(outerTime < m_Keys.At(index + 1).Time))
            ++index;

        if (m_Mode == RAMP_MODE_STEP)
            return TraitsType::EvalChild(m_Keys.At(index).Value, innerTime);

        // Next is stored to the Inner argument slot as a float; Floor, U and W stay on the
        // x87 stack, hence double here.
        const float nextValue =
            static_cast<float>(TraitsType::EvalChild(m_Keys.At(index + 1).Value, innerTime));
        const double floorValue = TraitsType::EvalChild(m_Keys.At(index).Value, innerTime);
        const double floorTime = m_Keys.At(index).Time;
        const double u = ((double)outerTime - floorTime) /
                         (static_cast<double>(m_Keys.At(index + 1).Time) - floorTime);
        const double one = RAMP_ONE;

        double w = u;
        switch (m_Mode)
        {
        case RAMP_MODE_EASE_IN:
            w = u * u;
            break;
        case RAMP_MODE_EASE_OUT:
            w = one - (one - u) * (one - u);
            break;
        case RAMP_MODE_EASE_IN_OUT:
            w = u * (((double)RAMP_THREE - (u + u)) * u);
            break;
        case RAMP_MODE_EASE_IN_WHEN_FALLING:
            if (nextValue < floorValue)
                w = u * u;
            else
                w = one - (one - u) * (one - u);
            break;
        case RAMP_MODE_EASE_IN_WHEN_RISING:
            if (floorValue < nextValue)
                w = u * u;
            else
                w = one - (one - u) * (one - u);
            break;
        default:
            break;
        }
        return floorValue * (one - w) + (double)nextValue * w;
    }

    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // 062078a0 / 062070f0: AddRef with no null check.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyValue(int index, IDAComponent** out)
    {
        Child* child = m_Keys.At(index).Value;
        *out = child;
        child->AddRef();
        return GR_OK;
    }

    // 062078c0 / 06207110. Retail holds the moved child in a refcounted temporary across
    // the erase and the insert; the count ends where it started, so the port moves the
    // pointer.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetKeyTime(int index, float time,
                                                               int* outNewIndex)
    {
        *outNewIndex = m_Keys.Reposition(index, time);
        return GR_OK;
    }

    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetKeyValue(int index, IDAComponent* child)
    {
        Child* typed = static_cast<Child*>(child);
        Child*& slot = m_Keys.At(index).Value;
        if (!(slot != typed))
            return GR_OK;

        if (slot != nullptr)
        {
            slot->Release();
            slot = nullptr;
        }
        slot = typed;
        if (typed != nullptr)
            typed->AddRef();
        return GR_OK;
    }

    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::GetMode()
    {
        return m_Mode;
    }

    // 06207bc0 / 06207410: a plain store, no interpolator table.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        return GR_OK;
    }

    template <typename TraitsType>
    int DACOM_API CNestedSingleRamp<TraitsType>::GetKeyCount()
    {
        return m_Keys.Count();
    }

    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyFactoryName(const char** out)
    {
        *out = TraitsType::KeyFactoryName();
        return GR_OK;
    }

    // 062074e0 / 06206d30 (factories 062414e0 / 06241900).
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // 06207be0 / 06207430: GetKeyFactoryName(&Name), then CreateRampKeyValue.
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::CreateKeyValue(IDAComponent** out)
    {
        const char* name = nullptr;
        GetKeyFactoryName(&name);
        return CreateRampKeyValue(name, out);
    }

    template class CNestedSingleRamp<RampSingleRampTraits>;
    template class CNestedSingleRamp<AnimatedSingleRampTraits>;

    // ---- FxRampColorRamp (vtable 0x0624bb68) ---------------------------------------------

    // FUN_062108b0 / FUN_06207c40 / factory 062416f0: Mode 4, empty keys, RefCount 1.
    CRampColorRamp::CRampColorRamp() : m_Mode(4), m_RefCount(1)
    {
    }

    // FUN_0620d0a0-style teardown: children released, buffer freed.
    CRampColorRamp::~CRampColorRamp()
    {
        ReleaseChildren();
    }

    void CRampColorRamp::ReleaseChildren()
    {
        // FUN_06208800 per key.
        const int last = m_Keys.LastIndex();
        for (int index = 0; index <= last; ++index)
        {
            IRampColor* child = m_Keys.At(index).Value;
            if (child != nullptr)
            {
                child->Release();
                m_Keys.At(index).Value = nullptr;
            }
        }
    }

    // "1.11_IRampColorRamp", then "1.11_IDAComponent".
    // Retail: 0x0620ae40
    Genresult DACOM_API CRampColorRamp::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_RampColorRamp) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IRampColorRamp*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620aef0
    unsigned long DACOM_API CRampColorRamp::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // Retail: 0x0620af00
    unsigned long DACOM_API CRampColorRamp::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Retail: 0x06207ca0
    Genresult DACOM_API CRampColorRamp::Reset()
    {
        ReleaseChildren();
        m_Keys.Free();
        return GR_OK;
    }

    // 06207ce0: the 06207530 body over colour children (GetKeyCount +0x3C,
    // GetKeyValue +0x28, CreateKeyValue +0x48, child CopyFrom +0x10, AddKey +0x14).
    Genresult DACOM_API CRampColorRamp::CopyFrom(IRampColorRamp* other)
    {
        Reset();
        m_Mode = other->GetMode();
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            IRampColor* source = nullptr;
            IDAComponent* copy = nullptr;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &source);
            CreateKeyValue(&copy);
            IRampColor* typedCopy = static_cast<IRampColor*>(copy);
            typedCopy->CopyFrom(source);
            AddKey(time, typedCopy);
            if (copy != nullptr)
                copy->Release();
            if (source != nullptr)
                source->Release();
        }
        return GR_OK;
    }

    // 06207e00: the 06207650 body over colour children.
    int DACOM_API CRampColorRamp::AddKey(float time, IRampColor* child)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, child);
        if (child != nullptr)
            child->AddRef();
        return index;
    }

    // Retail: 0x06207ea0
    Genresult DACOM_API CRampColorRamp::RemoveKey(int index)
    {
        IRampColor* child = m_Keys.At(index).Value;
        if (child != nullptr)
        {
            child->Release();
            m_Keys.At(index).Value = nullptr;
        }
        m_Keys.EraseAt(index);
        return GR_OK;
    }

    // 06207ef0: the 06207740 search over colour children (EvalRGB, child +0x1C). Modes 5
    // and 6 compare channel sums ((r + g) + b).
    float* DACOM_API CRampColorRamp::EvalRGB(float* out, float outerTime, float innerTime)
    {
        if (outerTime <= m_Keys.At(0).Time)
        {
            m_Keys.At(0).Value->EvalRGB(out, innerTime);
            return out;
        }
        const int last = m_Keys.LastIndex();
        if (last + 1 == 1)
        {
            m_Keys.At(0).Value->EvalRGB(out, innerTime);
            return out;
        }
        if (outerTime >= m_Keys.At(last).Time)
        {
            m_Keys.At(last).Value->EvalRGB(out, innerTime);
            return out;
        }

        int index = 0;
        while (index < last && !(outerTime < m_Keys.At(index + 1).Time))
            ++index;

        if (m_Mode == RAMP_MODE_STEP)
        {
            m_Keys.At(index).Value->EvalRGB(out, innerTime);
            return out;
        }

        float next[3];
        float floor[3];
        m_Keys.At(index + 1).Value->EvalRGB(next, innerTime);
        m_Keys.At(index).Value->EvalRGB(floor, innerTime);
        // U, W and 1 - W stay on the x87 stack.
        const double floorTime = m_Keys.At(index).Time;
        const double u = ((double)outerTime - floorTime) /
                         ((double)m_Keys.At(index + 1).Time - floorTime);
        const double one = RAMP_ONE;

        // Mode 1 and every Mode above 6 blend with W = U.
        double w = u;
        switch (m_Mode)
        {
        case RAMP_MODE_EASE_IN:
            w = u * u;
            break;
        case RAMP_MODE_EASE_OUT:
            w = one - (one - u) * (one - u);
            break;
        case RAMP_MODE_EASE_IN_OUT:
            w = u * (((double)RAMP_THREE - (u + u)) * u);
            break;
        case RAMP_MODE_EASE_IN_WHEN_FALLING:
        {
            // Ease-in only when SumFloor > SumNext (unordered takes ease-out).
            const double sumNext = ((double)next[0] + next[1]) + next[2];
            const double sumFloor = ((double)floor[0] + floor[1]) + floor[2];
            if (sumFloor > sumNext)
                w = u * u;
            else
                w = one - (one - u) * (one - u);
            break;
        }
        case RAMP_MODE_EASE_IN_WHEN_RISING:
        {
            // The sums pushed the other way: ease-in only when SumNext > SumFloor.
            const double sumFloor = ((double)floor[0] + floor[1]) + floor[2];
            const double sumNext = ((double)next[0] + next[1]) + next[2];
            if (sumNext > sumFloor)
                w = u * u;
            else
                w = one - (one - u) * (one - u);
            break;
        }
        default:
            break;
        }

        // The three Floor * (1 - W) and the first two Next * W products are stored as
        // floats; Next[2] * W stays on the stack until its add.
        const double oneMinusW = one - w;
        const float floorPart0 = (float)(floor[0] * oneMinusW);
        const float floorPart1 = (float)(floor[1] * oneMinusW);
        const float floorPart2 = (float)(floor[2] * oneMinusW);
        const float nextPart0 = (float)(next[0] * w);
        const float nextPart1 = (float)(next[1] * w);
        const double nextPart2 = next[2] * w;
        out[0] = (float)((double)nextPart0 + floorPart0);
        out[1] = (float)((double)nextPart1 + floorPart1);
        out[2] = (float)(nextPart2 + floorPart2);
        return out;
    }

    // The same search with child->EvalPacked(Inner) (child +0x20). Retail weights
    // the two children by ftol(InnerTime * 255), not the segment's U, with no mode switch, and
    // blends from next towards floor (FL_FIX_FX_COLOR_RAMP_WEIGHT uses the eased segment weight
    // from floor to next, as EvalRGB does).
    // Retail: 0x06241320
    unsigned long DACOM_API CRampColorRamp::EvalPacked(float outerTime, float innerTime)
    {
        if (outerTime <= m_Keys.At(0).Time)
            return m_Keys.At(0).Value->EvalPacked(innerTime);
        const int last = m_Keys.LastIndex();
        if (last + 1 == 1)
            return m_Keys.At(0).Value->EvalPacked(innerTime);
        if (outerTime >= m_Keys.At(last).Time)
            return m_Keys.At(last).Value->EvalPacked(innerTime);

        int index = 0;
        while (index < last && !(outerTime < m_Keys.At(index + 1).Time))
            ++index;

        if (m_Mode == RAMP_MODE_STEP)
            return m_Keys.At(index).Value->EvalPacked(innerTime);

        const unsigned long next = m_Keys.At(index + 1).Value->EvalPacked(innerTime);
        const unsigned long floor = m_Keys.At(index).Value->EvalPacked(innerTime);
#if !FL_FIX_FX_COLOR_RAMP_WEIGHT
        const long w = RampFtol((double)innerTime * RAMP255);
#endif
        const long redNext = (long)((next >> 16) & 0xFF);
        const long greenNext = (long)((next >> 8) & 0xFF);
        const long blueNext = (long)(next & 0xFF);
        const long redFloor = (long)((floor >> 16) & 0xFF);
        const long greenFloor = (long)((floor >> 8) & 0xFF);
        const long blueFloor = (long)(floor & 0xFF);
#if FL_FIX_FX_COLOR_RAMP_WEIGHT
        // The segment position of OuterTime with the mode easing, as EvalRGB (06207ef0) computes
        // it; the span cannot be 0 here (the search ends with t(i) <= OuterTime < t(i+1)). Modes
        // 5 and 6 compare the byte sums where EvalRGB compares float sums.
        const double FloorTime = Keys_.At(Index).Time;
        const double U = (static_cast<double>(OuterTime) - FloorTime) /
                         (static_cast<double>(Keys_.At(Index + 1).Time) - FloorTime);
        const double One = kRampOne;
        double Eased = U;
        switch (Mode_)
        {
        case RampModeEaseIn:
            Eased = U * U;
            break;
        case RampModeEaseOut:
            Eased = One - (One - U) * (One - U);
            break;
        case RampModeEaseInOut:
            Eased = U * ((static_cast<double>(kRampThree) - (U + U)) * U);
            break;
        case RampModeEaseInWhenFalling:
        case RampModeEaseInWhenRising:
        {
            const long SumNext = RedNext + GreenNext + BlueNext;
            const long SumFloor = RedFloor + GreenFloor + BlueFloor;
            const bool bEaseIn = (Mode_ == RampModeEaseInWhenFalling) ? (SumFloor > SumNext)
                                                                      : (SumNext > SumFloor);
            Eased = bEaseIn ? U * U : One - (One - U) * (One - U);
            break;
        }
        default:
            break;
        }
        const long Weight = RampFtol(Eased * kRamp255);
        const long Red = (((RedNext - RedFloor) * Weight) >> 8) + RedFloor;
        const long Green = (((GreenNext - GreenFloor) * Weight) >> 8) + GreenFloor;
        const long Blue = (((BlueNext - BlueFloor) * Weight) >> 8) + BlueFloor;
#else
        const long red = (((redFloor - redNext) * w) >> 8) + redNext;
        const long green = (((greenFloor - greenNext) * w) >> 8) + greenNext;
        const long blue = (((blueFloor - blueNext) * w) >> 8) + blueNext;
#endif
        return (((unsigned long)red << 16) & 0xFF0000) |
               (((unsigned long)green << 8) & 0xFF00) |
               ((unsigned long)blue & 0xFF);
    }

    // Retail: 0x062080f0
    Genresult DACOM_API CRampColorRamp::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // AddRef unchecked.
    // Retail: 0x06208110
    Genresult DACOM_API CRampColorRamp::GetKeyValue(int index, IRampColor** out)
    {
        IRampColor* child = m_Keys.At(index).Value;
        *out = child;
        child->AddRef();
        return GR_OK;
    }

    // Retail: 0x06208130
    Genresult DACOM_API CRampColorRamp::SetKeyTime(int index, float time, int* outNewIndex)
    {
        *outNewIndex = m_Keys.Reposition(index, time);
        return GR_OK;
    }

    // 062083e0: the 06207b70 body.
    Genresult DACOM_API CRampColorRamp::SetKeyValue(int index, IRampColor* child)
    {
        IRampColor*& slot = m_Keys.At(index).Value;
        if (slot == child)
            return GR_OK;

        if (slot != nullptr)
        {
            slot->Release();
            slot = nullptr;
        }
        slot = child;
        if (child != nullptr)
            child->AddRef();
        return GR_OK;
    }

    // Retail: 0x06208420
    unsigned long DACOM_API CRampColorRamp::GetMode()
    {
        return m_Mode;
    }

    // Retail: 0x06208430
    Genresult DACOM_API CRampColorRamp::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        return GR_OK;
    }

    // Retail: 0x06208440
    int DACOM_API CRampColorRamp::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Retail: 0x06209b50
    Genresult DACOM_API CRampColorRamp::GetKeyFactoryName(const char** out)
    {
        *out = "FxRampColor";
        return GR_OK;
    }

    // Retail: 0x06207c90
    Genresult DACOM_API CRampColorRamp::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // Retail: 0x06208450
    Genresult DACOM_API CRampColorRamp::CreateKeyValue(IDAComponent** out)
    {
        const char* name = nullptr;
        GetKeyFactoryName(&name);
        return CreateRampKeyValue(name, out);
    }

    // ---- Free helpers ---------------------------------------------------------------------

    Genresult CreateRampKeyValue(const char* name, IDAComponent** out)
    {
        ComponentDesc desc;
        desc.Size = 8;
        desc.InterfaceName = name;
        ICOManager* manager = DACOM_Acquire();
        return manager->CreateInstance(&desc, reinterpret_cast<void**>(out));
    }

    // operator_new(0x2C), not null-checked.
    // Retail: 0x06208bc0
    void MakeRampSingle(float value, IRampSingle** out)
    {
        CRampSingle* ramp = new CRampSingle();
        ramp->SetMode(4);
        ramp->AddKey(0.0f, &value);
        *out = ramp;
    }

    // The same over FxRampColor.
    // Retail: 0x06209240
    void MakeRampColor(const float* rgb, IRampColor** out)
    {
        CRampColor* ramp = new CRampColor();
        ramp->SetMode(4);
        ramp->AddKey(0.0f, rgb);
        *out = ramp;
    }

    // FUN_06210900: a fresh FxAnimatedSingleRamp (0x20, vtable 0x0624bac8) holding one
    // fresh FxAnimatedSingle (0x10) at time 0.
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out)
    {
        CAnimatedSingleRamp* const ramp = new CAnimatedSingleRamp();
        struct ChildReference
        {
            CFXAnimatedSingle* Child;
            ~ChildReference() noexcept(false)
            {
                if (Child != nullptr)
                    Child->Release();
            }
        };
        ChildReference childReference = {nullptr};
        CFXAnimatedSingle* const child = new CFXAnimatedSingle();
        child->SetWeight(weight);
        childReference.Child = child;
        ramp->AddKey(0.0f, child);
        *out = ramp;
    }

    // Inlined in the descriptor builders (e.g. at 062324a3) and their twins.
    void MakeRampSingleRamp(float value, INestedSingleRamp** out)
    {
        IRampSingle* child = nullptr;
        MakeRampSingle(value, &child);
        CRampSingleRamp* ramp = new CRampSingleRamp();
        ramp->AddKey(0.0f, child);
        *out = ramp;
        child->Release();
    }

    // The colour twin (e.g. at 06232408).
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out)
    {
        IRampColor* child = nullptr;
        MakeRampColor(rgb, &child);
        CRampColorRamp* ramp = new CRampColorRamp();
        ramp->AddKey(0.0f, child);
        *out = ramp;
        child->Release();
    }

    // ---- CFXAnimatedSingle (vtable 0x0624bca0) ---------------------------------------------

    CFXAnimatedSingle::CFXAnimatedSingle() : m_Weight(1.0f), m_Track(nullptr), m_RefCount(1)
    {
    }

    CFXAnimatedSingle::~CFXAnimatedSingle()
    {
        if (m_Track != nullptr)
        {
            delete m_Track;
            m_Track = nullptr;
        }
    }

    // {"1.11_IAnimatedSingle", "1.11_IDAComponent"}.
    // Retail: 0x0620ab50
    Genresult DACOM_API CFXAnimatedSingle::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_AnimatedSingle) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxAnimatedSingle*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // 0620ac00 (count at +0xC).
    unsigned long DACOM_API CFXAnimatedSingle::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // 0620ac10: the FxRampSingle Release shape (scalar deleting destructor 06209b10).
    unsigned long DACOM_API CFXAnimatedSingle::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // With a track, erase [begin, end) -- end = begin, the buffer is kept.
    // LoopType and Weight are untouched.
    // Retail: 0x06242ec0
    Genresult DACOM_API CFXAnimatedSingle::Reset()
    {
        if (m_Track != nullptr)
            m_Track->m_Keys.clear();
        return GR_OK;
    }

    // The time scratch slot is not re-zeroed per key; SetLoopType's failure
    // is ignored.
    // Retail: 0x06242f30
    Genresult DACOM_API CFXAnimatedSingle::CopyFrom(IFxAnimatedSingle* other)
    {
        Reset();
        const int count = other->GetKeyCount();
        float time = 0.0f;
        int index = 0;
        while (index < count)
        {
            float value[3] = {0.0f, 0.0f, 0.0f};
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, value);
            AddKey(time, value);
            ++index;
        }
        unsigned long loopType = 0;
        other->GetLoopType(&loopType);
        SetLoopType(loopType);
        float weight = 0.0f;
        other->GetWeight(&weight);
        SetWeight(weight);
        return GR_OK;
    }

    // 0 without a track or with a null begin, else (end - begin) / 16.
    // Retail: 0x06243000
    int DACOM_API CFXAnimatedSingle::GetKeyCount()
    {
        if (m_Track == nullptr)
            return 0;
        return (int)m_Track->m_Keys.size();
    }

    // 06242fd0 (Weight at +4).
    Genresult DACOM_API CFXAnimatedSingle::SetWeight(float weight)
    {
        m_Weight = weight;
        return GR_OK;
    }

    // Retail: 0x06242fe0
    Genresult DACOM_API CFXAnimatedSingle::GetWeight(float* out)
    {
        *out = m_Weight;
        return GR_OK;
    }

    // operator_new(0x14), LoopType 0, empty vector, stored at [this+8].
    // Retail: 0x06243280
    void CFXAnimatedSingle::EnsureTrack()
    {
        if (m_Track == nullptr)
        {
            m_Track = new Track();
            m_Track->m_LoopType = 0;
        }
    }

    // Retail: 0x06243030
    int DACOM_API CFXAnimatedSingle::AddKey(float time, const float* value)
    {
        EnsureTrack();
        Key key;
        key.Value = value[0];
        key.Time = time;
        key.InSlope = value[1];
        key.OutSlope = value[2];
        return m_Track->InsertKey(key);
    }

    // The insertion index is the first key with NewTime <= key time
    // (unordered keeps scanning), so a new key lands before keys of the same time. The
    // rest is the VC6 vector insert-one (grow to size + max(size, 1)).
    // Retail: 0x06246780
    int CFXAnimatedSingle::Track::InsertKey(const Key& key)
    {
        const int count = (int)m_Keys.size();
        int index = 0;
        while (index < count && !(key.Time <= m_Keys[index].Time))
            ++index;
        m_Keys.insert(m_Keys.begin() + index, key);
        return index;
    }

    // No track check and no bounds check.
    // Retail: 0x06243080
    Genresult DACOM_API CFXAnimatedSingle::RemoveKey(int index)
    {
        m_Track->m_Keys.erase(m_Track->m_Keys.begin() + index);
        return GR_OK;
    }

    // Retail: 0x062430e0
    double DACOM_API CFXAnimatedSingle::Eval(float time)
    {
        if (m_Track == nullptr)
            return m_Weight;
        return m_Track->Eval(time);
    }

    // No bounds check.
    // Retail: 0x06243100
    Genresult DACOM_API CFXAnimatedSingle::GetKeyTime(int index, float* out)
    {
        if (m_Track == nullptr)
        {
            *out = 0.0f;
            return GR_OK;
        }
        *out = m_Track->m_Keys.data()[index].Time;
        return GR_OK;
    }

    // Retail: 0x06243130
    Genresult DACOM_API CFXAnimatedSingle::GetKeyValue(int index, float* out)
    {
        float triple[3] = {0.0f, 0.0f, 0.0f};
        if (m_Track != nullptr)
        {
            const Key& key = m_Track->m_Keys.data()[index];
            triple[0] = key.Value;
            triple[1] = key.InSlope;
            triple[2] = key.OutSlope;
        }
        out[0] = triple[0];
        out[1] = triple[1];
        out[2] = triple[2];
        return GR_OK;
    }

    // Retail: 0x062431a0
    Genresult DACOM_API CFXAnimatedSingle::SetKeyTime(int index, float time, int* outNewIndex)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        *outNewIndex = m_Track->SetKeyTime(index, time);
        return GR_OK;
    }

    // Retail: 0x062431d0
    Genresult DACOM_API CFXAnimatedSingle::SetKeyValue(int index, const float* value)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        Key& key = m_Track->m_Keys.data()[index];
        key.InSlope = value[1];
        key.OutSlope = value[2];
        key.Value = value[0];
        return GR_OK;
    }

    // Retail: 0x06243210
    Genresult DACOM_API CFXAnimatedSingle::SetLoopType(unsigned long loopType)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        m_Track->m_LoopType = loopType;
        return GR_OK;
    }

    // Retail: 0x06243230
    Genresult DACOM_API CFXAnimatedSingle::GetLoopType(unsigned long* out)
    {
        if (m_Track == nullptr)
        {
            *out = 0;
            return GR_OK;
        }
        *out = m_Track->m_LoopType;
        return GR_OK;
    }

    // Retail: 0x06243260
    Genresult DACOM_API CFXAnimatedSingle::ComputeSlopes(unsigned long mode)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        m_Track->ComputeSlopes(mode);
        return GR_OK;
    }

    // 06242f20. The factory 06243390 runs it right after construction.
    Genresult DACOM_API CFXAnimatedSingle::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // FUN_06246660: the scan continues while NewTime < key or unordered. A stop right
    // after Index updates the time in place; otherwise the key is erased and re-inserted
    // as in FUN_06246780 (insert FUN_06246d50). No bounds check.
    int CFXAnimatedSingle::Track::SetKeyTime(int index, float newTime)
    {
        const int count = (int)m_Keys.size();
        int scan = 0;
        while (scan < count)
        {
            if (newTime >= m_Keys[scan].Time && scan != index)
                break;
            ++scan;
        }
        if (scan == index + 1)
        {
            m_Keys.data()[index].Time = newTime;
            return index;
        }

        const Key old = m_Keys.data()[index];
        Key moved;
        moved.Value = old.Value;
        moved.Time = newTime;
        moved.InSlope = old.InSlope;
        moved.OutSlope = old.OutSlope;
        m_Keys.erase(m_Keys.begin() + index);

        const int remaining = (int)m_Keys.size();
        int insert = 0;
        while (insert < remaining && !(newTime <= m_Keys[insert].Time))
            ++insert;
        m_Keys.insert(m_Keys.begin() + insert, moved);
        return insert;
    }

    // FUN_06246550(Mode): LoopType = 0; then for every adjacent pair (Prev, Cur):
    //   Dt and Dv are stored as float; only Dt < 1e-4 (ordered, DAT_0624f1a4) is clamped
    //   to 1e-4f. H = Dv / (Dt * 0.5) (DAT_0624bab8) stays on the x87 stack.
    //   0: Prev.OutSlope = 0xFFFFFFFF (step)      1: both = Dv / Dt
    //   2: Prev.Out = 0, Cur.In = H               3: Prev.Out = H, Cur.In = 0
    //   4: both 0
    //   5: Prev.Value <= Cur.Value (or unordered) -> as 3, greater -> as 2.
    //   6: Prev.Value >= Cur.Value (or unordered) -> as 3, less -> as 2.
    //   Other modes leave the pair alone.
    void CFXAnimatedSingle::Track::ComputeSlopes(unsigned long mode)
    {
        m_LoopType = 0;
        const int count = (int)m_Keys.size();
        int curIndex = 1;
        while (curIndex < count)
        {
            Key& prev = m_Keys[curIndex - 1];
            Key& cur = m_Keys[curIndex];
            float dt = cur.Time - prev.Time;
            const float dv = cur.Value - prev.Value;
            if (dt < 0.0001f)
                dt = 0.0001f;
            const double half = (double)dv / ((double)dt * 0.5f);
            switch (mode)
            {
            case RAMP_MODE_STEP:
                BitCopy(prev.OutSlope, 0xFFFFFFFF); // the step marker, tested as an integer
                break;
            case RAMP_MODE_LINEAR:
            {
                const float slope = (float)((double)dv / dt);
                cur.InSlope = slope;
                prev.OutSlope = slope;
                break;
            }
            case RAMP_MODE_EASE_IN:
                prev.OutSlope = 0.0f;
                cur.InSlope = (float)half;
                break;
            case RAMP_MODE_EASE_OUT:
                prev.OutSlope = (float)half;
                cur.InSlope = 0.0f;
                break;
            case RAMP_MODE_EASE_IN_OUT:
                prev.OutSlope = 0.0f;
                cur.InSlope = 0.0f;
                break;
            case RAMP_MODE_EASE_IN_WHEN_FALLING:
                if (prev.Value > cur.Value)
                {
                    prev.OutSlope = 0.0f;
                    cur.InSlope = (float)half;
                }
                else
                {
                    prev.OutSlope = (float)half;
                    cur.InSlope = 0.0f;
                }
                break;
            case RAMP_MODE_EASE_IN_WHEN_RISING:
                if (prev.Value < cur.Value)
                {
                    prev.OutSlope = 0.0f;
                    cur.InSlope = (float)half;
                }
                else
                {
                    prev.OutSlope = (float)half;
                    cur.InSlope = 0.0f;
                }
                break;
            default:
                break;
            }
            ++curIndex;
        }
    }

    // FUN_06246950 (cdecl, result in ST0): Hermite segment. Span stays on the x87 stack;
    // U is stored as float. A.OutSlope bits 0xFFFFFFFF mean step.
    double CFXAnimatedSingle::EvalSegment(const Key* a, const Key* b, float time)
    {
        if (a->Time == time)
            return a->Value;
        if (b->Time == time)
            return b->Value;
        const double span = static_cast<double>(b->Time) - a->Time;
        const float u = static_cast<float>((static_cast<double>(time) - a->Time) / span);
        const unsigned long outBits = BitCast<unsigned long>(a->OutSlope);
        if (outBits == 0xFFFFFFFF)
            return a->Value;
        const double u2 = static_cast<double>(u) * u;
        const double u3 = u * u2;
        const double twoU3 = u3 + u3;
        const double threeU2 = u2 * 3.0f;
        const double tangents = (((u3 - (u2 + u2)) + u) * a->OutSlope * span) +
                                ((u3 - u2) * b->InSlope * span);
        const double withA = tangents + ((twoU3 - threeU2) + 1.0f) * a->Value;
        return withA + (threeU2 - twoU3) * b->Value;
    }

    // FUN_062469f0(Time) on the track (low nibble of LoopType: before the first key,
    // high nibble: after the last; 0 holds the end value, 1 / 0x10 cycle, 2 / 0x20 cycle
    // with a value offset, 3 / 0x30 ping-pong, 4 / 0x40 extrapolate along the end slope).
    //   One key: only LoopType bit 0x4 (before) or 0x40 (after) goes on to the general
    //   path. The general path is also taken with no key at all and then reads begin[0]
    //   and begin[-1], as retail does. Rel = T - T0 is kept on the stack for fmod
    //   (_CIfmod) but rounded to float for Q. The lookup guesses
    //   ftol((T - T0) / Span * Last) and steps from there.
    double CFXAnimatedSingle::Track::Eval(float time)
    {
        const int count = (int)m_Keys.size();
        const Key* const begin = m_Keys.data();
        const unsigned long loop = m_LoopType;
        if (count == 1)
        {
            if (time == begin[0].Time)
                return begin[0].Value;
            if (time < begin[0].Time && (loop & LOOP_BEFORE_LINEAR) == 0)
                return begin[0].Value;
            if (time > begin[0].Time && (loop & LOOP_AFTER_LINEAR) == 0)
                return begin[0].Value;
        }

        const int last = count - 1;
        const Key* const lastKey = begin + last;
        const float t0 = begin[0].Time;
        const float v0 = begin[0].Value;
        const float tl = lastKey->Time;
        const float vl = lastKey->Value;
        const float span = tl - t0;
        float offset = 0.0f;

        if (time < t0)
        {
            const unsigned long mode = loop & LOOP_BEFORE_MASK;
            if (mode == 0)
                return v0;
            const double rel = static_cast<double>(time) - t0;
            const float relF = static_cast<float>(rel);
            const float fm = static_cast<float>(std::fmod(rel, static_cast<double>(span)));
            double q = static_cast<double>(relF) / span;
            if (q < 0.0f)
                q = q - 1.0f;
            const float n = static_cast<float>(RampFtol(q));
            switch (mode)
            {
            case LOOP_BEFORE_REPEAT:
                time = static_cast<float>(static_cast<double>(fm) + tl);
                break;
            case LOOP_BEFORE_REPEAT_OFFSET:
                time = static_cast<float>(static_cast<double>(fm) + tl);
                offset = static_cast<float>((static_cast<double>(vl) - v0) * n);
                break;
            case LOOP_BEFORE_OSCILLATE:
                if ((RampFtol(n) & 1) == 0)
                    time = static_cast<float>(static_cast<double>(fm) + tl);
                else
                    time = static_cast<float>(static_cast<double>(t0) - fm);
                break;
            case LOOP_BEFORE_LINEAR:
                return v0 - (static_cast<double>(t0) - time) * begin[0].InSlope;
            default:
                break;
            }
        }
        else if (time > tl)
        {
            const unsigned long mode = loop & LOOP_AFTER_MASK;
            if (mode == 0)
                return vl;
            const double rel = static_cast<double>(time) - t0;
            const float relF = static_cast<float>(rel);
            const float fm = static_cast<float>(std::fmod(rel, static_cast<double>(span)));
            double q = static_cast<double>(relF) / span;
            if (q < 0.0f)
                q = q - 1.0f;
            const float n = static_cast<float>(RampFtol(q));
            switch (mode)
            {
            case LOOP_AFTER_REPEAT:
                time = static_cast<float>(static_cast<double>(fm) + t0);
                break;
            case LOOP_AFTER_REPEAT_OFFSET:
                time = static_cast<float>(static_cast<double>(fm) + t0);
                offset = static_cast<float>((static_cast<double>(vl) - v0) * n);
                break;
            case LOOP_AFTER_OSCILLATE:
                if ((RampFtol(n) & 1) == 0)
                    time = static_cast<float>(static_cast<double>(fm) + t0);
                else
                    time = static_cast<float>(static_cast<double>(tl) - fm);
                break;
            case LOOP_AFTER_LINEAR:
                return vl - (static_cast<double>(tl) - time) * lastKey->OutSlope;
            default:
                break;
            }
        }

        const long guess = RampFtol((static_cast<double>(time) - t0) / span * last);
        const Key* probe = begin + guess;
        const Key* segmentA = nullptr;
        const Key* segmentB = nullptr;
        if (probe->Time > time)
        {
            while (probe > begin && !(probe->Time < time))
                --probe;
            segmentA = probe;
            segmentB = probe + 1;
        }
        else
        {
            while (probe <= lastKey && !(probe->Time > time))
                ++probe;
            segmentA = probe - 1;
            segmentB = probe;
        }
        return EvalSegment(segmentA, segmentB, time) + offset;
    }

    // ---- CFXAnimatedTransform (vtable 0x0624bbb8) ------------------------------------------

    const float CFXAnimatedTransform::s_ChannelDefaults[CFXAnimatedTransform::CHANNEL_COUNT] = {
        0.0f, 0.0f, 0.0f, // Translate X/Y/Z
        0.0f, 0.0f, 0.0f, // Rotate X/Y/Z (degrees)
        1.0f, 1.0f, 1.0f, // Scale X/Y/Z
    };

    // FUN_062434c0 (via FUN_06208620, which then stores vtable 0x0624bbb8): each channel
    // gets an FxAnimatedSingleRamp holding one default key, then Reset (FUN_062436a0,
    // inlined) rebuilds them all again, as retail does.
    CFXAnimatedTransform::CFXAnimatedTransform() : m_RefCount(1), m_PackedModes(0x435), m_ChannelFlags(0)
    {
        unsigned long index = 0;
        for (index = 0; index < CHANNEL_COUNT; ++index)
            m_Children[index] = nullptr;
        for (index = 0; index < CHANNEL_COUNT; ++index)
        {
            if (m_Children[index] != nullptr)
            {
                m_Children[index]->Release();
                m_Children[index] = nullptr;
            }
            const float weight = s_ChannelDefaults[index];
            CAnimatedSingleRamp* ramp = new CAnimatedSingleRamp();
            CFXAnimatedSingle* key = new CFXAnimatedSingle();
            key->SetWeight(weight);
            ramp->AddKey(0.0f, key);
            m_Children[index] = ramp;
            key->Release();
        }
        Reset();
    }

    // The QI table walk over {"1.11_IAnimatedTransform", "1.11_IDAComponent"}.
    // Retail: 0x0620b910
    Genresult DACOM_API CFXAnimatedTransform::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_AnimatedTransform) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IAnimatedTransform*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFXAnimatedTransform::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CFXAnimatedTransform();
        ::operator delete(this);
        return 0;
    }

    // Retail: 0x062436a0
    Genresult DACOM_API CFXAnimatedTransform::Reset()
    {
        unsigned long index = 0;
        for (index = 0; index < CHANNEL_COUNT; ++index)
        {
            m_Children[index]->Reset();
            CFXAnimatedSingle* key = new CFXAnimatedSingle();
            key->SetWeight(s_ChannelDefaults[index]);
            m_Children[index]->AddKey(0.0f, key);
            key->Release();
        }
        m_ChannelFlags = 0x1FF;
        return GR_OK;
    }

    // +0x10 LAB_06243770. No null test on Other.
    Genresult DACOM_API CFXAnimatedTransform::CopyFrom(IAnimatedTransform* other)
    {
        unsigned long index = 0;
        for (index = 0; index < CHANNEL_COUNT; ++index)
        {
            IDAComponent* otherChild = nullptr;
            other->GetChild(index, &otherChild);
            m_Children[index]->CopyFrom(static_cast<INestedSingleRamp*>(otherChild));
            if (otherChild != nullptr)
                otherChild->Release();
        }
        unsigned long a = 0;
        unsigned long b = 0;
        unsigned long c = 0;
        other->GetPackedModes(&a, &b, &c);
        SetPackedModes(a, b, c);
        other->GetChannelFlags(&m_ChannelFlags);
        return GR_OK;
    }

    // +0x14 LAB_06243830. No bounds or null tests.
    Genresult DACOM_API CFXAnimatedTransform::GetChild(unsigned long index, IDAComponent** out)
    {
        *out = m_Children[index];
        (*out)->AddRef();
        return GR_OK;
    }

    // +0x18 FUN_06243850: a channel's bit is set when every key still equals its default
    // (DAT_062575e8[i]; unordered counts as different). Retail reads key 0 on every pass
    // (06243894: the pushed index register is never advanced); FL_FIX_FX_ANIMATED_TRANSFORM_KEYS
    // tests key KeyIndex, so a channel whose later keys differ is evaluated.
    Genresult DACOM_API CFXAnimatedTransform::UpdateChannelFlags()
    {
        m_ChannelFlags = 0;
        unsigned long bit = 1;
        unsigned long index = 0;
        for (index = 0; index < CHANNEL_COUNT; ++index)
        {
            CAnimatedSingleRamp* child = m_Children[index];
            const int keyCount = child->GetKeyCount();
            bool matchesDefault = true;
            int keyIndex = 0;
            while (keyIndex < keyCount)
            {
                IDAComponent* entryObject = nullptr;
#if FL_FIX_FX_ANIMATED_TRANSFORM_KEYS
                Child->GetKeyValue(KeyIndex, &EntryObject);
#else
                child->GetKeyValue(0, &entryObject);
#endif
                IFxAnimatedSingle* entry = static_cast<IFxAnimatedSingle*>(entryObject);
                const int entryKeyCount = entry->GetKeyCount();
                float value = 0.0f;
                if (entryKeyCount == 0)
                {
                    entry->GetWeight(&value);
                }
                else if (entryKeyCount == 1)
                {
                    float triple[3] = {0.0f, 0.0f, 0.0f};
                    entry->GetKeyValue(0, triple);
                    value = triple[0];
                }
                else
                {
                    if (entry != nullptr)
                        entry->Release();
                    matchesDefault = false;
                    break;
                }
                if (!(value == s_ChannelDefaults[index]))
                {
                    if (entry != nullptr)
                        entry->Release();
                    matchesDefault = false;
                    break;
                }
                if (entry != nullptr)
                    entry->Release();
                ++keyIndex;
            }
            if (matchesDefault)
                m_ChannelFlags |= bit;
            bit = bit + bit;
        }
        return GR_OK;
    }

    // FUN_06243c50 (thiscall). DAT_0624d4c4 = 0x3c8efa35 (pi/180f). cos c uses the
    // unrounded angle, sin c the float-rounded one; cos a / cos b are stored as float,
    // sin a / sin b stay on the x87 stack. Each element is stored as float through the
    // native x87 kernels.
#pragma float_control(except, on, push)
    void CFXAnimatedTransform::BuildEulerRotation3X3(float* out9, const float& angleA,
                                                     const float& angleB, const float& angleC)
    {
        const float DEG_TO_RAD = 0.017453292f;

        const double radC = (double)angleC * DEG_TO_RAD;
        out9[1] = 0.0f;
        out9[4] = BitCast<float>(0x3F800000u);
        out9[5] = 0.0f;
        out9[7] = 0.0f;
        float radCf;
        StoreAlchemyFpuFloat(radCf, radC);
        const double cosC = ComputeAlchemyFpuCosineAndClear(radC, out9[3]);
        const double radCfExt = radCf;
        const double sinC = ComputeAlchemyFpuSine(radCfExt);
        StoreAlchemyFpuFloat(out9[0], cosC);
        StoreAlchemyFpuFloat(out9[2], sinC);
        StoreAlchemyFpuFloat(out9[6], -sinC);
        StoreAlchemyFpuFloat(out9[8], cosC);

        const double radA = (double)angleA * DEG_TO_RAD;
        float cosA;
        StoreAlchemyFpuFloat(cosA, ComputeAlchemyFpuCosine(radA));
        const double sinA = ComputeAlchemyFpuSine(radA);
        int column = 0;
        for (column = 0; column < 3; ++column)
        {
            const double row1 = out9[3 + column];
            StoreAlchemyFpuFloat(out9[3 + column],
                                 (double)cosA * row1 - sinA * out9[6 + column]);
            StoreAlchemyFpuFloat(out9[6 + column],
                                 (double)cosA * out9[6 + column] + row1 * sinA);
        }

        const double radB = (double)angleB * DEG_TO_RAD;
        float cosB;
        StoreAlchemyFpuFloat(cosB, ComputeAlchemyFpuCosine(radB));
        const double sinB = ComputeAlchemyFpuSine(radB);
        for (column = 0; column < 3; ++column)
        {
            const double row0 = out9[column];
            StoreAlchemyFpuFloat(out9[column],
                                 (double)cosB * row0 - sinB * out9[3 + column]);
            StoreAlchemyFpuFloat(out9[3 + column],
                                 (double)cosB * out9[3 + column] + row0 * sinB);
        }
    }

    // +0x2C LAB_06243a60. The ramp's outer time is TimeA. Rotation children are
    // evaluated in the order 4, 5, 3, then FUN_06243c50(Out; child3, child5, child4).
    void DACOM_API CFXAnimatedTransform::Evaluate(float timeA, float timeB,
                                                  Transform* out)
    {
        const unsigned long identityBits[12] = {
            0x3F800000, 0, 0, 0, 0x3F800000, 0, 0, 0, 0x3F800000, 0, 0, 0};
        std::memcpy(out, identityBits, sizeof(identityBits));

        if (m_ChannelFlags == CHANNEL_ALL_IDENTITY)
            return;

        // The two times are float parameters; retail pushes them into the child calls as raw
        // dwords.

        if ((m_ChannelFlags & CHANNEL_ROTATE_MASK) != CHANNEL_ROTATE_MASK)
        {
            CAnimatedSingleRamp* const child4 = m_Children[4];
            CAnimatedSingleRamp* const child5 = m_Children[5];
            CAnimatedSingleRamp* const child3 = m_Children[3];
            float rotate4;
            float rotate5;
            float rotate3;
            StoreAlchemyFpuFloat(rotate4, ForwardAppearanceSingleEval(child4, timeA, timeB));
            StoreAlchemyFpuFloat(rotate5, ForwardAppearanceSingleEval(child5, timeA, timeB));
            StoreAlchemyFpuFloat(rotate3, ForwardAppearanceSingleEval(child3, timeA, timeB));
            BuildEulerRotation3X3(&out->rotation.e[0][0], rotate3, rotate5, rotate4);
        }

        // Scale on a local identity's diagonal; the 3DMathEngine (DAT_06257c58, created
        // on first use) composes Scale * Out.
        if ((m_ChannelFlags & CHANNEL_SCALE_MASK) != CHANNEL_SCALE_MASK)
        {
            Transform scaleXform;
            std::memcpy(&scaleXform, identityBits, sizeof(identityBits));
            StoreAlchemyFpuFloat(scaleXform.rotation.e[0][0],
                                 ForwardAppearanceSingleEval(m_Children[6], timeA, timeB));
            StoreAlchemyFpuFloat(scaleXform.rotation.e[1][1],
                                 ForwardAppearanceSingleEval(m_Children[7], timeA, timeB));
            StoreAlchemyFpuFloat(scaleXform.rotation.e[2][2],
                                 ForwardAppearanceSingleEval(m_Children[8], timeA, timeB));

            CI3DMathEngine* math = Shared3DMath();
            Transform composed;
            math->MulTransform( // +0x1C
                composed,
                scaleXform,
                *out);
            *out = composed;
        }

        if ((m_ChannelFlags & CHANNEL_TRANSLATE_MASK) == CHANNEL_TRANSLATE_MASK)
            return;

        // Translation children are evaluated in the order 2, 1, 0.
        CAnimatedSingleRamp* const child2 = m_Children[2];
        CAnimatedSingleRamp* const child1 = m_Children[1];
        CAnimatedSingleRamp* const child0 = m_Children[0];
        float translate2;
        float translate1;
        StoreAlchemyFpuFloat(translate2, ForwardAppearanceSingleEval(child2, timeA, timeB));
        StoreAlchemyFpuFloat(translate1, ForwardAppearanceSingleEval(child1, timeA, timeB));
        StoreAlchemyFpuFloat(out->translation.x, ForwardAppearanceSingleEval(child0, timeA, timeB));
        out->translation.y = translate1;
        out->translation.z = translate2;
    }
#pragma float_control(pop)

} // namespace AlchemyImpl
