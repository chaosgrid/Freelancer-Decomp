// Declarations of the private x87 numeric kernels (sine, cosine, square root, integer
// conversion) that the particle code calls.
//
// Retail: alchemy.dll.

#pragma once

#include <cstdint>

namespace AlchemyImpl
{
    double ComputeAlchemyFpuSine(const double& Angle);
    double ComputeAlchemyFpuCosine(const double& Angle);
    double ComputeAlchemyFpuCosineAndClear(const double& Angle, float& ZeroOut);
    double ComputeAlchemyFpuSquareRoot(const double& Value);
    double ComputeAlchemyFpuWideInteger(const std::int64_t& Value);
    void StoreAlchemyFpuFloat(float& Out, const double& Value);
    std::int64_t ConvertAlchemyFpuInteger(const double& Value);
}
