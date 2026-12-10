// The quaternion and look-at helpers of the Thorn spline paths: the quaternion log, exp and
// squad control points behind EvalCrOrientation (the Catmull-Rom orientation evaluator), and
// BuildLookAtFromTangent (the look-at frame of a tangent). CSplinePath (SplinePath.cpp) calls
// the two; the quaternion core they use (AcquireSplineCoreMathEngine, CoreQuatSlerp,
// CoreQuatSlerpWithMath) is there.
// Declared in ThornInternal.h.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp.

#include "ThornInternal.h"
#include "Port/BitCast.h"
#include "SplineMath.h"

#include <cmath>
#include <cstring>

// Helpers local to this file.
namespace
{
    const float QUAT_SIN_EPS = 0.001f;

    // The math engine writes a separate result, so dst may alias a or b.
    // Retail: 0x06f249c0
    void CoreQuatMul(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        CI3DMathEngine* math = AcquireSplineCoreMathEngine();
        Quaternion inputA;
        Quaternion inputB;
        Quaternion product;
        // The math engine is acquired before the operands are read. MulQuat writes a separate
        // scratch result.
        inputA = a;
        inputB = b;
        math->MulQuat(product, inputA, inputB);
        dst = product;
    }

    // The inverse scale of EvalCrOrientation: unrounded ((X^2+Y^2)+Z^2)+W^2, reciprocal, one
    // float store.
    void QuatInverseScale(const Quaternion& q, float& scale)
    {
        const float one = 1.0f;
        scale = one / (q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    }

    // 2t(1-t) with the product unrounded before the doubling.
    float SquadBlend(const float* t)
    {
        const float one = 1.0f;
        const float blend = (one - *t) * *t * 2.0f;
        return blend;
    }

    // Normalizes a vector in place.
    void NormalizeLookAtVector(Vector& lookAt)
    {
        const float one = 1.0f;
        // Plain C++ changes the output bits at 24-bit precision with round-down and spills the
        // reciprocal to a 64-bit slot in Debug. Here it stays in a register through all three
        // float stores, as in both of the original's normalizations.
        __asm
        {
            mov edx, lookAt
            fld dword ptr [edx]Vector.z
            fmul dword ptr [edx]Vector.z
            fld dword ptr [edx]Vector.y
            fmul dword ptr [edx]Vector.y
            faddp st(1), st(0)
            fld dword ptr [edx]Vector.x
            fmul dword ptr [edx]Vector.x
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx]Vector.x
            fmul st(0), st(1)
            fstp dword ptr [edx]Vector.x
            fld dword ptr [edx]Vector.y
            fmul st(0), st(1)
            fstp dword ptr [edx]Vector.y
            fld dword ptr [edx]Vector.z
            fmul st(0), st(1)
            fstp dword ptr [edx]Vector.z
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
} // namespace

// Normalizes then negates the tangent, normalizes ExistingY x Forward, then negates
// normalize(RawFirstCross x ExistingX). The two input columns are read before the rotation is
// written.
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

    // Reads the old X column and uses the unnormalized first cross product kept in the other
    // local vector.
    Vector existingX;
    existingX = {*outXform, outXform[3], outXform[6]};
    Vector axisZ;
    CrossLookAtVector(axisZ, axisYRaw, existingX, true);
    const float one = 1.0f;
    // The Z product precedes the first store to the caller's output, its float store follows
    // it. Plain C++ in Release writes the output before its unmasked invalid exception; this
    // block keeps the original's order of arithmetic and stores.
    __asm
    {
        lea edx, axisZ
        fld dword ptr [edx]Vector.x
        fmul dword ptr [edx]Vector.x
        fld dword ptr [edx]Vector.y
        fmul dword ptr [edx]Vector.y
        faddp st(1), st(0)
        fld dword ptr [edx]Vector.z
        fmul dword ptr [edx]Vector.z
        faddp st(1), st(0)
        fsqrt
        fdivr one
        fld dword ptr [edx]Vector.x
        fmul st(0), st(1)
        fstp dword ptr [edx]Vector.x
        fld dword ptr [edx]Vector.y
        fmul st(0), st(1)
        fstp dword ptr [edx]Vector.y
        fld dword ptr [edx]Vector.z
        fmul st(0), st(1)
        mov ecx, outXform
        mov eax, forward.x
        mov dword ptr [ecx], eax
        fstp dword ptr [edx]Vector.z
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
        fld dword ptr [edx]Vector.z
        fchs
        fld dword ptr [edx]Vector.y
        fchs
        fld dword ptr [edx]Vector.x
        fchs
        fstp dword ptr [edx]Vector.x
        fstp dword ptr [edx]Vector.y
        fstp dword ptr [edx]Vector.z
        mov eax, dword ptr [edx]Vector.y
        mov dword ptr [ecx + 20], eax
        mov eax, dword ptr [edx]Vector.x
        mov dword ptr [ecx + 8], eax
        mov eax, dword ptr [edx]Vector.z
        mov dword ptr [ecx + 32], eax
    }
}

// Helpers local to this file.
namespace
{
    void QuatAdd(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        dst.w = a.w + b.w;
        dst.x = a.x + b.x;
        dst.y = a.y + b.y;
        dst.z = a.z + b.z;
    }

