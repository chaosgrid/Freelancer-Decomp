// Private vector arithmetic of the Thorn splines.
//
// Used by SplinePath.cpp and ParamCurve.cpp: scale, add, subtract and negate on 3-vectors (the
// "Stored" variants are the ones retail inlines, the others its helper functions), the
// Catmull-Rom position and tangent evaluators and the vector lerp. Where retail keeps a value in
// an x87 register across several operations, the C++ keeps it inside one expression; every
// assignment to a float rounds as retail's float stores do.
//
// Retail: Thorn.dll, the vector helpers of the spline code.

#pragma once

// Private Thorn arithmetic. FUN_06f21000 and its vector helpers.
namespace ThornSplineMath
{
    inline void Scale(float* Dst, const float* Src, float Factor)
    {
        Dst[0] = Factor * Src[0];
        Dst[1] = Factor * Src[1];
        Dst[2] = Factor * Src[2];
    }

    inline void Add(float* Dst, const float* A, const float* B)
    {
        Dst[0] = A[0] + B[0];
        Dst[1] = A[1] + B[1];
        Dst[2] = A[2] + B[2];
    }

    inline void SubtractVector(float* Dst, const float* A, const float* B)
    {
        Dst[0] = A[0] - B[0];
        Dst[1] = A[1] - B[1];
        Dst[2] = A[2] - B[2];
    }

    inline void DoubleStored(float* Dst, const float* Src)
    {
        Dst[2] = Src[2] + Src[2];
        Dst[1] = Src[1] + Src[1];
        Dst[0] = Src[0] + Src[0];
    }

    // Inlined operations in FUN_06f21000 evaluate/store Z, Y, X in that order.
    inline void Subtract(float* Dst, const float* A, const float* B)
    {
        Dst[2] = A[2] - B[2];
        Dst[1] = A[1] - B[1];
        Dst[0] = A[0] - B[0];
    }

    inline void AddStored(float* Dst, const float* A, const float* B)
    {
        Dst[2] = A[2] + B[2];
        Dst[1] = A[1] + B[1];
        Dst[0] = A[0] + B[0];
    }

    inline void Negate(float* Dst, const float* Src)
    {
        Dst[0] = -Src[0];
        Dst[1] = -Src[1];
        Dst[2] = -Src[2];
    }

    inline void ScaleStored(float* Dst, const float* Src, float Factor)
    {
        Dst[2] = Src[2] * Factor;
        Dst[1] = Src[1] * Factor;
        Dst[0] = Src[0] * Factor;
    }

    inline void NegateStored(float* Dst, const float* Src)
    {
        Dst[2] = -Src[2];
        Dst[1] = -Src[1];
        Dst[0] = -Src[0];
    }

    inline void CatmullRom3D(const float* P0, const float* P1, const float* P2,
                             const float* P3, float U, float* ResultVector)
    {
        // U * U * U multiplies the unrounded square by U; only the stored U2 is rounded.
        const float U2 = U * U;
        const float U3 = U * U * U;
        float TwiceP1[3], MinusP0[3], Delta[3], Linear[3];
        float FourP2[3], FiveP1[3], TwiceP0[3], Quadratic[3];
        float ThreeP2[3], ThreeP1[3], Cubic[3], Sum[3];
        // Steps in retail order (06f21039..06f21352); helper calls are FUN_06f235a0 (scale),
        // FUN_06f23090 (negate), FUN_06f23540 (add), FUN_06f23570 (subtract), the rest inline.
        Scale(TwiceP1, P1, 2.0f);
        Negate(MinusP0, P0);
        Add(Delta, MinusP0, P2);
        Scale(Linear, Delta, U);
        Scale(FourP2, P2, 4.0f);
        Scale(FiveP1, P1, 5.0f);
        DoubleStored(TwiceP0, P0);
        SubtractVector(Quadratic, TwiceP0, FiveP1);
        Add(Quadratic, Quadratic, FourP2);
        Subtract(Quadratic, Quadratic, P3);
        ScaleStored(Quadratic, Quadratic, U2);
        ScaleStored(ThreeP2, P2, 3.0f);
        ScaleStored(ThreeP1, P1, 3.0f);
        NegateStored(MinusP0, P0);
        AddStored(Cubic, ThreeP1, MinusP0);
        Subtract(Cubic, Cubic, ThreeP2);
        AddStored(Cubic, Cubic, P3);
        ScaleStored(Cubic, Cubic, U3);
        AddStored(Sum, Quadratic, Cubic);
        AddStored(Sum, Linear, Sum);
        const float Half = 0.5f;
        // X and Y halve the unrounded sums; Z halves the sum rounded to float.
        const float RoundedZ = TwiceP1[2] + Sum[2];
        ResultVector[0] = (TwiceP1[0] + Sum[0]) * Half;
        ResultVector[1] = (TwiceP1[1] + Sum[1]) * Half;
        ResultVector[2] = RoundedZ * Half;
    }

