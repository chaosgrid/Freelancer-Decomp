// BitCast: reads the bits of a value as another type of the same size (a float's bits as an
// integer, an integer's bits as a float), without converting the value.
//
// Spelled like std::bit_cast, which the project's C++17 does not have. Inlined, the copy compiles
// to the same moves as a memcpy written at the call site.
//
// Port-only: the original's compiler moved the bits with plain integer moves; C++ needs a copy.

#pragma once

#include <cstring>
#include <type_traits>

template <class To, class From>
inline To BitCast(From const& value)
{
    static_assert(sizeof(To) == sizeof(From), "BitCast: both types must have the same size");
    static_assert(std::is_trivially_copyable<To>::value, "BitCast: To must be trivially copyable");
    static_assert(std::is_trivially_copyable<From>::value, "BitCast: From must be trivially copyable");
    To result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
