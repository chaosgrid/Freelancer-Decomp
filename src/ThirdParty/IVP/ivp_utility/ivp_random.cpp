// Implementation of IVP_FastRandomFloat (ivp_random.h).
//
// Retail: Common.dll (Ipion physics), the IVP fast random generator.

#include "ivp_random.h"

// Variables local to this file.
namespace
{
    // The generator's only state; never re-seeded.
    unsigned g_IVP_FastRandomSeed = 1;
} // namespace

// Retail: 0x0635a9e0
float IVP_FastRandomFloat()
{
    // seed *= 75 as three multiplies (3, 5, 5), as in the original.
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 3u;
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 5u;
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 5u;

    const unsigned Low16 = g_IVP_FastRandomSeed & 0xffffu;
    return (float)Low16 * (1.0f / 65536.0f);
}