    // Six retail sites zero-extend the sample index to a qword before the multiply, then
    // store the float product.
    inline float SampleParameter(int Index, float Step)
    {
        const long long UnsignedIndex = static_cast<unsigned int>(Index);
        return static_cast<float>(static_cast<double>(UnsignedIndex) * Step);
    }

    // The identical interpolation tails of FUN_06f230b0 and FUN_06f23230. X rounds its product,
    // Z its difference, Y neither.
    inline void Lerp3D(const float* A, const float* B, float Fraction, float* ResultVector)
    {
        const float XProduct = (B[0] - A[0]) * Fraction;
        const float ZDifference = B[2] - A[2];
        ResultVector[0] = A[0] + XProduct;
        ResultVector[1] = A[1] + (B[1] - A[1]) * Fraction;
        ResultVector[2] = A[2] + ZDifference * Fraction;
    }

    inline void CatmullRomTangent3D(const float* P0, const float* P1, const float* P2,
                                    const float* P3, float U, float* ResultVector)
    {
        float MinusP0[3], Delta[3], FourP2[3], FiveP1[3], TwiceP0[3];
        float Quadratic[3], ThreeP2[3], ThreeP1[3], Cubic[3], Sum[3];
        // Steps in FUN_06f213d0's order (06f213eb..06f216d8).
        Negate(MinusP0, P0);
        Add(Delta, MinusP0, P2);
        Scale(FourP2, P2, 4.0f);
        Scale(FiveP1, P1, 5.0f);
        DoubleStored(TwiceP0, P0);
        SubtractVector(Quadratic, TwiceP0, FiveP1);
        Add(Quadratic, Quadratic, FourP2);
        Subtract(Quadratic, Quadratic, P3);
        // 2U is not rounded before the three products.
        Quadratic[2] = Quadratic[2] * (U + U);
        Quadratic[1] = Quadratic[1] * (U + U);
        Quadratic[0] = Quadratic[0] * (U + U);
        ScaleStored(ThreeP2, P2, 3.0f);
        ScaleStored(ThreeP1, P1, 3.0f);
        NegateStored(MinusP0, P0);
        AddStored(Cubic, ThreeP1, MinusP0);
        Subtract(Cubic, Cubic, ThreeP2);
        AddStored(Cubic, Cubic, P3);
        const float Three = 3.0f;
        // U^2 and 3U^2 are not rounded before the multiplications.
        Cubic[2] = Cubic[2] * (U * U * Three);
        Cubic[1] = Cubic[1] * (U * U * Three);
        Cubic[0] = Cubic[0] * (U * U * Three);
        AddStored(Sum, Quadratic, Cubic);
        AddStored(Sum, Delta, Sum);
        const float Half = 0.5f;
        const float One = 1.0f;
        ResultVector[0] = Sum[0] * Half;
        ResultVector[1] = Sum[1] * Half;
        ResultVector[2] = Sum[2] * Half;
        // The squared length, its square root and the reciprocal stay in x87 registers across
        // the three products.
        __asm
        {
            mov eax, ResultVector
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
            fdivr One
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
