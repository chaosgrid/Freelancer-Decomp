// The spline path objects of Thorn: CV_CRSplinePath (position) and CV_CROrientationSplinePath
// (position plus orientation), sampled Catmull-Rom splines with the ICRSpline, IMotionPath and
// IPersistString facets.
//
// One class, CSplinePath, serves both component names; m_Orientation selects the variant (retail
// has two vtables, one per class). ThornCreateSplinePath is the entry point the factories in
// Thorn.cpp call; the arithmetic is in SplineMath.h. See docs/re/thorn.md. The comment below
// lists the retail entry points of the evaluators.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp, CV_CRSplinePath and CV_CROrientationSplinePath.

#include "ThornInternal.h"
#include "Port/BitCast.h"
#include "SplineMath.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <vector>

// Position: LAB_06f22dc0 -> FUN_06f230b0 (two FUN_06f21000 + lerp).
// Tangent: LAB_06f22d70 -> FUN_06f23230 (two FUN_06f213d0 + lerp).
// Orientation: LAB_06f22ec0 -> FUN_06f233b0 (two FUN_06f21770 + CI3DMathEngine+0x58).
// Look-at LAB_06f34180: X = -tangent, Y from existing out Y column, no identity fill.
// IMotionPath slot 5: position LAB_06f34420 (tangent -> quat); orientation LAB_06f35530
// (inner vtable+0x08). CSplinePath's IMotionPath overrides branch on m_Orientation (retail: two
// vptrs, one per class).

static const int MATH_MUL_QUAT_SLOT = 0x18 / 4;
static const int MATH_SLERP_SLOT = 0x58 / 4;
static const int MATH_QUAT_TO_MATRIX_SLOT = 0x54 / 4;
static const float QUAT_SIN_EPS = 0.001f;
static const int CR_SAMPLES = 16;              // inner +0x8
static const float CR_STEP = 0.0625f;          // inner +0xC = 0x3d800000
static const int SAMPLES_PER_SEGMENT = CR_SAMPLES + 1;

namespace
{
    // DAT_06f61e18: wrappers share this lazy cache; retail has no Release
    // consumer. The quaternion interpolation core uses DAT_06f61dd0.
    CI3DMathEngine* g_SplineMathEngine = nullptr;

    CI3DMathEngine* AcquireSplineMathEngine()
    {
        if (g_SplineMathEngine == nullptr)
            g_SplineMathEngine = ThornAcquire3DMathEngine();
        return g_SplineMathEngine;
    }

    // DAT_06f61dd0 is a distinct cache for quaternion interpolation.
    CI3DMathEngine* g_SplineCoreMathEngine = nullptr;

    CI3DMathEngine* AcquireSplineCoreMathEngine()
    {
        if (g_SplineCoreMathEngine == nullptr)
            g_SplineCoreMathEngine = ThornAcquire3DMathEngine();
        return g_SplineCoreMathEngine;
    }

    // FUN_06f249c0: the foreign result is distinct, even if Dst aliases A/B.
    void CoreQuatMul(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        CI3DMathEngine* math = AcquireSplineCoreMathEngine();
        Quaternion inputA;
        Quaternion inputB;
        Quaternion product;
        // The actual factory precedes all foreign operand reads. The sole
        // MulQuat producer is callback-free, and writes a separate scratch.
        inputA = a;
        inputB = b;
        math->MulQuat(product, inputA, inputB);
        dst = product;
    }

