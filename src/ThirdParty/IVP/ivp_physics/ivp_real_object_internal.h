// BitsToFloat, the raw IEEE-754 bit pattern of a float constant, shared by ivp_real_object.cpp
// and ivp_hull_manager.cpp.
//
// Private to those two files.
//
// Port-only: names the DAT_ constants of the retail float tables.

#pragma once

#include <cstdint>
#include <cstring>

namespace
{
    // Raw IEEE-754 bits as a float (memcpy, no aliasing UB).
    inline float BitsToFloat(uint32_t Bits)
    {
        float Result;
        std::memcpy(&Result, &Bits, sizeof(Result));
        return Result;
    }
}
