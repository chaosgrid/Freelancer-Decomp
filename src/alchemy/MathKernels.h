// Declarations of the private x87 numeric kernels (sine, cosine, square root, integer
// conversion) that the particle code calls.
//
// Retail: alchemy.dll.

#pragma once

#include <cstdint>

namespace AlchemyImpl
{
    double ComputeAlchemyFpuSine(const double& angle);
    double ComputeAlchemyFpuCosine(const double& angle);
    double ComputeAlchemyFpuCosineAndClear(const double& angle, float& zeroOut);
    double ComputeAlchemyFpuSquareRoot(const double& value);
    double ComputeAlchemyFpuWideInteger(const std::int64_t& value);
    void StoreAlchemyFpuFloat(float& out, const double& value);
    std::int64_t ConvertAlchemyFpuInteger(const double& value);
}