    // Called with dst == q (EvalCrOrientation); each component reads only its own input.
    void QuatScale(Quaternion& dst, const Quaternion& q, float s)
    {
        dst.w = s * q.w;
        dst.x = s * q.x;
        dst.y = s * q.y;
        dst.z = s * q.z;
    }

    // Conjugation: W copied as raw bits, as in the original, XYZ negated.
    // Retail: 0x06f24070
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

    // The original's standalone log keeps the ratio extended; the three inline log paths of
    // EvalCrOrientation store it as float before scaling.
#pragma intrinsic(acos)
    __declspec(noinline) bool IsQuatLogAccepted(const float& w)
    {
        // An inline test lets Release keep W in a register for acos and pop it on the
        // fallback; that pending pop precedes the original's raw W/XYZ stores.
        return std::fabs((double)w) < 1.0;
    }

    void QuatLog(Quaternion& dst, const Quaternion& q, bool roundScale)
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
        // Plain C++ spills Z before storing X and Y: with a denormal Z and unmasked denormal
        // exceptions, both builds trap before those stores. The original stores X and Y between
        // the Z product and its float store.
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
            // scale is stored before the retained sine is discarded.
            fstp scale
            fstp st(0)
            jmp LogArithmeticDone
        LogRetainedProducts:
            fxch st(1)
            fstp st(0)
            mov edx, q
            fld st(0)
            fmul dword ptr [edx]Quaternion.x
            fstp x
            fld st(0)
            fmul dword ptr [edx]Quaternion.y
            fstp y
            fmul dword ptr [edx]Quaternion.z
            mov ecx, dst
            mov eax, x
            mov dword ptr [ecx]Quaternion.x, eax
            mov eax, y
            mov dword ptr [ecx]Quaternion.y, eax
            fstp z
            mov dword ptr [ecx]Quaternion.w, 0
            mov eax, z
            mov dword ptr [ecx]Quaternion.z, eax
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
        QuatLog(dst, q, false);
    }

