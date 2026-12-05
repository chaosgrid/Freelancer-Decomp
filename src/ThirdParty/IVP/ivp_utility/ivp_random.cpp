// Implementation of IVP_FastRandomFloat (ivp_random.h).
//
// Retail: Common.dll (Ipion physics), the IVP fast random generator.

#include "ivp_random.h"

// Variables local to this file.
namespace
{
    // DAT_063ee4dc: the generator's only state; never re-seeded.
    unsigned g_IVP_FastRandomSeed = 1;
} // namespace

float IVP_FastRandomFloat()
{
    // seed *= 75 as retail's three LEA multiplies (3, 5, 5).
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 3u;
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 5u;
    g_IVP_FastRandomSeed = g_IVP_FastRandomSeed * 5u;

    const unsigned Low16 = g_IVP_FastRandomSeed & 0xffffu;
    return (float)Low16 * (1.0f / 65536.0f);
}
