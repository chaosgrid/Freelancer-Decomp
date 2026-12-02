// BitCast and BitCopy: the bits of a value read or stored as another type of the same size (a
// float's bits as an integer, an integer's bits as a float), without converting the value.
//
// BitCast is spelled like std::bit_cast, which the project's C++17 does not have. With an integer
// result the bits are exact. With a float result the value is returned as a float, and the
// compiler may move it through the x87 unit, which changes the bits of a signalling NaN: use it
// only for bits that are a float value (a constant, the result of bit arithmetic on a float).
//
// BitCopy stores the bits into an existing object and is exact for every bit pattern: use it
// where a float object receives bits that may be anything (an integer or a pointer kept in a
// float slot, a field read from a file or a packet).
//
// Port-only: the original's compiler moved the bits with plain integer moves; C++ needs a copy.

#pragma once

#include <cstring>
#include <type_traits>

template <class ToType, class FromType>
inline ToType BitCast(FromType const& value)
{
    static_assert(sizeof(ToType) == sizeof(FromType), "BitCast: both types must have the same size");
    static_assert(std::is_trivially_copyable<ToType>::value, "BitCast: To must be trivially copyable");
    static_assert(std::is_trivially_copyable<FromType>::value, "BitCast: From must be trivially copyable");
    ToType result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

template <class ToType, class FromType>
inline void BitCopy(ToType& to, FromType const& from)
{
    static_assert(sizeof(ToType) == sizeof(FromType), "BitCopy: both types must have the same size");
    static_assert(std::is_trivially_copyable<ToType>::value, "BitCopy: To must be trivially copyable");
    static_assert(std::is_trivially_copyable<FromType>::value, "BitCopy: From must be trivially copyable");
    std::memcpy(&to, &from, sizeof(to));
}
