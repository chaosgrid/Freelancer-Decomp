// The module's uniform random index: rand() scaled into 0 .. count - 1.
//
// Retail: Content.dll, FUN_06f4d200 and its inline copies.

#pragma once

#include <cstdlib>

// FUN_06f4d200 and its inline copies: (rand() * count) / 32768 as a signed division (retail adds
// 0x7fff to a negative product before SAR 15). With the CRT's 15-bit rand the result is
// 0 .. count - 1; one rand call.
inline int RandomIndex(int count)
{
    return (rand() * count) / 32768;
}
