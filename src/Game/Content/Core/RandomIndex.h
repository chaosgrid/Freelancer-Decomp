// The module's uniform random index: rand() scaled into 0 .. count - 1.
//
// Retail: Content.dll.

#pragma once

#include <cstdlib>

// (rand() * count) / 32768 as a signed division (rounding toward zero). With the CRT's 15-bit
// rand the result is 0 .. count - 1; one rand call.
inline int RandomIndex(int count)
{
    return (rand() * count) / 32768;
}