    void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
        const Quaternion& a, const Quaternion& b, const float* t)
    {
        Quaternion inputA;
        Quaternion inputB;
        Quaternion result;
        inputA = a;
        inputB = b;
        // QuatSlerp (+0x58) with the weight pushed as a raw dword, as retail (06f248dd).
        I3DMathEngineQuatSlerpRaw(math, result, inputA, inputB, t);
        dst = result;
    }

    void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t)
    {
        CI3DMathEngine* math = AcquireSplineCoreMathEngine();
        CoreQuatSlerpWithMath(math, dst, a, b, t);
    }

    // Inlined FUN_06f21770 inverse: unrounded ((X^2+Y^2)+Z^2)+W^2, reciprocal, one float store.
    void QuatInverseScaleRetail(const Quaternion& q, float& scale)
    {
        const float one = 1.0f;
        scale = one / (q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    }

    // 2t(1-t) with the product unrounded before the doubling.
    float SquadBlendRetail(const float* t)
    {
        const float one = 1.0f;
        const float blend = (one - *t) * *t * 2.0f;
        return blend;
    }

    // LAB_06f34420, 06f34440..345e8. The ordinary C++ candidate differs
    // at PC24/round-down: tangent {-0, min-subnormal, -min-subnormal}
    // produces matrix X 0x3f7fffff instead of 0x3f800000 in Release.
    // Debug also adds denormal-operand status through extra reloads.
    void BuildSlot5MatrixRetail(const Vector& tangent, Matrix* mat9)
    {
        float scratch[27];
        std::memcpy(scratch + 3, &tangent, sizeof(tangent));
        const float one = 1.0f;
        const float zero = 0.0f;
        __asm
        {
            lea edx, scratch
            fld dword ptr [edx + 14h]
            fmul dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 10h]
            faddp st(1), st(0)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 0ch]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx + 0ch]
            fmul st(0), st(1)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 14h]
            fstp st(0)
            fld dword ptr [edx + 0ch]
            fchs
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fchs
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fchs
            fstp dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul zero
            fld dword ptr [edx + 14h]
            fsub st(0), st(1)
            fstp dword ptr [edx + 18h]
            fld dword ptr [edx + 0ch]
            fmul zero
            fld dword ptr [edx + 14h]
            fmul zero
            fsubp st(1), st(0)
            fstp dword ptr [edx + 1ch]
            fsub dword ptr [edx + 0ch]
            fst dword ptr [edx + 20h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 18h]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 20h]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 20h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(2)
            fsubp st(1), st(0)
            fld dword ptr [edx + 14h]
            fmul st(0), st(3)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 20h]
            fsubp st(1), st(0)
            fstp dword ptr [edx + 28h]
            fld dword ptr [edx + 0ch]
            fmul st(0), st(2)
            fld dword ptr [edx + 10h]
            fmul st(0), st(4)
            fsubp st(1), st(0)
            fst dword ptr [edx + 2ch]
            fmul dword ptr [edx + 2ch]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 28h]
            faddp st(1), st(0)
            fld st(1)
            fmul st(0), st(2)
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 2ch]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 5ch]
            fxch st(1)
            fstp dword ptr [edx + 44h]
            fstp dword ptr [edx + 50h]
            fxch st(1)
            fstp dword ptr [edx + 40h]
            fstp dword ptr [edx + 4ch]
        }
        // Raw copies, as retail: the values may be subnormal (see above).
        BitCopy(scratch[18], scratch[3]);
        BitCopy(scratch[21], scratch[4]);
        BitCopy(scratch[24], scratch[5]);
        BitCopy(scratch[22], scratch[8]);
        std::memcpy(mat9, scratch + 16, 9 * sizeof(float));
    }

    void CatmullRomVec3(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3, float u,
                        Vector& out)
    {
        ThornSplineMath::CatmullRom3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    void CatmullRomTangent(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3,
                           float u, Vector& out)
    {
        ThornSplineMath::CatmullRomTangent3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    // FUN_06f34bc0 / FUN_06f35580 / LAB_06f34ca0 / LAB_06f356c0
    static const char g_PersistOpen[] = "OPEN";
    static const char g_PersistClosed[] = "CLOSED";
    static const char g_PersistFlagFmt[] = "%s, ";
    static const char g_PersistVec3Fmt[] = "{%f,%f,%f}, ";
    static const char g_PersistQuatFmt[] = "{%f,%f,%f,%f}, ";
    static const char g_PersistDigits[] = "0123456789.";
    static const char g_PersistNumberChars[] = "-0123456789.";
    static const unsigned long PERSIST_PREFIX_BYTES = 10;
    static const unsigned long PERSIST_VEC3_BYTES = 36;       // LAB_06f34ca0: count*9*4
    static const unsigned long PERSIST_ORIENT_VEC3_BYTES = 40; // LAB_06f356c0: count*5*8
    static const unsigned long PERSIST_QUAT_BYTES = 51;       // LAB_06f356c0: count*0x33

    // FUN_06f34a10 (Needed=3) / FUN_06f34ae0 (Needed=4).
    bool ParsePersistFloats(const char** cursor, float* out, int needed)
    {
        float local[4];
        int index = 0;
        do
        {
            const char* number = strpbrk(*cursor, g_PersistNumberChars);
            if (number == nullptr)
            {
                if (index == 0)
                    *cursor = nullptr;
                return false;
            }
            strspn(number, g_PersistDigits);
            const unsigned int span =
                (unsigned int)strspn(number, g_PersistNumberChars);
            if (span == 0)
                return false;
            local[index] = (float)atof(number);
            const char* after = number + span;
            *cursor = after;
            if (*after == '}' && index != needed - 1)
            {
                *cursor = nullptr;
                return false;
            }
            after += 1;
            index += 1;
            *cursor = after;
        } while (index < needed);

        if (index != needed)
            return false;
        if (needed == 3)
        {
            // The third float is loaded before the first output word, but
            // its explicit float store follows that first publication.
            volatile float x = local[0];
            volatile float y = local[1];
            const double z = (double)local[2];
            std::memcpy(out, const_cast<const float*>(&x), sizeof(float));
            volatile float storedZ = (float)z;
            std::memcpy(out + 1, const_cast<const float*>(&y), sizeof(float));
            std::memcpy(out + 2, const_cast<const float*>(&storedZ), sizeof(float));
            return true;
        }
        volatile float w = local[0];
        volatile float x = local[1];
        const double y = (double)local[2];
        std::memcpy(out, const_cast<const float*>(&w), sizeof(float));
        volatile float storedY = (float)y;
        const double z = (double)local[3];
        std::memcpy(out + 1, const_cast<const float*>(&x), sizeof(float));
        volatile float storedZ = (float)z;
        std::memcpy(out + 2, const_cast<const float*>(&storedY), sizeof(float));
        std::memcpy(out + 3, const_cast<const float*>(&storedZ), sizeof(float));
        return true;
    }

    // Retail FUN_06f36460 constructs a sentinel-backed ordered tree used as an index -> point
    // map; the VC6 node layout is not an ABI contract, so std::map preserves the ordering.
    // FUN_06f34f30 / FUN_06f35b40 are the manual teardowns of the point tree and of the
    // quaternion tree orientation LoadPersist builds; the port's RAII containers replace them.
    struct PersistPointTree
    {
        std::map<unsigned int, Vector> m_Entries;

        // FUN_06f36460 (thiscall): the two retail sentinel nodes and size = 0; the map's own
        // constructor.
        PersistPointTree() = default;
        // FUN_06f35e40 (thiscall, RET 8): the VC6 _Tree::insert(value), arguments the hidden
        // pair<iterator, bool> return and the (key, point) value. The port's member takes the key,
        // the point and the out pointer to the stored point, and returns the pair's bool.
        bool Insert(unsigned int key, const Vector& point, Vector*& outPoint);
        // FUN_06f35cc0 (thiscall, RET 4): _Tree::begin, argument the hidden iterator return. The
        // port's member hands out the first point (null when empty) and returns whether there is one.
        bool Begin(Vector*& outPoint);
    };

    // FUN_06f35e40 with the retail tree in unique-key mode (local_14 == 0).
    // The returned node is the existing value for a duplicate key, otherwise
    // the newly inserted value; insertion is ordered by the uint key.
    bool PersistPointTree::Insert(unsigned int key, const Vector& point, Vector*& outPoint)
    {
        std::map<unsigned int, Vector>::iterator found = m_Entries.lower_bound(key);
        if (found != m_Entries.end() && found->first == key)
        {
            outPoint = &found->second;
            return false;
        }
        std::pair<std::map<unsigned int, Vector>::iterator, bool> result =
            m_Entries.insert(std::make_pair(key, point));
        if (!result.second)
        {
            outPoint = &result.first->second;
            return false;
        }
        outPoint = &result.first->second;
        return true;
    }

    // FUN_06f35cc0: return the first in-order node (retail head->next).
    bool PersistPointTree::Begin(Vector*& outPoint)
    {
        std::map<unsigned int, Vector>::iterator found = m_Entries.begin();
        if (found == m_Entries.end())
        {
            outPoint = nullptr;
            return false;
        }
        outPoint = &found->second;
        return true;
    }

    // FUN_06f22030 22122..22176 keeps chord differences/norm extended.
    // C++ double spills and sqrt calls gave actual Debug/Release differences.
    // Publish the row directly: reloading a returned subnormal float adds DE.
    void AccumulateSegmentSampleRetail(Vector& prev, const Vector& cur,
                                       const float& globalOffset, float& segmentLength,
                                       float& sampleTime)
    {
        __asm
        {
            mov edx, cur
            mov ecx, prev
            fld dword ptr [edx]
            fsub dword ptr [ecx]
            mov eax, dword ptr [edx]
            fld dword ptr [edx + 4]
            mov ebx, dword ptr [edx + 8]
            fsub dword ptr [ecx + 4]
            mov edi, dword ptr [edx + 4]
            fld dword ptr [edx + 8]
            mov dword ptr [ecx], eax
            fsub dword ptr [ecx + 8]
            fld st(0)
            mov dword ptr [ecx + 8], ebx
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            mov dword ptr [ecx + 4], edi
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            mov eax, segmentLength
            fadd dword ptr [eax]
            fst dword ptr [eax]
            mov eax, globalOffset
            fadd dword ptr [eax]
            mov edx, sampleTime
            fstp dword ptr [edx]
        }
    }

    // Observe pending exceptions after Total is stored and before Time is published.
    __declspec(noinline) float ReadPublishedTotal(const float& total)
    {
        return total;
    }

    // FUN_06f222d0 22360..22397: the reciprocal of Total is not rounded before the 17 products.
    void NormalizeSegmentSamplesRetail(float* table, float total)
    {
        const float one = 1.0f;
        for (int index = 0; index < SAMPLES_PER_SEGMENT; ++index)
            table[index] = one / total * table[index];
    }

    // LAB_06f34180: normalize then negate the tangent, normalize
    // ExistingY x Forward, then negate normalize(RawFirstCross x ExistingX).
    // The two input columns are read before rotational output publication.
    void NormalizeLookAtVector(Vector& lookAt)
    {
        const float one = 1.0f;
        // The intrinsic C++ candidate changes PC24/RC_DOWN output bits and
        // spills Inverse to qword in Debug. 341cc..34215 retains it through
        // all three float stores; 342b5..342f7 uses the same arithmetic.
        __asm
        {
            mov edx, lookAt
            fld dword ptr [edx + 8]
            fmul dword ptr [edx + 8]
            fld dword ptr [edx + 4]
            fmul dword ptr [edx + 4]
            faddp st(1), st(0)
            fld dword ptr [edx]
            fmul dword ptr [edx]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx]
            fmul st(0), st(1)
            fstp dword ptr [edx]
            fld dword ptr [edx + 4]
            fmul st(0), st(1)
            fstp dword ptr [edx + 4]
            fld dword ptr [edx + 8]
            fmul st(0), st(1)
            fstp dword ptr [edx + 8]
            fstp st(0)
        }
    }

    // The first cross product computes X, Y, Z; the second Z, Y, X. Products are not rounded
    // before the difference.
    void CrossLookAtVector(Vector& result, const Vector& a, const Vector& b, bool reverseOrder)
    {
        if (!reverseOrder)
        {
            result.x = a.z * b.y - a.y * b.z;
            result.y = a.x * b.z - a.z * b.x;
            result.z = a.y * b.x - a.x * b.y;
        }
        else
        {
            result.z = a.x * b.y - a.y * b.x;
            result.y = a.z * b.x - a.x * b.z;
            result.x = a.y * b.z - a.z * b.y;
        }
    }

    void BuildLookAtFromTangent(const Vector& tangent, float* outXform)
    {
        Vector forward;
        forward = tangent;
        NormalizeLookAtVector(forward);
        forward.z = -forward.z;
        forward.y = -forward.y;
        forward.x = -forward.x;

        Vector upRef;
        upRef = {outXform[1], outXform[4], outXform[7]};

        Vector axisYRaw;
        CrossLookAtVector(axisYRaw, forward, upRef, false);
        Vector axisY;
        axisY = axisYRaw;
        NormalizeLookAtVector(axisY);

        // 342f9..34333 reads the old X column, and uses the unnormalized
        // first cross retained in the other local vector.
        Vector existingX;
        existingX = {*outXform, outXform[3], outXform[6]};
        Vector axisZ;
        CrossLookAtVector(axisZ, axisYRaw, existingX, true);
        const float one = 1.0f;
        // 3435d..343d2: the Z product precedes the first caller store, its
        // float store follows it. Ordinary Release publishes output before
        // its unmasked invalid exception; retain this arithmetic/store span.
        __asm
        {
            lea edx, axisZ
            fld dword ptr [edx]
            fmul dword ptr [edx]
            fld dword ptr [edx + 4]
            fmul dword ptr [edx + 4]
            faddp st(1), st(0)
            fld dword ptr [edx + 8]
            fmul dword ptr [edx + 8]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx]
            fmul st(0), st(1)
            fstp dword ptr [edx]
            fld dword ptr [edx + 4]
            fmul st(0), st(1)
            fstp dword ptr [edx + 4]
            fld dword ptr [edx + 8]
            fmul st(0), st(1)
            mov ecx, outXform
            mov eax, forward.x
            mov dword ptr [ecx], eax
            fstp dword ptr [edx + 8]
            mov eax, axisY.x
            mov dword ptr [ecx + 4], eax
            fstp st(0)
            mov eax, forward.y
            mov dword ptr [ecx + 12], eax
            mov eax, forward.z
            mov dword ptr [ecx + 24], eax
            mov eax, axisY.y
            mov dword ptr [ecx + 16], eax
            mov eax, axisY.z
            mov dword ptr [ecx + 28], eax
            fld dword ptr [edx + 8]
            fchs
            fld dword ptr [edx + 4]
            fchs
            fld dword ptr [edx]
            fchs
            fstp dword ptr [edx]
            fstp dword ptr [edx + 4]
            fstp dword ptr [edx + 8]
            mov eax, dword ptr [edx + 4]
            mov dword ptr [ecx + 20], eax
            mov eax, dword ptr [edx]
            mov dword ptr [ecx + 8], eax
            mov eax, dword ptr [edx + 8]
            mov dword ptr [ecx + 32], eax
        }
    }

    void QuatAdd(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        dst.w = a.w + b.w;
        dst.x = a.x + b.x;
        dst.y = a.y + b.y;
        dst.z = a.z + b.z;
    }

    // Called with Dst == Q (EvalCrOrientation); each component reads only its own input.
    void QuatScale(Quaternion& dst, const Quaternion& q, float s)
    {
        dst.w = s * q.w;
        dst.x = s * q.x;
        dst.y = s * q.y;
        dst.z = s * q.z;
    }

    // FUN_06f24070 is conjugation: W copied raw (integer moves, as retail), XYZ negated.
    void QuatConjugate(Quaternion& dst, const Quaternion& q)
    {
        const float x = -q.x;
        const unsigned int w = BitCast<unsigned int>(q.w);
        const float y = -q.y;
        const double z = -(double)q.z;
        BitCopy(dst.w, w);
        dst.x = x;
        const float storedZ = (float)z;
        dst.y = y;
        dst.z = storedZ;
    }

    // Standalone FUN_06f24190 keeps the ratio extended; the three
    // inline FUN_06f21770 log paths store it as float before scaling.
