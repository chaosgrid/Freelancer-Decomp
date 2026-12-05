// Private vector arithmetic of the Thorn splines.
//
// Used by SplinePath.cpp, SplineQuaternion.cpp and ParamCurve.cpp: scale, add, subtract and
// negate on 3-vectors (the "Stored" variants are the ones retail inlines, the others its helper
// functions), the Catmull-Rom position and tangent evaluators and the vector lerp. Where retail keeps a value in
// an x87 register across several operations, the C++ keeps it inside one expression; every
// assignment to a float rounds as retail's float stores do.
//
// Retail: Thorn.dll, the vector helpers of the spline code.

#pragma once

// Private Thorn arithmetic. FUN_06f21000 and its vector helpers.
namespace ThornSplineMath
{
    inline void Scale(float* dst, const float* src, float factor)
    {
        dst[0] = factor * src[0];
        dst[1] = factor * src[1];
        dst[2] = factor * src[2];
    }

    inline void Add(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] + b[0];
        dst[1] = a[1] + b[1];
        dst[2] = a[2] + b[2];
    }

    inline void SubtractVector(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] - b[0];
        dst[1] = a[1] - b[1];
        dst[2] = a[2] - b[2];
    }

    inline void DoubleStored(float* dst, const float* src)
    {
        dst[2] = src[2] + src[2];
        dst[1] = src[1] + src[1];
        dst[0] = src[0] + src[0];
    }

    // Inlined operations in FUN_06f21000 evaluate/store Z, Y, X in that order.
    inline void Subtract(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] - b[2];
        dst[1] = a[1] - b[1];
        dst[0] = a[0] - b[0];
    }

    inline void AddStored(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] + b[2];
        dst[1] = a[1] + b[1];
        dst[0] = a[0] + b[0];
    }

    inline void Negate(float* dst, const float* src)
    {
        dst[0] = -src[0];
        dst[1] = -src[1];
        dst[2] = -src[2];
    }

    inline void ScaleStored(float* dst, const float* src, float factor)
    {
        dst[2] = src[2] * factor;
        dst[1] = src[1] * factor;
        dst[0] = src[0] * factor;
    }

    inline void NegateStored(float* dst, const float* src)
    {
        dst[2] = -src[2];
        dst[1] = -src[1];
        dst[0] = -src[0];
    }

    inline void CatmullRom3D(const float* p0, const float* p1, const float* p2,
                             const float* p3, float u, float* resultVector)
    {
        // U * U * U multiplies the unrounded square by U; only the stored U2 is rounded.
        const float u2 = u * u;
        const float u3 = u * u * u;
        float twiceP1[3], minusP0[3], delta[3], linear[3];
        float fourP2[3], fiveP1[3], twiceP0[3], quadratic[3];
        float threeP2[3], threeP1[3], cubic[3], sum[3];
        // Steps in retail order (06f21039..06f21352); helper calls are FUN_06f235a0 (scale),
        // FUN_06f23090 (negate), FUN_06f23540 (add), FUN_06f23570 (subtract), the rest inline.
        Scale(twiceP1, p1, 2.0f);
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(linear, delta, u);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        ScaleStored(quadratic, quadratic, u2);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        ScaleStored(cubic, cubic, u3);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, linear, sum);
        const float half = 0.5f;
        // X and Y halve the unrounded sums; Z halves the sum rounded to float.
        const float roundedZ = twiceP1[2] + sum[2];
        resultVector[0] = (twiceP1[0] + sum[0]) * half;
        resultVector[1] = (twiceP1[1] + sum[1]) * half;
        resultVector[2] = roundedZ * half;
    }

    // Six retail sites zero-extend the sample index to a qword before the multiply, then
    // store the float product.
    inline float SampleParameter(int index, float step)
    {
        const long long unsignedIndex = (unsigned int)index;
        return (float)((double)unsignedIndex * step);
    }

    // The identical interpolation tails of FUN_06f230b0 and FUN_06f23230. X rounds its product,
    // Z its difference, Y neither.
    inline void Lerp3D(const float* a, const float* b, float fraction, float* resultVector)
    {
        const float xProduct = (b[0] - a[0]) * fraction;
        const float zDifference = b[2] - a[2];
        resultVector[0] = a[0] + xProduct;
        resultVector[1] = a[1] + (b[1] - a[1]) * fraction;
        resultVector[2] = a[2] + zDifference * fraction;
    }

    inline void CatmullRomTangent3D(const float* p0, const float* p1, const float* p2,
                                    const float* p3, float u, float* resultVector)
    {
        float minusP0[3], delta[3], fourP2[3], fiveP1[3], twiceP0[3];
        float quadratic[3], threeP2[3], threeP1[3], cubic[3], sum[3];
        // Steps in FUN_06f213d0's order (06f213eb..06f216d8).
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        // 2U is not rounded before the three products.
        quadratic[2] = quadratic[2] * (u + u);
        quadratic[1] = quadratic[1] * (u + u);
        quadratic[0] = quadratic[0] * (u + u);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        const float three = 3.0f;
        // U^2 and 3U^2 are not rounded before the multiplications.
        cubic[2] = cubic[2] * (u * u * three);
        cubic[1] = cubic[1] * (u * u * three);
        cubic[0] = cubic[0] * (u * u * three);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, delta, sum);
        const float half = 0.5f;
        const float one = 1.0f;
        resultVector[0] = sum[0] * half;
        resultVector[1] = sum[1] * half;
        resultVector[2] = sum[2] * half;
        // The squared length, its square root and the reciprocal stay in x87 registers across
        // the three products.
        __asm
        {
            mov eax, resultVector
            // Extended (X^2+Y^2)+Z^2 and extended sqrt.
            fld dword ptr [eax + 8]
            fld dword ptr [eax + 4]
            fld dword ptr [eax]
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            // Retail unconditionally divides, including a zero norm.
            fdivr one
            fld st(0)
            fmul dword ptr [eax]
            fstp dword ptr [eax]
            fld st(0)
            fmul dword ptr [eax + 4]
            fstp dword ptr [eax + 4]
            fmul dword ptr [eax + 8]
            fstp dword ptr [eax + 8]
        }
    }
}
