// WeightedVector<T>: Common.dll's vector of weighted choices with a weighted random Pick.
//
// On its own so that Universe.h can hold the zone population (IZone::Population) without
// including the goods headers; EquipDesc.h includes it too. The original instantiates and
// exports it only for T = unsigned int.
//
// Retail: Common.dll, template weighted_vector.

#pragma once

#include "Exports.h"

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// WeightedVector<T> -- the explicit instantiation below exports exactly the original's
// members: three constructors, the destructor, both operator= (returning `const&`),
// GetSumOfWeights and both Pick overloads.
template <typename T>
class WeightedVector  // retail: weighted_vector
{
public:
    // Empty vector.
    WeightedVector() {}

    // A buffer of exactly other's size, every pair copied.
    WeightedVector(WeightedVector const& other) : Items(other.Items) {}

    // reserve(ids.size()), then every id appended in order with weight 1.0.
    explicit WeightedVector(std::vector<T> const& ids)
    {
        Items.reserve(ids.size());
        for (unsigned index = 0; index < ids.size(); ++index)
            Items.push_back(std::pair<T, float>(ids[index], 1.0f));
    }

    ~WeightedVector() {}

    // Not std::vector's operator=: erase everything, reserve(other.size()), then append every
    // pair of other. As in the original, there is no self-assignment test, so `v = v` empties
    // v.
    WeightedVector const& operator=(WeightedVector const& other)
    {
        Items.clear();
        Items.reserve(other.Items.size());
        for (unsigned index = 0; index < other.Items.size(); ++index)
            Items.push_back(other.Items[index]);
        return *this;
    }

    // Erase everything, reserve(ids.size()), append every id with weight 1.0.
    WeightedVector const& operator=(std::vector<T> const& ids)
    {
        Items.clear();
        Items.reserve(ids.size());
        for (unsigned index = 0; index < ids.size(); ++index)
            Items.push_back(std::pair<T, float>(ids[index], 1.0f));
        return *this;
    }

    // The sum is never stored and is returned unrounded, hence double (no caller in any
    // module).
    double GetSumOfWeights() const
    {
        double sum = 0.0;
        for (unsigned index = 0; index < Items.size(); ++index)
            sum += Items[index].second;
        return sum;
    }

    // Weighted random choice (the non-const overload has the same body):
    //   - sum = 0.0 + every weight; empty or sum == 0.0 -> end();
    //   - target = rand() * 2^-15 * total;
    //   - walk again and return the first pair whose running total satisfies
    //     target <= acc; none -> end().
    // x87: both running sums stay in registers and only the total and target are stored as
    // floats, so each addition is rounded by the thread's precision control -- 24-bit in the
    // single-player client (Server and Content run on the main thread after Direct3D 8
    // CreateDevice without FPU_PRESERVE), 53-bit in FLServer.exe. The port is x87
    // (/arch:IA32), so a double running sum held in a register reproduces both; a float
    // variable would force 24-bit everywhere. The zero test reads the unrounded sum.
    std::pair<T, float> const* Pick() const
    {
        std::pair<T, float> const* end = Items.data() + Items.size();
        if (Items.empty())
            return end;
        double sum = 0.0;
        for (unsigned index = 0; index < Items.size(); ++index)
            sum += Items[index].second;
        float const total = (float)sum;
        if (sum == 0.0)
            return end;
        float const target = (float)((double)rand() * (1.0f / 32768.0f) * total);
        double acc = 0.0;
        for (unsigned index = 0; index < Items.size(); ++index)
        {
            acc += Items[index].second;
            if (target <= acc)
                return &Items[index];
        }
        return end;
    }

    std::pair<T, float>* Pick()
    {
        WeightedVector const& constThis = *this;
        return const_cast<std::pair<T, float>*>(constThis.Pick());
    }

    std::vector<std::pair<T, float>> Items;
};

// The original Common.dll exports the unsigned int instantiation. The explicit instantiation
// definition is in EquipDesc.cpp; importing modules take it from Common.dll.
#ifndef COMMON_EXPORTS
extern template class COMMON_API WeightedVector<unsigned int>;
#endif