    // The first inline exp of EvalCrOrientation differs from the standalone exp: it keeps the
    // norm extended for the sine, but stores a float scale before the Scale.
    void QuatFirstControlExp(Quaternion& dst, const Quaternion& q)
    {
        const float epsilon = QUAT_SIN_EPS;
        float norm;
        float scale;
        bool scaleVector = false;
        // Plain C++ changes the sine and cosine results and drops the float scale store in
        // Release.
        __asm
        {
            mov edx, q
            fld dword ptr [edx]Quaternion.x
            fmul dword ptr [edx]Quaternion.x
            fld dword ptr [edx]Quaternion.y
            fmul dword ptr [edx]Quaternion.y
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
            fmul dword ptr [edx]Quaternion.z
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
        // The cosine follows the Scale and uses the float norm.
        __asm
        {
            fld norm
            fcos
            fstp result.w
        }
        dst = result;
    }

    // The standalone exp rounds the norm before the sine. The first inline exp of
    // EvalCrOrientation keeps it extended for the sine, but the division and the cosine use its
    // float copy in both paths.
    void QuatExp(Quaternion& dst, const Quaternion& q, bool keepNormForSin)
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
            fld dword ptr [edx]Quaternion.x
            fmul st(0), st(0)
            fld dword ptr [edx]Quaternion.y
            fmul st(0), st(0)
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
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
            fmul dword ptr [edx]Quaternion.x
            fstp dword ptr [ecx]Quaternion.x
            fld st(0)
            fmul dword ptr [edx]Quaternion.y
            fstp dword ptr [ecx]Quaternion.y
            fmul dword ptr [edx]Quaternion.z
            fstp dword ptr [ecx]Quaternion.z
            jmp ExpCos
        ExpPopSin:
            fstp st(0)
            // The standalone exp copies the vector part through the FPU; the first
            // inline exp of EvalCrOrientation copies the raw words, so a signalling NaN
            // keeps its bits there.
            cmp keepNormForSin, 0
            jne ExpCos
            lea ecx, result
            fld dword ptr [edx]Quaternion.z
            fld dword ptr [edx]Quaternion.y
            fld dword ptr [edx]Quaternion.x
            fld norm
            fcos
            fstp dword ptr [ecx]Quaternion.w
            fstp dword ptr [ecx]Quaternion.x
            fstp dword ptr [ecx]Quaternion.y
            fstp dword ptr [ecx]Quaternion.z
            jmp ExpDone
        ExpCos:
            lea ecx, result
            fld norm
            fcos
            fstp dword ptr [ecx]Quaternion.w
        ExpDone:
        }
        dst = result;
    }

    void QuatExp(Quaternion& dst, const Quaternion& q)
    {
        QuatExp(dst, q, false);
    }

    // As in the original, the MulQuat result is never tested before its log is taken.
    void QuatLogDiff(Quaternion& dst, const Quaternion& invCenter, const Quaternion& neighbor, bool roundScale)
    {
        Quaternion product;
        CoreQuatMul(product, invCenter, neighbor);
        if (roundScale)
            QuatLog(dst, product, true);
        else
            QuatLog(dst, product);
    }

#pragma float_control(except, on, push)
    __declspec(noinline) void AddFirstControlComponent(float* output, const float* prev, const float* next)
    {
        // Plain inline addition reverses the loads in Release: loading a denormal next first
        // raises the denormal flag even when a quiet NaN prev suppresses it.
        *output = *prev + *next;
    }
#pragma float_control(pop)

    // Inner squad control: q * exp(-1/4 (log(q^{-1} q_prev) + log(q^{-1} q_next))).
    // As in the original, none of the three math results is checked.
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
            // Four rounded sums in Z, Y, X, W order, as the original's inline code does.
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

    // squad(q1,a,b,q2,t) = slerp(slerp(q1,q2,t), slerp(a,b,t), 2t(1-t))
    // None of the three slerp results is tested; the output is always stored.
    // Retail: 0x06f248c0
    void QuatSquad(Quaternion& dst, const Quaternion& q1, const Quaternion& a, const Quaternion& b,
                   const Quaternion& q2, const float* t)
    {
        Quaternion slerpAb;
        Quaternion slerpQ;
        CoreQuatSlerp(slerpAb, a, b, t);
        CoreQuatSlerp(slerpQ, q1, q2, t);
        // The math cache is acquired BEFORE T is read for Blend.
        CI3DMathEngine* math = AcquireSplineCoreMathEngine();
        const float blend = SquadBlend(t);
        CoreQuatSlerpWithMath(math, dst, slerpQ, slerpAb, &blend);
    }
} // namespace

// Retail: 0x06f21770
bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                       const Quaternion& q3, float u, Quaternion& out)
{
    // Both center inverses precede the first callback-capable math call.
    float scaleA;
    QuatInverseScale(q1, scaleA);
    Quaternion inverseA;
    QuatConjugate(inverseA, q1);
    QuatScale(inverseA, inverseA, scaleA);
    float scaleB;
    QuatInverseScale(q2, scaleB);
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
