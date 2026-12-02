// sin, cos, tan, atan and atan2 on the x87 unit, bit-exact with the instructions VC6 inlines in
// retail.
//
// Retail Common.dll never imports the CRT trigonometry: every call is one FSIN, FCOS, FPTAN or
// FPATAN with no range reduction and no SSE2 path. The UCRT versions differ in their last bits, so
// these helpers execute the instruction itself and round the result once, to the width retail
// stores it at.
//
// Port-only: stands in for instructions that retail inlines at each call site.

#pragma once

// Retail trigonometry: the x87 instructions VC6 inlines for sin / cos / tan / atan / atan2.
//
// Retail Common.dll never imports _CIsin/_CIcos/_CItan/_CIatan/_CIatan2: every sin, cos, tan,
// atan and atan2 is inlined as one FSIN / FCOS / FPTAN / FPATAN instruction on the x87 stack,
// with no range reduction and no SSE2 path (e.g. .text:06350b32, 062883c0, 06358c1c). The UCRT
// sin/cos/tan/atan/atan2 the port would otherwise call dispatch to an SSE2 implementation
// whenever MXCSR and the x87 exception masks are at their defaults, so their last bits differ
// from the x87 instruction. These helpers execute the instruction itself.
//
// Rounding: FSIN, FCOS, FPTAN and FPATAN ignore the x87 precision control and return a 64-bit
// significand. The result is rounded exactly once, to the width retail stores it at:
//   - the plain names return double (FSTP qword): retail keeps the result on the x87 stack
//     (the port's convention for a value retail keeps on the stack is double);
//   - the ...F names return float (FSTP dword straight from the register): retail stores the
//     result to a float right after the instruction. Never write (float)X87Sin(A) for such a
//     site: that rounds 80 -> 53 -> 24 bits where retail rounds 80 -> 24 once.
// The argument is passed as double. Every retail argument found so far is a float load or an x87
// product / quotient. Where the precision control rounds such a value to 24 or 53 bits a double
// holds it exactly. Inside the physics step (IVP_Sim_Unit_Manager::simulate_variable_time_step
// runs with a 64-bit significand) retail keeps an intermediate value at 64 bits in the register,
// where the port holds it in a double (53 bits): an angle that comes out of a trig call inside
// the step can differ from retail's in the last bits.
//
// NOT here: asin / acos. Retail calls MSVCRT _CIasin / _CIacos (IAT thunks .text:06391fce /
// 06391fc2). On the target system the system msvcrt.dll's _CIasin / _CIacos and ucrtbase's
// asin / acos dispatch, with default MXCSR and masked x87 exceptions, to the same SSE2 code
// (instruction streams and constant tables compared byte for byte), so CRT asin / acos already
// match retail; see the tracker notes of 06350a60.
//
// Out-of-range operands (|x| >= 2^63) behave as the instruction does: FSIN / FCOS / FPTAN set
// C2 and leave the operand unchanged; retail has no fallback either.

#if !defined(_M_IX86)
#error "x87_trig.h: inline x87 assembly requires 32-bit x86"
#endif

// FLD; FSIN; FSTP qword.
inline double X87Sin(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fsin
        fstp qword ptr [result]
    }
    return result;
}

// FLD; FSIN; FSTP dword.
inline float X87SinF(double angle)
{
    float result;
    __asm
    {
        fld qword ptr [angle]
        fsin
        fstp dword ptr [result]
    }
    return result;
}

// FLD; FCOS; FSTP qword.
inline double X87Cos(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fcos
        fstp qword ptr [result]
    }
    return result;
}

// FLD; FCOS; FSTP dword.
inline float X87CosF(double angle)
{
    float result;
    __asm
    {
        fld qword ptr [angle]
        fcos
        fstp dword ptr [result]
    }
    return result;
}

// FLD; FPTAN; FSTP ST0 (drops the 1.0 FPTAN pushes); FSTP qword.
inline double X87Tan(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fptan
        fstp st(0)
        fstp qword ptr [result]
    }
    return result;
}

// atan(X) as VC6 inlines it: FLD X; FLD1; FPATAN (= atan(ST1 / ST0)); FSTP qword.
inline double X87Atan(double x)
{
    double result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fpatan
        fstp qword ptr [result]
    }
    return result;
}

// FLD X; FLD1; FPATAN; FSTP dword.
inline float X87AtanF(double x)
{
    float result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fpatan
        fstp dword ptr [result]
    }
    return result;
}

// atan2(Y, X) as VC6 inlines it: FLD Y; FLD X; FPATAN (= atan(ST1 / ST0), quadrant from both
// signs); FSTP dword.
inline float X87Atan2F(double y, double x)
{
    float result;
    __asm
    {
        fld qword ptr [y]
        fld qword ptr [x]
        fpatan
        fstp dword ptr [result]
    }
    return result;
}