#pragma intrinsic(acos)
    __declspec(noinline) bool IsQuatLogAccepted(const float& w)
    {
        // An inline gate lets Release retain W for acos and pop it on the
        // fallback. That waiting pop precedes the retail raw W/XYZ stores.
        return std::fabs((double)w) < 1.0;
    }

    void QuatLogRetail(Quaternion& dst, const Quaternion& q, bool roundScale)
    {
        if (!IsQuatLogAccepted(q.w))
        {
            dst.w = 0.0f;
            dst.x = q.x;
            dst.y = q.y;
            dst.z = q.z;
            return;
        }

        // The mandatory modern std::acos call publishes a double result.
        // That published double is the input to the owned arithmetic below.
        const double angle = std::acos((double)q.w);
        const float epsilon = QUAT_SIN_EPS;
        float scale;
        float x;
        float y;
        float z;
        bool fallback = false;
        // The intrinsic candidate spills Z before publishing X/Y: with a
        // denormal Z and unmasked DE, both builds trap before those stores.
        // Retail publishes X/Y between the Z product and its float store.
        __asm
        {
            fld angle
            fld st(0)
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 1
            jnz LogCopyInput
            fxch st(1)
            fdiv st(0), st(1)
            cmp roundScale, 0
            je LogRetainedProducts
            // 218e9 stores Scale before discarding the retained sine.
            fstp scale
            fstp st(0)
            jmp LogArithmeticDone
        LogRetainedProducts:
            fxch st(1)
            fstp st(0)
            mov edx, q
            fld st(0)
            fmul dword ptr [edx + 4]
            fstp x
            fld st(0)
            fmul dword ptr [edx + 8]
            fstp y
            fmul dword ptr [edx + 12]
            mov ecx, dst
            mov eax, x
            mov dword ptr [ecx + 4], eax
            mov eax, y
            mov dword ptr [ecx + 8], eax
            fstp z
            mov dword ptr [ecx], 0
            mov eax, z
            mov dword ptr [ecx + 12], eax
            jmp LogArithmeticDone
        LogCopyInput:
            fstp st(0)
            fstp st(0)
            mov fallback, 1
        LogArithmeticDone:
        }
        if (fallback)
        {
            dst.w = 0.0f;
            dst.x = q.x;
            dst.y = q.y;
            dst.z = q.z;
            return;
        }
        if (roundScale)
        {
            Vector scaled;
            ThornSplineMath::Scale(&scaled.x, &q.x, scale);
            dst.w = 0.0f;
            dst.x = scaled.x;
            dst.y = scaled.y;
            dst.z = scaled.z;
        }
    }

    void QuatLog(Quaternion& dst, const Quaternion& q)
    {
        QuatLogRetail(dst, q, false);
    }

    // The first inline exp (06f21970) differs from standalone FUN_06f24670: it keeps the norm
    // for FSIN, but publishes a float scale before Scale3D.
    void QuatFirstControlExp(Quaternion& dst, const Quaternion& q)
    {
        const float epsilon = QUAT_SIN_EPS;
        float norm;
        float scale;
        bool scaleVector = false;
        // Intrinsic C++ changes FSIN/FCOS results and drops the float scale boundary in Release.
        __asm
        {
            mov edx, q
            fld dword ptr [edx + 4]
            fmul dword ptr [edx + 4]
            fld dword ptr [edx + 8]
            fmul dword ptr [edx + 8]
            faddp st(1), st(0)
            fld dword ptr [edx + 12]
            fmul dword ptr [edx + 12]
            faddp st(1), st(0)
            fsqrt
            fst norm
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 1
            jnz FirstExpCopyVector
            fdiv norm
            fstp scale
            mov scaleVector, 1
            jmp FirstExpVectorReady
        FirstExpCopyVector:
            fstp st(0)
        FirstExpVectorReady:
        }
        Quaternion result;
        if (scaleVector)
            ThornSplineMath::Scale(&result.x, &q.x, scale);
        else
        {
            result.x = q.x;
            result.y = q.y;
            result.z = q.z;
        }
        // FCOS follows Scale3D, and consumes its explicit float norm.
        __asm
        {
            fld norm
            fcos
            fstp result.w
        }
        dst = result;
    }

    // FUN_06f24670 rounds the norm before FSIN. The first inline exp
    // in FUN_06f21770 keeps it extended for FSIN, but division/FCOS
    // still use its explicit float copy in both paths.
    void QuatExpRetail(Quaternion& dst, const Quaternion& q, bool keepNormForSin)
    {
        const float epsilon = QUAT_SIN_EPS;
        float norm;
        Quaternion result;
        result.x = q.x;
        result.y = q.y;
        result.z = q.z;
        __asm
        {
            mov edx, q
            fld dword ptr [edx + 4]
            fmul st(0), st(0)
            fld dword ptr [edx + 8]
            fmul st(0), st(0)
            faddp st(1), st(0)
            fld dword ptr [edx + 12]
            fmul st(0), st(0)
            faddp st(1), st(0)
            fsqrt
            fst norm
            cmp keepNormForSin, 0
            jne ExpSin
            fstp st(0)
            fld norm
        ExpSin:
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 01h
            jnz ExpPopSin
            fdiv norm
            lea ecx, result
            fld st(0)
            fmul dword ptr [edx + 4]
            fstp dword ptr [ecx + 4]
            fld st(0)
            fmul dword ptr [edx + 8]
            fstp dword ptr [ecx + 8]
            fmul dword ptr [edx + 12]
            fstp dword ptr [ecx + 12]
            jmp ExpCos
        ExpPopSin:
            fstp st(0)
            // Standalone fallback copies via FLD/FSTP; the inline first
            // control copies raw words. Preserve even signaling NaN handling.
            cmp keepNormForSin, 0
            jne ExpCos
            lea ecx, result
            fld dword ptr [edx + 12]
            fld dword ptr [edx + 8]
            fld dword ptr [edx + 4]
            fld norm
            fcos
            fstp dword ptr [ecx]
            fstp dword ptr [ecx + 4]
            fstp dword ptr [ecx + 8]
            fstp dword ptr [ecx + 12]
            jmp ExpDone
        ExpCos:
            lea ecx, result
            fld norm
            fcos
            fstp dword ptr [ecx]
        ExpDone:
        }
        dst = result;
    }

    void QuatExp(Quaternion& dst, const Quaternion& q)
    {
        QuatExpRetail(dst, q, false);
    }

    // Retail (FUN_06f249c0, inlined in FUN_06f21770) never tests the MulQuat result before
    // taking its log.
    void QuatLogDiff(Quaternion& dst, const Quaternion& invCenter, const Quaternion& neighbor, bool roundScale)
    {
        Quaternion product;
        CoreQuatMul(product, invCenter, neighbor);
        if (roundScale)
            QuatLogRetail(dst, product, true);
        else
            QuatLog(dst, product);
    }

#pragma float_control(except, on, push)
    __declspec(noinline) void AddFirstControlComponent(float* output, const float* prev, const float* next)
    {
        // Ordinary inline addition reverses the loads in Release: loading
        // a denormal Next first adds DE even when a qNaN Prev suppresses it.
        *output = *prev + *next;
    }
