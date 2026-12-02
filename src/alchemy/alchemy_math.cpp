// Private numeric kernels (sine, cosine, square root, integer conversion) compiled so that they
// run on the x87 stack with the caller's control word, as retail's code does.
//
// Retail: alchemy.dll.

#include "alchemy_math.h"

#include <cmath>
#include <float.h>

// These private numeric kernels use /O2 /Oi /fp:fast in every configuration.
// The actual MSVC output must inherit the caller's x87 control word: the three
// math instructions, FILD qword, and one FSTP dword to the final destination.
// The CRT math alternatives change precision or select SSE; unoptimized float
// assignments can reload an intermediate float and signal a denormal operand.
#pragma intrinsic(sin, cos, sqrt)

namespace AlchemyImpl
{
    __declspec(noinline) double ComputeAlchemyFpuSine(const double& angle)
    {
        return std::sin(angle);
    }

    __declspec(noinline) double ComputeAlchemyFpuCosine(const double& angle)
    {
        return std::cos(angle);
    }

    // 06243c80..06243c88: publish the raw zero after FCOS, before a waiting
    // store of its result can deliver a pending x87 exception.
    __declspec(noinline) double ComputeAlchemyFpuCosineAndClear(const double& angle, float& zeroOut)
    {
        const double result = std::cos(angle);
        volatile unsigned long* const zeroBits = reinterpret_cast<volatile unsigned long*>(&zeroOut);
        *zeroBits = 0;
        return result;
    }

    __declspec(noinline) double ComputeAlchemyFpuSquareRoot(const double& value)
    {
        return std::sqrt(value);
    }

    __declspec(noinline) double ComputeAlchemyFpuWideInteger(const std::int64_t& value)
    {
        return (double)value;
    }

    __declspec(noinline) void StoreAlchemyFpuFloat(float& out, const double& value)
    {
        out = value;
    }

    // Retail _ftol converts to int64 with x87 RC_CHOP and restores RC only after
    // successful conversion. A null SSE output leaves MXCSR untouched. Native
    // __ftol2 alone inherits the old RC on its unmasked exception path.
    __declspec(noinline) std::int64_t ConvertAlchemyFpuInteger(const double& value)
    {
        unsigned int savedControl;
        unsigned int currentControl;
        __control87_2(0, 0, &savedControl, nullptr);
        __control87_2(_RC_CHOP, _MCW_RC, &currentControl, nullptr);
        const std::int64_t converted = (std::int64_t)value;
        __control87_2(savedControl, _MCW_RC, &currentControl, nullptr);
        return converted;
    }
}
