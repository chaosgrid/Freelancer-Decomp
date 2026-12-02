// weighted_vector<T>: Common.dll's vector of weighted choices with a weighted random Pick.
//
// On its own so that common_universe.h can hold the zone population without including
// common_goods.h, which includes common_net.h, which includes common_universe.h. Retail
// instantiates and exports it only for T = unsigned int (nine exports). Retail's layout is a VC6
// std::vector<std::pair<T, float>>; the port keeps a modern one.
//
// Retail: Common.dll, template weighted_vector.

#pragma once

// A header of its own so common_universe.h can hold the zone population (IZone::Population)
// without including common_goods.h, which includes common_net.h, which includes
// common_universe.h. common_goods.h includes this header.

#include "common_exports.h"

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// weighted_vector<T> -- retail Common.dll template, instantiated and exported only for
// T = unsigned int (nine exports). Retail layout is a VC6 std::vector<std::pair<T, float>>;
// the port keeps a modern one. A class in retail (mangled V). The explicit instantiation
// below exports exactly retail's members: three ctors, the dtor, both operator= (returning
// `const&`), GetSumOfWeights and both Pick overloads (one ICF body in retail).
template <typename T>
class WeightedVector  // retail: weighted_vector
{
public:
    // 0x06266310: empty vector.
    WeightedVector() {}

    // 0x06261100: a buffer of exactly Other's size, every pair copied.
    WeightedVector(WeightedVector const& other) : m_Items(other.m_Items) {}

    // 0x06266330: reserve(Ids.size()), then every id appended in order with weight 1.0.
    explicit WeightedVector(std::vector<T> const& ids)
    {
        m_Items.reserve(ids.size());
        for (unsigned index = 0; index < ids.size(); ++index)
            m_Items.push_back(std::pair<T, float>(ids[index], 1.0f));
    }

    // 0x06269110 (ICF-shared with the other VC6 vector dtors).
    ~WeightedVector() {}

    // 0x062665c0. Not std::vector's operator=: erase everything, reserve(Other.size()), then
    // append every pair of Other. Retail quirk kept: no self-assignment test, so `v = v`
    // empties v.
    WeightedVector const& operator=(WeightedVector const& other)
    {
        m_Items.clear();
        m_Items.reserve(other.m_Items.size());
        for (unsigned index = 0; index < other.m_Items.size(); ++index)
            m_Items.push_back(other.m_Items[index]);
        return *this;
    }

    // 0x06266490: erase everything, reserve(Ids.size()), append every id with weight 1.0.
    WeightedVector const& operator=(std::vector<T> const& ids)
    {
        m_Items.clear();
        m_Items.reserve(ids.size());
        for (unsigned index = 0; index < ids.size(); ++index)
            m_Items.push_back(std::pair<T, float>(ids[index], 1.0f));
        return *this;
    }

    // 0x062666e0. The sum is never stored and is returned unrounded in ST0, hence double
    // (no caller in any module).
    double GetSumOfWeights() const
    {
        double sum = 0.0;
        for (unsigned index = 0; index < m_Items.size(); ++index)
            sum += m_Items[index].second;
        return sum;
    }

    // 0x06266700 (and the non-const overload, same body). Weighted random choice:
    //   - Sum = 0.0 + every weight; empty or Sum == 0.0 -> end();
    //   - Target = rand() * 2^-15 * Sum (.rdata:063997d0);
    //   - walk again and return the first pair whose running total satisfies
    //     Target <= Acc; none -> end().
    // x87: retail keeps both running sums on the FPU stack and stores only the total and
    // Target as floats, so each FADD is rounded by the thread's precision control -- 24-bit
    // in the single-player client (Server/Content run on the main thread after Direct3D 8
    // CreateDevice without FPU_PRESERVE), 53-bit in FLServer.exe (_control87 at 0x0040bb17).
    // The port is x87 (/arch:IA32), so a double running sum held in a register reproduces
    // both; a float variable would force 24-bit everywhere. The zero test reads the
    // unrounded sum.
    std::pair<T, float> const* Pick() const
    {
        std::pair<T, float> const* end = m_Items.data() + m_Items.size();
        if (m_Items.empty())
            return end;
        double sum = 0.0;
        for (unsigned index = 0; index < m_Items.size(); ++index)
            sum += m_Items[index].second;
        float const total = (float)sum;
        if (sum == 0.0)
            return end;
        float const target = (float)((double)rand() * (1.0f / 32768.0f) * total);
        double acc = 0.0;
        for (unsigned index = 0; index < m_Items.size(); ++index)
        {
            acc += m_Items[index].second;
            if (target <= acc)
                return &m_Items[index];
        }
        return end;
    }

    std::pair<T, float>* Pick()
    {
        WeightedVector const& constThis = *this;
        return const_cast<std::pair<T, float>*>(constThis.Pick());
    }

    std::vector<std::pair<T, float>> m_Items;
};

// Retail Common.dll exports the unsigned int instantiation. The explicit instantiation
// definition is in common_equipdesc.cpp; importing modules take it from Common.dll.
#ifndef COMMON_EXPORTS
extern template class COMMON_API WeightedVector<unsigned int>;
#endif