#pragma float_control(pop)

    // Inner squad control: q * exp(-1/4 (log(q^{-1} q_prev) + log(q^{-1} q_next))).
    // Retail never checks any of the three math results.
    void QuatSquadControl(Quaternion& dst, const Quaternion& prev, const Quaternion& center,
                          const Quaternion& next, const Quaternion& invCenter, bool firstControl)
    {
        Quaternion logPrev;
        Quaternion logNext;
        QuatLogDiff(logPrev, invCenter, prev, true);
        QuatLogDiff(logNext, invCenter, next, firstControl);

        Quaternion sum;
        if (firstControl)
        {
            // Retail inlines four rounded sums in Z/Y/X/W order.
            AddFirstControlComponent(&sum.z, &logPrev.z, &logNext.z);
            AddFirstControlComponent(&sum.y, &logPrev.y, &logNext.y);
            AddFirstControlComponent(&sum.x, &logPrev.x, &logNext.x);
            AddFirstControlComponent(&sum.w, &logPrev.w, &logNext.w);
        }
        else
            QuatAdd(sum, logPrev, logNext);
        Quaternion scaled;
        QuatScale(scaled, sum, -0.25f);

        Quaternion expQ;
        if (firstControl)
            QuatFirstControlExp(expQ, scaled);
        else
            QuatExp(expQ, scaled);
        CoreQuatMul(dst, center, expQ);
    }

    // FUN_06f248c0: squad(q1,a,b,q2,t) = slerp(slerp(q1,q2,t), slerp(a,b,t), 2t(1-t))
    // None of the three slerp results is tested; the output is always stored.
    void QuatSquad(Quaternion& dst, const Quaternion& q1, const Quaternion& a, const Quaternion& b,
                   const Quaternion& q2, const float* t)
    {
        Quaternion slerpAb;
        Quaternion slerpQ;
        CoreQuatSlerp(slerpAb, a, b, t);
        CoreQuatSlerp(slerpQ, q1, q2, t);
        // The math cache is acquired BEFORE T is read for Blend.
        CI3DMathEngine* math = AcquireSplineCoreMathEngine();
        const float blend = SquadBlendRetail(t);
        CoreQuatSlerpWithMath(math, dst, slerpQ, slerpAb, &blend);
    }

    // FUN_06f21770: Catmull-Rom quaternion on Q0..Q3 at U. No inner math result is tested and
    // the function always succeeds.
    bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                           const Quaternion& q3, float u, Quaternion& out)
    {
        // Both center inverses precede the first callback-capable math call.
        float scaleA;
        QuatInverseScaleRetail(q1, scaleA);
        Quaternion inverseA;
        QuatConjugate(inverseA, q1);
        QuatScale(inverseA, inverseA, scaleA);
        float scaleB;
        QuatInverseScaleRetail(q2, scaleB);
        Quaternion inverseB;
        QuatConjugate(inverseB, q2);
        QuatScale(inverseB, inverseB, scaleB);
        Quaternion controlA;
        Quaternion controlB;
        QuatSquadControl(controlA, q0, q1, q2, inverseA, true);
        QuatSquadControl(controlB, q1, q2, q3, inverseB, false);
        QuatSquad(out, q1, controlA, controlB, q2, &u);
        return true;
    }

    struct SplineCoreStorage
    {
        // Construction/unwind order: Points, Quats, Times, sample rows.
        std::vector<Vector> points;
        std::vector<Quaternion> quats;
        std::vector<float> times;
        std::vector<std::vector<float>> sampleRows;
    };

    // Three real bases, as retail: +0 ICRSpline, +4 IMotionPath, +8 IPersistString (the
    // {IID, offset} table .rdata:06f5acd4 answers offsets 0 / 4 / 8).
    class CSplinePath final : public ICRSpline, public IMotionPath, public IPersistString
    {
    public:
        CSplinePath(bool orientation)
            : m_Outer(nullptr),
              m_Inner(this, &CSplinePath::InnerQueryInterface, &CSplinePath::InnerDestroy),
              m_Points(nullptr), m_Times(nullptr),
              m_Quats(nullptr), m_LiveCount(0), m_PointCount(0), m_FirstLive(1), m_LastLive(0),
              m_SampleTableRows(0), m_TotalLength(0.0f), m_Orientation(orientation),
              m_OrientationReady(false), m_Closed(false), m_InnerAllocated(false)
        {
            // LAB_06f37400: [obj+0x70] = &obj->inner until the factory
            // installs Desc->Outer (see Aggregate()).
            m_Outer = &m_Inner;
        }

        // FUN_06f34ff0 / FUN_06f34850 (~CV_CROrientationSplinePath /
        // ~CV_CRSplinePath): reset the vtables, then -- if the inner spline
        // core at +0xc exists -- run FUN_06f34890 on it (the core's own
        // member-wise teardown: per-segment FUN_06f23610 vector<float> frees
        // over the +0x48 sample-table array, then the +0x38 / +0x28 / +0x18
        // bulk frees), free the core and zero +0xc.  The port folds the core
        // into this object, so FreePath() is that whole sequence.
        ~CSplinePath() { FreePath(); }

        // LAB_06f37400 aggregation step: the controlling unknown is the
        // caller's Outer when aggregated, else the embedded inner unknown.
        // Returns the inner unknown (what retail writes to *Desc->InnerOut).
        IDAComponent* Aggregate(IDAComponent* outer)
        {
            m_Outer = (outer != nullptr) ? outer : static_cast<IDAComponent*>(&m_Inner);
            return &m_Inner;
        }

        // FUN_06f378d0 / 8e0 / 8f0 (also reached from the other facets' thunks): forward to
        // the controlling unknown at +0x70.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }

        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return m_Outer->Release(); }

        // LAB_06f377c0, the inner unknown's NON-delegating QueryInterface over the table at
        // .rdata:06f5acd4. Case-sensitive (strcmp, not ThornNameEqual). A hit AddRefs through
        // the facet's own delegating AddRef, so an aggregating outer sees it.
        Genresult NonDelegatingQueryInterface(const char* iid, void** out)
        {
            void* selectedInterface;
            if (std::strcmp(iid, Iids::g_CRSpline) == 0)
                selectedInterface = static_cast<ICRSpline*>(this);
            else if (std::strcmp(iid, Iids::g_MotionPath) == 0)
                selectedInterface = static_cast<IMotionPath*>(this);
            else if (std::strcmp(iid, Iids::g_PersistString) == 0)
                selectedInterface = static_cast<IPersistString*>(this);
            else
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            // The selected facet is retained across the delegating AddRef.
            AddRef();
            *out = selectedInterface;
            return GR_OK;
        }

        static Genresult InnerQueryInterface(void* owner, const char* iid, void** out)
        {
            return static_cast<CSplinePath*>(owner)->NonDelegatingQueryInterface(iid, out);
        }

        // LAB_06f37890 at zero: FUN_06f34850 (dtor) + FUN_06f57e26 (free).
        static void InnerDestroy(void* owner) { delete static_cast<CSplinePath*>(owner); }

        // FUN_06f34950: outer wrapper rejects a missing inner object or an
        // index >= LastLive (FUN_06f224f0), then forwards to FUN_06f22880.
        Genresult DACOM_API SetPoint(unsigned int index, float* outPoint) override
        {
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return SetPointInternal((int)index, outPoint);
        }

        Genresult DACOM_API LoadPoints(const float* pts, unsigned long count) override
        {
            return LoadPointsInternal(pts, (int)count);
        }

        // FUN_06f22880: update one live point, repair the endpoint ghosts, and
        // rebuild the arc-length samples. The public wrapper validates the
        // live-point index before reaching this mutator.
        Genresult SetPointInternal(int index, const float* point)
        {
            // Retail +0x10 is the complete allocated point count (N+3).
            // Slot3 already restricts Index < LastLive, so Index+1 is valid.
            if ((unsigned int)index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            int storageIndex = (int)((unsigned int)index + 1);
            // Retail redirects the closing duplicate itself to FirstLive;
            // the final real point at LastLive-1 remains a separate record.
            if (m_Closed && storageIndex == m_LastLive)
                storageIndex = m_FirstLive;

            m_Points[storageIndex] = {*point, point[1], point[2]};

            if (!m_Closed)
            {
                m_Points[0] = m_Points[1];
                m_Points[m_LastLive + 1] = m_Points[m_LastLive];
            }
            else
            {
                m_Points[m_LastLive] = m_Points[m_FirstLive];
                m_Points[m_LastLive + 1] = m_Points[m_FirstLive + 1];
                m_Points[0] = m_Points[m_LastLive - 1];
            }

            RebuildSampleTables();
            return GR_OK;
        }

        // LAB_06f34930 -> FUN_06f224f0: return inner+0x58 (LastLive).
        // FUN_06f22500 sets it to N+1 for a closed path, N for an open path.
        unsigned long DACOM_API GetPointCount() override
        {
            if (!m_InnerAllocated)
                return 0;
            return (unsigned long)m_LastLive;
        }

        // FUN_06f34990 / FUN_06f349d0: wrapper-level failure is -1; the
        // inner accessors use -2 only after a valid wrapper dispatch.
        Genresult DACOM_API GetPoint(unsigned int index, float* outPoint) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetPointRetail(index, outPoint);
        }

        Genresult DACOM_API GetPointTime(unsigned int index, float* outValue) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetTimeRetail(index, outValue);
        }
        // LAB_06f347a0: forward the requested open/closed byte to the inner
        // path, repair its ghost points and rebuild normalized arc lengths.
        Genresult DACOM_API SetClosed(unsigned char closed) override
        {
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            return GR_OK;
        }
        // Retail LAB_06f347c0 forwards to FUN_06f225f0, which returns the
        // closed-state byte (not a Genresult success code).
        Genresult DACOM_API IsClosed() override
        {
            return (Genresult)m_Closed;
        }
        // 351e0: missing inner / unsigned Index >= LastLive -> -1;
        // otherwise return the actual orientation setter result.
        // Position-only slot10 (347d0) returns -7 without reading inputs.
        Genresult DACOM_API SetOrientation(unsigned int index, float* orientation) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return SetOrientationInternal(index, orientation);
        }
        // 35220: require an inner and Count == its LastLive snapshot.
        // Each four-word source record is forwarded; ignore setter returns.
        // Position-only slot11 (347e0) returns -7 without reading inputs.
        Genresult DACOM_API SetOrientations(unsigned int count, float* records) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || count != (unsigned int)m_LastLive)
                return (Genresult)(-1);
            for (unsigned int index = 0; index < count; ++index)
                SetOrientationInternal(index, records + index * 4);
            return GR_OK;
        }
        // 353d0: missing inner / unsigned Index > LastLive fail; delegate raw getter.
        // Position-only slot12 (34810) returns -7 independently.
        Genresult DACOM_API GetOrientation(unsigned int index, float* outOrientation) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetOrientationRetail(index, outOrientation);
        }
        // Slot 13. Position-only LAB_06f347f0 (vtable PTR_LAB_06f5aa78) returns -7. The
        // orientation variant LAB_06f35270 (vtable PTR_LAB_06f5aaf0) converts the 3x3 matrix at
        // MatrixRecords[0..8] to a quaternion (DAT_06f61e18 math, +0x50), takes the position from
        // the next three floats, sets the point through vtable+0xc (failure -> -1) and then the
        // orientation through vtable+0x28, returning that result.
        Genresult DACOM_API SetTransform(unsigned int index, const float* matrixRecords) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            CI3DMathEngine* math = AcquireSplineMathEngine();
            Matrix matrixInput;
            Quaternion quaternionResult;
            std::memcpy(&matrixInput, matrixRecords, sizeof(matrixInput));
            math->MatrixToQuaternion(quaternionResult, matrixInput);
            Quaternion quat;
            quat = quaternionResult;

            const float* nextRecord = matrixRecords + 9;
            float position[3];
            std::memcpy(position, nextRecord, sizeof(position));
            Genresult positionResult = SetPoint(index, position);
            if (positionResult != GR_OK)
                return (Genresult)(-1);

            return SetOrientation(index, &quat.w);
        }
        // 06f352f0: the raw position copy precedes math acquisition; both bulk setters' results
        // are ignored. Position-only 06f34800 returns -7.
        Genresult DACOM_API SetTransforms(unsigned int count, const float* transformRecords) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated)
                return (Genresult)(-1);

            float* positionBuffer = new float[count * 3];
            float* quatBuffer = new float[count * 4];
            for (unsigned int index = 0; index < count; ++index)
            {
                const float* record = transformRecords + index * 12;
                std::memcpy(positionBuffer + index * 3, record + 9, 3 * sizeof(float));

                CI3DMathEngine* math = AcquireSplineMathEngine();
                Matrix matrixInput;
                Quaternion quaternionResult;
                std::memcpy(&matrixInput, record, sizeof(matrixInput));
                math->MatrixToQuaternion(quaternionResult, matrixInput);
                std::memcpy(quatBuffer + index * 4, &quaternionResult, sizeof(quaternionResult));
            }

            LoadPoints(positionBuffer, count);
            SetOrientations(count, quatBuffer);

            delete[] positionBuffer;
            delete[] quatBuffer;
            return GR_OK;
        }
        // Slot 15. Position-only LAB_06f34820 returns -7. Orientation LAB_06f35410: Index ==
        // LastLive is accepted (as slot 12); the getter results (FUN_06f22b70 / FUN_06f229b0)
        // are discarded; position goes to floats 9..11 and the matrix (math +0x54) to 0..8. The
        // common exit returns -1 even after writing the record.
        Genresult DACOM_API GetTransform(unsigned int index, float* outTransform) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || (unsigned int)m_LastLive < index)
                return (Genresult)(-1);
            Quaternion quat;
            Vector position;
            // Both getter results are discarded and their outputs consumed.
            GetOrientationRetail(index, &quat.w);
            GetPointRetail(index, &position.x);
            std::memcpy(outTransform + 9, &position, sizeof(position));

            CI3DMathEngine* math = AcquireSplineMathEngine();
            Quaternion quaternionInput;
            Matrix matrixResult;
            quaternionInput = quat;
            math->QuaternionToMatrix(matrixResult, quaternionInput);
            std::memcpy(outTransform, &matrixResult, sizeof(matrixResult));
            return (Genresult)(-1);
        }

        // LAB_06f34670 (IMotionPath slot 7) -> FUN_06f224e0: inner+0x4, the un-normalised total
        // arc length that FUN_06f22630 accumulates and FUN_06f22600 divides the time table by
        // (RebuildSampleTables' Total).
        Genresult PathLength(float* outLength) const
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            *outLength = GetCoreLength();
            return GR_OK;
        }

        float GetCoreLength() const
        {
            return m_TotalLength;
        }

        // Retail FUN_06f229b0/FUN_06f229f0/FUN_06f22b70 are the raw spline
        // accessors used by the path vtable.  Keep their bounds and error
        // values here even though the public interface uses higher-level
        // evaluation methods.
        Genresult GetPointRetail(unsigned int index, float* out) const
        {
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            const Vector& point = m_Points[index + 1];
            // One component at a time, preserving overlap.
            *out = point.x;
            out[1] = point.y;
            out[2] = point.z;
            return GR_OK;
        }

        Genresult GetTimeRetail(unsigned int index, float* out) const
        {
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            *out = m_Times[index + 1];
            return GR_OK;
        }

        Genresult GetOrientationRetail(unsigned int index, float* out) const
        {
            if (!m_OrientationReady)
                return (Genresult)(-8);
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            const Quaternion& orientation = m_Quats[index + 1];
            *out = orientation.w;
            out[1] = orientation.x;
            out[2] = orientation.y;
            out[3] = orientation.z;
            return GR_OK;
        }

        // Slot 4. The orientation variant's FUN_06f350d0 frees the four core blocks
        // (+0x48/+0x38/+0x28/+0x18), then builds a fresh 0x60-byte core from (Pts, Count)
        // with FUN_06f22d30 and FUN_06f22ca0 -- this method's sequence for nonempty input.
        // Deviation: with Count 0 retail's FUN_06f21ca0 leaves the vectors empty and
        // +0x54/+0x58 unwritten, and FUN_06f22630 then stores through the null Times vector
        // (+0x38) and faults; the port leaves an empty core. With Count 1 retail grows the
        // point vector with an uninitialised stack fill that the start ghost reads as P2; the
        // port's storage is zeroed.
        Genresult LoadPointsInternal(const float* pts, int count)
        {
            FreePath();
            m_CoreStorage = std::make_unique<SplineCoreStorage>();
            struct ConstructionCleanup
            {
                CSplinePath* owner;
                bool complete;
                ~ConstructionCleanup()
                {
                    if (!complete)
                        owner->FreePath();
                }
            } cleanup = {this, false};
            m_Closed = false;
            const unsigned int unsignedCount = (unsigned int)count;
            if (unsignedCount != 0)
            {
                m_LiveCount = count;
                m_FirstLive = 1;
                m_LastLive = count;
                m_PointCount = (int)(unsignedCount + 3);
                AllocStorage();
                for (unsigned int index = 0; index < unsignedCount; ++index)
                    std::memcpy(m_Points + m_FirstLive + index, pts + index * 3, sizeof(Vector));
                ApplyCtorGhosts();
                RebuildSampleTables();
            }
            // The outer +0xc pointer is published only after construction.
            m_InnerAllocated = true;
            cleanup.complete = true;
            if (m_Orientation)
                FillIdentityQuats();
            return GR_OK;
        }

        bool HasInnerSpline() const { return m_InnerAllocated; }

        Genresult EvaluatePosition(const float* t, float* outVec3) const
        {
            EvalPosition(t, outVec3);
            return GR_OK;
        }

        // LAB_06f34640: inner slot 0 is the tangent evaluator, not the
        // composite transform slot. Both core vtables dispatch three words.
        Genresult EvaluateLookAt(const float* t, float* outVec3) const
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            EvalTangent(t, outVec3);
            return GR_OK;
        }

        Genresult EvaluateTransform(const float* t, float* outXform)
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            Vector position;
            if (m_Orientation)
            {
                EvalPosition(t, &position.x);
                std::memcpy(outXform + 9, &position, sizeof(position));
                Quaternion orientation;
                EvalOrientation(t, &orientation.w);
                CI3DMathEngine* math = AcquireSplineMathEngine();
                Quaternion quaternionInput;
                quaternionInput = orientation;
                Matrix matrixResult;
                math->QuaternionToMatrix(matrixResult, quaternionInput);
                std::memcpy(outXform, &matrixResult, sizeof(matrixResult));
                return GR_OK;
            }

            // Allocated valid rows cannot fail these evaluations; the guards
            // cover only retail's missing-row/no-output storage domains.
            if (!EvalPosition(t, &position.x))
                return GR_GENERIC;
            std::memcpy(outXform + 9, &position, sizeof(position));
            Vector tangent;
            if (!EvalTangent(t, &tangent.x))
                return GR_GENERIC;
            BuildLookAtFromTangent(tangent, outXform);
            return GR_OK;
        }

        // LAB_06f34420 (PTR_LAB_06f5ab68) / LAB_06f35530 (PTR_LAB_06f5aad0). Out = quat WXYZ.
        Genresult EvaluateOrientation(const float* t, float* out)
        {
            // Both concrete slot-5 bodies test the logical inner owner first.
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            if (m_Orientation)
            {
                // 35530 forwards the actual caller output and discards GR.
                EvalOrientation(t, out);
                return GR_OK;
            }

            Vector tangent;
            // A failed inner path has no defined retail tangent storage:
            // empty/open-one cores or segment zero read outside its row
            // or neighbor array. Preserve the defined output path below.
            if (!EvalTangent(t, &tangent.x))
                return (Genresult)(-1);
            Matrix mat9;
            BuildSlot5MatrixRetail(tangent, &mat9);
            CI3DMathEngine* math = AcquireSplineMathEngine();
            Matrix matrixInput;
            matrixInput = mat9;
            Quaternion quaternionResult;
            math->MatrixToQuaternion(quaternionResult, matrixInput);
            std::memcpy(out, &quaternionResult, sizeof(quaternionResult));
            return GR_OK;
        }

        unsigned long PersistEstimateSize() const
        {
            const unsigned long positionCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            if (!m_Orientation)
                return positionCount * PERSIST_VEC3_BYTES + PERSIST_PREFIX_BYTES;

            const unsigned long orientationCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            return positionCount * PERSIST_ORIENT_VEC3_BYTES
                + orientationCount * PERSIST_QUAT_BYTES + PERSIST_PREFIX_BYTES;
        }

        Genresult LoadPersist(const char* text)
        {
            if (text == nullptr)
                return GR_GENERIC;

            PersistPointTree tree;
            std::optional<std::vector<Quaternion>> parsedQuats;
            if (m_Orientation)
                parsedQuats.emplace();

            // Both retail owners precede the six-byte CLOSED comparison.
            const bool closed =
                (strncmp(text, g_PersistClosed, sizeof(g_PersistClosed) - 1) == 0);
            unsigned int pointIndex = 0;
            bool readQuaternions = m_Orientation;
            bool missingQuaternion = false;
            const char* cursor = text;
            while (cursor != nullptr)
            {
                Vector point;
                if (!ParsePersistFloats(&cursor, &point.x, 3))
                {
                    // The parser's cursor controls retry, including a failed
                    // later number which leaves that cursor nonnull.
                    continue;
                }
                Vector* storedPoint = nullptr;
                tree.Insert(pointIndex, point, storedPoint);
                std::memcpy(storedPoint, &point, sizeof(point));
                if (readQuaternions)
                {
                    const char* savedCursor = cursor;
                    Quaternion quat;
                    if (ParsePersistFloats(&cursor, &quat.w, 4))
                        parsedQuats->push_back(quat);
                    else
                    {
                        cursor = savedCursor;
                        readQuaternions = false;
                        missingQuaternion = true;
                    }
                }
                pointIndex += 1;
            }

            // Retail: if (count <= 1) skip slot 4 / FUN_06f22500, return -1.
            if (pointIndex <= 1)
                return GR_GENERIC;

            const unsigned int count = pointIndex;
            float* packed = new float[count * 3];
            float* packedQuats = nullptr;
            if (m_Orientation)
                packedQuats = new float[count * 4];

            // FUN_06f35cc0 + repeated FUN_06f35e40 lookups: enumerate the
            // ordered tree by keys 0..count-1, matching retail's packed array.
            Vector* firstPoint = nullptr;
            tree.Begin(firstPoint);
            unsigned int written = 0;
            for (std::map<unsigned int, Vector>::const_iterator it = tree.m_Entries.begin();
                 it != tree.m_Entries.end(); ++it)
            {
                std::memcpy(packed + written * 3, &it->second, sizeof(Vector));
                if (m_Orientation)
                {
                    if (missingQuaternion)
                    {
                        const unsigned int identityWords[4] = {0x3f800000u, 0u, 0u, 0u};
                        std::memcpy(packedQuats + written * 4, identityWords, sizeof(identityWords));
                    }
                    else
                        std::memcpy(packedQuats + written * 4, &(*parsedQuats)[written], sizeof(Quaternion));
                }
                written++;
            }

            LoadPointsInternal(packed, (int)written);
            if (m_Orientation)
                SetOrientations(written, packedQuats);
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            if (m_Orientation)
            {
                delete[] packed;
                delete[] packedQuats;
            }
            // Position variant: retail never frees its packed XYZ copy (06f34dc5), on either
            // the normal or the EH path; the leak is kept.
            return GR_OK;
        }

        Genresult SavePersist(char* buffer, unsigned long size)
        {
            // FUN_06f34bc0: ICRSpline slot 5 = LastLive, then persist slot 5 size check.
            const unsigned long savedCount = GetPointCount();
            const unsigned long requiredSize = PersistEstimateSize();
            if (savedCount == 0 || requiredSize > size)
                return GR_GENERIC;

            const bool closedToken = m_Closed;
            const int used =
                sprintf(buffer, g_PersistFlagFmt, closedToken ? g_PersistClosed : g_PersistOpen);

            unsigned long offset = (unsigned long)used;

            // FUN_06f22500(inner, 0) -- force OPEN ghosts, then emit SavedCount points via slot 6.
            m_Closed = false;
            ApplyPersistGhosts();
            RebuildSampleTables();

            unsigned int written = 0;
            while (written < savedCount)
            {
                Vector point;
                GetPointRetail(written, &point.x);
                volatile double pointZ = (double)point.z;
                volatile double pointY = (double)point.y;
                volatile double pointX = (double)point.x;
                const int vecWrote =
                    sprintf(buffer + offset, g_PersistVec3Fmt, pointX, pointY, pointZ);

                offset += (unsigned long)vecWrote;

                if (m_Orientation)
                {
                    Quaternion quat;
                    GetOrientationRetail(written, &quat.w);
                    volatile double quatZ = (double)quat.z;
                    volatile double quatY = (double)quat.y;
                    volatile double quatX = (double)quat.x;
                    volatile double quatW = (double)quat.w;
                    const int quatWrote =
                        sprintf(buffer + offset, g_PersistQuatFmt, quatW, quatX, quatY, quatZ);

                    offset += (unsigned long)quatWrote;
                }

                if (offset >= size)
                    break;
                written += 1;
            }
            if (written != savedCount)
                return GR_GENERIC;
            return GR_OK;
        }

        // IMotionPath facet (+4; tables .rdata:06f5ab68 position / 06f5ac68 orientation).
        // QueryInterface / AddRef / Release are the forwarding overrides above. No facet slot
        // tests its `this`; the inner-core tests live in the helpers they call.
        // Slot 3, LAB_06f34180 (position) / LAB_06f354a0 (orientation).
        Genresult DACOM_API GetTransformAt(float t, Transform* outXform) override
        {
            return EvaluateTransform(&t, &outXform->rotation.e[0][0]);
        }

        // Slot 4, LAB_06f343f0: checks the inner core, not the public facade.
        Genresult DACOM_API GetPositionAt(float t, Vector* outVec3) override
        {
            if (!HasInnerSpline())
                return (Genresult)(-1);
            EvaluatePosition(&t, &outVec3->x);
            return GR_OK;
        }

        // Slot 5: LAB_06f34420 (position) / LAB_06f35530 (orientation, which forces success
        // once its inner exists). EvaluateOrientation keeps both contracts.
        Genresult DACOM_API GetOrientationAt(float t, Quaternion* out) override
        {
            return EvaluateOrientation(&t, &out->w);
        }

        // Slot 6, LAB_06f34640.
        Genresult DACOM_API GetTangentAt(float t, Vector* outVec3) override
        {
            return EvaluateLookAt(&t, &outVec3->x);
        }

        // Slot 7, LAB_06f34670: the inner core at object+0xc, null -> -1; see PathLength.
        Genresult DACOM_API GetPathLength(float* outLength) override
        {
            return PathLength(outLength);
        }

        // IPersistString facet (+8; tables .rdata:06f5ab50 position / 06f5ac50 orientation).
        // QI / AddRef / Release thunk to the object's own slots (LAB_06f37ac0..06f37ae0).
        // Slot 3, FUN_06f34cc0 (position).
        Genresult DACOM_API Load(const char* text) override { return LoadPersist(text); }
        // Slot 4, FUN_06f34bc0 (position) / FUN_06f35580 (orientation).
        Genresult DACOM_API Save(char* buffer, unsigned long size) override
        {
            return SavePersist(buffer, size);
        }
        // Slot 5, LAB_06f34ca0 (position, no test) / LAB_06f356c0 (orientation).
        unsigned long DACOM_API EstimateSize() override { return PersistEstimateSize(); }

    private:
        // The real core owns Points, Quats, Times and individual sample rows.
        // Both normal destruction and constructor unwind release rows first,
        // then Times, Quats and Points. No contiguous replacement row block.
        void FreePath()
        {
            if (m_CoreStorage != nullptr)
            {
                SplineCoreStorage& storage = *m_CoreStorage;
                // Each row is destroyed in forward order before its container.
                for (std::size_t index = 0; index < storage.sampleRows.size(); ++index)
                    std::vector<float>().swap(storage.sampleRows[index]);
                std::vector<std::vector<float>>().swap(storage.sampleRows);
                std::vector<float>().swap(storage.times);
                std::vector<Quaternion>().swap(storage.quats);
                std::vector<Vector>().swap(storage.points);
                m_CoreStorage.reset();
            }
            m_Points = nullptr;
            m_Times = nullptr;
            m_Quats = nullptr;
            m_LiveCount = 0;
            m_PointCount = 0;
            m_LastLive = 0;
            m_SampleTableRows = 0;
            m_TotalLength = 0.0f;
            m_InnerAllocated = false;
            m_OrientationReady = false;
        }

        void AllocStorage()
        {
            SplineCoreStorage& storage = *m_CoreStorage;
            const unsigned int size = (unsigned int)m_PointCount;
            storage.points.resize(size);
            m_Points = storage.points.data();
            storage.times.resize(size);
            m_Times = storage.times.data();
            storage.sampleRows.resize(size);
            m_SampleTableRows = m_LastLive;
            storage.quats.resize(size);
            m_Quats = storage.quats.data();
        }

        void FillIdentityQuats()
        {
            // 22ca0 snapshots LastLive once and invokes the ordinary setter.
            const unsigned int last = (unsigned int)m_LastLive;
            if (last == 0)
                return;
            m_OrientationReady = true;
            const unsigned int identityWords[4] = {0x3f800000u, 0u, 0u, 0u};
            Quaternion identity;
            std::memcpy(&identity, identityWords, sizeof(identity));
            for (unsigned int index = 0; index < last; ++index)
                SetOrientationInternal(index, &identity.w);
        }

        // Copy each component before reading the next (22a20 uses MOV pairs), so a
        // partly overlapping source and destination behave as in retail.
        static void CopyQuaternionWords(Quaternion* destination, const float* source)
        {
            destination->w = *source;
            destination->x = source[1];
            destination->y = source[2];
            destination->z = source[3];
        }

        // FUN_06f22a20: indexed orientation write followed by endpoint ghosts.
        Genresult SetOrientationInternal(unsigned int index, const float* orientation)
        {
            if (!m_OrientationReady)
                return (Genresult)(-8);
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-1);

            unsigned int storageIndex = index + 1;
            if (m_Closed)
            {
                if (storageIndex == (unsigned int)m_LastLive)
                    storageIndex = (unsigned int)m_FirstLive;
                CopyQuaternionWords(m_Quats + storageIndex, orientation);
                CopyQuaternionWords(m_Quats + m_LastLive, &m_Quats[m_FirstLive].w);
                CopyQuaternionWords(m_Quats + m_LastLive + 1, &m_Quats[m_FirstLive + 1].w);
                CopyQuaternionWords(m_Quats, &m_Quats[m_LastLive - 1].w);
            }
            else
            {
                CopyQuaternionWords(m_Quats + storageIndex, orientation);
                CopyQuaternionWords(m_Quats, &m_Quats[1].w);
                CopyQuaternionWords(m_Quats + m_LastLive + 1, &m_Quats[m_LastLive].w);
            }
            return GR_OK;
        }

        // 21f45/21f5b call 23570.
        static void SubtractGhostVector(Vector& outputVector, const Vector& a, const Vector& b)
        {
            outputVector.x = a.x - b.x;
            outputVector.y = a.y - b.y;
            outputVector.z = a.z - b.z;
        }

        // OPEN construction uses CR at 0.1/0.9, with different endpoint staging.
        void ApplyCtorGhosts()
        {
            m_LastLive = m_LiveCount;
            CatmullRomVec3(m_Points[1], m_Points[1], m_Points[2], m_Points[2], 0.1f, m_Points[0]);
            Vector difference;
            SubtractGhostVector(difference, m_Points[0], m_Points[1]);
            Vector startGhost;
            SubtractGhostVector(startGhost, m_Points[1], difference);
            m_Points[0] = startGhost;

            const int endGhost = m_LiveCount + 1;
            CatmullRomVec3(m_Points[m_LiveCount - 1], m_Points[m_LiveCount - 1], m_Points[m_LiveCount],
                           m_Points[m_LiveCount], 0.9f, m_Points[endGhost]);
            const Vector* lastPoint = &m_Points[m_LiveCount];
            Vector* ghostPoint = &m_Points[endGhost];
            // X and Y add the unrounded differences, Z the difference rounded to float.
            const float differenceZ = lastPoint->z - ghostPoint->z;
            const float x = lastPoint->x - ghostPoint->x + lastPoint->x;
            const float y = lastPoint->y - ghostPoint->y + lastPoint->y;
            const float z = differenceZ + lastPoint->z;
            *ghostPoint = {x, y, z};
        }

        // FUN_06f22500 after IPersistString Load: OPEN duplicates ends; CLOSED wrap-around.
        void ApplyPersistGhosts()
        {
            // A zero-point constructor produces no point storage. Ghost
            // copies apply to the successfully constructed nonempty core.
            if (m_LiveCount <= 0)
                return;
            if (m_Closed)
            {
                m_LastLive = (int)((unsigned int)m_PointCount - 2);
                m_Points[m_LastLive] = m_Points[m_FirstLive];
                m_Points[m_LastLive + 1] = m_Points[m_FirstLive + 1];
                m_Points[0] = m_Points[m_LastLive - 1];
                return;
            }

            m_LastLive = (int)((unsigned int)m_PointCount - 3);
            m_Points[0] = m_Points[m_FirstLive];
            m_Points[m_LastLive + 1] = m_Points[m_LastLive];
        }

        float* SegmentTable(int seg)
        {
            return m_CoreStorage->sampleRows[seg].data();
        }

        const float* SegmentTable(int seg) const
        {
            return m_CoreStorage->sampleRows[seg].data();
        }

        // FUN_06f22630 + FUN_06f22030 + FUN_06f222d0 + FUN_06f22600.
        bool RebuildSampleTables()
        {
            // Per-row owners retain capacity across rebuilds. Each segment
            // below constructs a distinct temporary table, then assigns it.
            m_SampleTableRows = m_LastLive;
            m_TotalLength = 0.0f;

            unsigned int rowIndex = 1;
            for (unsigned int segment = (unsigned int)m_FirstLive;
                 segment < (unsigned int)m_LastLive; ++segment, ++rowIndex)
            {
                Vector p0;
                Vector p1;
                Vector p2;
                Vector p3;
                NeighborPoints((int)segment, p0, p1, p2, p3);

                float segmentLength = 0.0f;
                float incomingTotal;
                incomingTotal = m_TotalLength;
                {
                    std::vector<float> segmentSamples(SAMPLES_PER_SEGMENT, 0.0f);
                    float* table = segmentSamples.data();
                    Vector prev;
                    CatmullRomVec3(p0, p1, p2, p3, 0.0f, prev);
                    table[0] = incomingTotal;
                    for (int sample = 1; sample <= CR_SAMPLES; ++sample)
                    {
                        Vector cur;
                        CatmullRomVec3(p0, p1, p2, p3, (float)sample * CR_STEP, cur);
                        AccumulateSegmentSampleRetail(prev, cur, incomingTotal, segmentLength, table[sample]);
                    }
                    m_CoreStorage->sampleRows[rowIndex] = segmentSamples;
                }
                // FUN_06f22630 publishes Total before the waiting Time store.
                m_TotalLength += segmentLength;
                m_Times[segment + 1] = ReadPublishedTotal(m_TotalLength);
            }
            for (unsigned int index = 1; index < rowIndex; ++index)
            {
                float* table = SegmentTable((int)index);
                NormalizeSegmentSamplesRetail(table, m_TotalLength);
            }
            // 22726/2272c/22735 run after every row normalizer.
            m_Times[1] = 0.0f;
            m_Times[0] = 0.0f;
            m_Times[(unsigned int)m_LastLive + 1] = 0.0f;
            // 22600 is the caller's separate time normalization stage.
            for (unsigned int index = 0; index < (unsigned int)m_PointCount; ++index)
                m_Times[index] /= m_TotalLength;
            return true;
        }

        void NeighborPoints(int seg, Vector& p0, Vector& p1, Vector& p2, Vector& p3) const
        {
            p0 = m_Points[seg - 1];
            p1 = m_Points[seg];
            p2 = m_Points[seg + 1];
            p3 = m_Points[seg + 2];
        }

        void NeighborQuats(int seg, Quaternion& q0, Quaternion& q1, Quaternion& q2, Quaternion& q3) const
        {
            CopyQuaternionWords(&q0, &m_Quats[seg - 1].w);
            CopyQuaternionWords(&q1, &m_Quats[seg].w);
            CopyQuaternionWords(&q2, &m_Quats[seg + 1].w);
            CopyQuaternionWords(&q3, &m_Quats[seg + 2].w);
        }

        bool FindPathSegment(const float* t, int& seg) const;
        bool FindSample(int seg, const float* t, int& sampleIndex, float& fraction) const;

        bool EvalTwoSample(const float* t, float* out, bool tangent) const
        {
            if (m_LiveCount <= 0)
                return false;
            if (!tangent)
            {
                // 22dc0 selects endpoints only by T, regardless of point count.
                // OPEN-one interior reaches the named missing-row residual below.
                if (*t <= 0.0f)
                {
                    *out = m_Points[m_FirstLive].x;
                    out[1] = m_Points[m_FirstLive].y;
                    out[2] = m_Points[m_FirstLive].z;
                    return true;
                }
                if (*t >= 1.0f)
                {
                    *out = m_Points[m_LastLive].x;
                    out[1] = m_Points[m_LastLive].y;
                    out[2] = m_Points[m_LastLive].z;
                    return true;
                }
            }
            else if (m_LastLive <= m_FirstLive)
            {
                // An OPEN one-point core has no segment. CLOSED one-point
                // persistence owns [1,2): four initialized duplicate points
                // and a real 17-sample row (zero length normalizes to NaNs).
                return false;
            }

            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Vector p0;
            Vector p1;
            Vector p2;
            Vector p3;
            NeighborPoints(seg, p0, p1, p2, p3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Vector a;
            Vector b;
            if (tangent)
            {
                CatmullRomTangent(p0, p1, p2, p3, u0, a);
                CatmullRomTangent(p0, p1, p2, p3, u1, b);
            }
            else
            {
                CatmullRomVec3(p0, p1, p2, p3, u0, a);
                CatmullRomVec3(p0, p1, p2, p3, u1, b);
            }
            ThornSplineMath::Lerp3D(&a.x, &b.x, fraction, out);
            return true;
        }

        bool EvalPosition(const float* t, float* out) const { return EvalTwoSample(t, out, false); }

        bool EvalTangent(const float* t, float* out) const { return EvalTwoSample(t, out, true); }

        bool EvalOrientation(const float* t, float* out) const
        {
            // 22ec0 and 233b6 test only the actual inner ready byte.
            // FreePath/failed allocation clear it; Count0 identity setup leaves
            // it clear, so no invented count guard precedes the retail exit.
            if (!m_OrientationReady)
                return false;
            // 22ec0 selects endpoints only by T after the ready-byte gate.
            // OPEN-one interior reaches the named missing-row residual below.
            if (*t <= 0.0f)
            {
                *out = m_Quats[m_FirstLive].w;
                out[1] = m_Quats[m_FirstLive].x;
                out[2] = m_Quats[m_FirstLive].y;
                out[3] = m_Quats[m_FirstLive].z;
                return true;
            }
            if (*t >= 1.0f)
            {
                *out = m_Quats[m_LastLive].w;
                out[1] = m_Quats[m_LastLive].x;
                out[2] = m_Quats[m_LastLive].y;
                out[3] = m_Quats[m_LastLive].z;
                return true;
            }
            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Quaternion q0;
            Quaternion q1;
            Quaternion q2;
            Quaternion q3;
            NeighborQuats(seg, q0, q1, q2, q3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Quaternion sampleA;
            Quaternion sampleB;
            // Retail tests neither FUN_06f21770 result nor the final slerp's.
            EvalCrOrientation(q0, q1, q2, q3, u0, sampleA);
            EvalCrOrientation(q0, q1, q2, q3, u1, sampleB);
            Quaternion result;
            CoreQuatSlerp(result, sampleA, sampleB, &fraction);
            *out = result.w;
            out[1] = result.x;
            out[2] = result.y;
            out[3] = result.z;
            return true;
        }

        // Retail +0x70 controlling unknown and +0x74 embedded inner unknown (vtable
        // PTR_LAB_06f5abc8), which holds the reference count.
        IDAComponent* m_Outer;
        CThornInnerUnknown m_Inner;
        Vector* m_Points;
        float* m_Times;
        std::unique_ptr<SplineCoreStorage> m_CoreStorage;
        Quaternion* m_Quats;
        int m_LiveCount;
        int m_PointCount;
        int m_FirstLive;
        int m_LastLive;
        int m_SampleTableRows;
        float m_TotalLength;      // inner core +0x4
        bool m_Orientation;
        bool m_OrientationReady; // Retail inner +5d, distinct from requested class.
        unsigned char m_Closed;
        bool m_InnerAllocated;   // outer +0xc != NULL
    };

#pragma float_control(except, on, push)
    // 23071 rounds Ratio; 23076 discards the consumed boundary before Index.
    __declspec(noinline) float CalculateSampleRatio(const float* t,
        const float* interval, float& ratio)
    {
        ratio = (*t - interval[0]) / (interval[1] - interval[0]);
        return interval[0];
    }

    __declspec(noinline) float ReadPublishedRatio(const float& ratio)
    {
        return ratio;
    }

    // LAB_06f22dc0 / LAB_06f22ec0 walk of +0x38; EBX is inner FUN_06f230b0 param_1.
    inline bool CSplinePath::FindPathSegment(const float* t, int& seg) const
    {
        unsigned int tableIndex = (unsigned int)m_FirstLive;
        unsigned int segment = 0;
        const unsigned int last = (unsigned int)m_LastLive;
        while (tableIndex < last)
        {
            // Stops only on ordered Times[Index] > T; equal, less and unordered advance.
            if (m_Times[tableIndex] > *t)
                break;
            ++segment;
            ++tableIndex;
        }
        seg = (int)segment;
        // Retail dispatches even for absent row/point -1. Keep failure for
        // that undefined storage, never clamp to another row.
        return segment >= (unsigned int)m_FirstLive && segment < last;
    }

    // FUN_06f22f80: locate sample i and lerp fraction inside the 17-entry table.
    inline bool CSplinePath::FindSample(int seg, const float* t,
        int& sampleIndex, float& fraction) const
    {
        if (m_CoreStorage == nullptr || seg < 0 || seg >= m_SampleTableRows)
            return false;
        std::vector<float> sampleCopy(m_CoreStorage->sampleRows[seg]);
        const float* table = sampleCopy.data();
        // An exact table hit selects the preceding interval.
        int index = (int)sampleCopy.size() / 2;
        int step = index;
        do
        {
            const int previousIndex = index;
            step /= 2;
            if (*t < table[previousIndex])
                step = -step;
            index = previousIndex + step;
            const int difference = previousIndex - index;
            step = (difference < 0) ? -difference : difference;
            if (index == previousIndex)
                break;
        } while (true);

        // Equal, greater and unordered select the preceding interval.
        if (!(*t > table[index]))
            --index;
        // Retail divides unconditionally and stores float before Index.
        const float* interval = table + index;
        float ratio;
        (void)CalculateSampleRatio(t, interval, ratio);
        sampleIndex = index;
        // Retail frees the copied row before returning the rounded ratio.
        std::vector<float>().swap(sampleCopy);
        fraction = ReadPublishedRatio(ratio);
        return true;
    }
#pragma float_control(pop)

    IDAComponent* CreateSplineObject(bool orientation, IDAComponent* outer,
                                     IDAComponent** outInnerUnknown)
    {
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = nullptr;

        // LAB_06f37400 constructs both variants without acquiring math.
        CSplinePath* object = new (std::nothrow) CSplinePath(orientation);
        if (object == nullptr)
            return nullptr;
        IDAComponent* inner = object->Aggregate(outer);
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = inner;
        return static_cast<ICRSpline*>(object);
    }
}

IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown)
{
    (void)factoryName;
    return CreateSplineObject(orientation, outer, outInnerUnknown);
}
