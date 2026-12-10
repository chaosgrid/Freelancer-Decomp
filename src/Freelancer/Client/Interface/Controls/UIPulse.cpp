// Definitions of the NeuroNet UI palette and the pulse helpers. See UIPulse.h.
//
// Retail: freelancer.exe.

#include "UIPulse.h"

unsigned char g_HUDChromeColorRGBA[4] = {0x87u, 0xC3u, 0xE0u, 0xC0u};

// Bytes R,G,B,A in memory, so the little-endian value is 0xAABBGGRR.
unsigned long g_NNPaletteCyan = 0xFFE0C387;
unsigned long g_NNPaletteGreen = 0xFF1DBF3B;
unsigned long g_NNPaletteRed = 0xFF1D1DBF;
unsigned long g_NNPaletteAmber = 0xFF52EAF5;
unsigned long g_NNPalettePurple = 0xFFC20088;
unsigned long g_NNPaletteBlue = 0xFFE04848;
unsigned long g_NNPaletteGrey = 0xFF808080;
unsigned long g_NNPalettePaleGreen = 0xFFC5FBA8;
unsigned long g_NNPalettePink = 0xFFFD7EFF;
unsigned long g_NNPaletteWhite = 0xFFFFFFFF;
unsigned long g_NNPaletteViolet = 0xFFFF5ACE;

// Helpers local to this file.
namespace
{
    // Phase in seconds and direction; zero until the first NNUIPulseReset().
    float g_PulsePhase = 0.0f;
    unsigned char g_PulseDir = 0;
    // A function-local static of NNUIPulseBlendARGB() in the original: zero until the first
    // call stores 0xFFB9B9B9.
    bool g_PulseMidInited = false;
    unsigned long g_PulseMidARGB = 0;

    unsigned char BlendByte(unsigned char from, unsigned char to, float t)
    {
        // The x87 product is exact; double keeps it exact too.
        int const diff = (int)from - (int)to;
        int const delta = (int)((double)diff * (double)t);
        return (unsigned char)(to + delta);
    }

    unsigned long BlendARGB(unsigned long from, unsigned long to, float t)
    {
        unsigned char const fr = (unsigned char)from;
        unsigned char const fg = (unsigned char)(from >> 8);
        unsigned char const fb = (unsigned char)(from >> 16);
        unsigned char const fa = (unsigned char)(from >> 24);
        unsigned char const tr = (unsigned char)to;
        unsigned char const tg = (unsigned char)(to >> 8);
        unsigned char const tb = (unsigned char)(to >> 16);
        unsigned char const ta = (unsigned char)(to >> 24);
        unsigned long const r = BlendByte(fr, tr, t);
        unsigned long const g = BlendByte(fg, tg, t);
        unsigned long const b = BlendByte(fb, tb, t);
        unsigned long const a = BlendByte(fa, ta, t);
        return r | (g << 8) | (b << 16) | (a << 24);
    }
} // namespace

// Retail: 0x0059d580
void NNUIPulseReset()
{
    // 0.3f * 0.5f; halving is exact.
    g_PulseDir = 0;
    g_PulsePhase = (float)((double)0.3f * (double)0.5f);
}

void NNUIPulseAdvance(double deltaSeconds)
{
    // The start of the per-frame window update. The sum is compared against 0.3f before it is
    // rounded; the wrap loop keeps the unrounded value, flips the direction once per wrap and
    // stores once at the end. "<= or unordered" leaves the loop.
    double phase = (double)g_PulsePhase + deltaSeconds;
    g_PulsePhase = (float)phase;
    if (!(phase > (double)0.3f))
        return;
    unsigned char dir = g_PulseDir;
    do
    {
        phase -= (double)0.3f;
        dir = (dir == 0) ? 1 : 0;
    } while (phase > (double)0.3f);
    g_PulsePhase = (float)phase;
    g_PulseDir = dir;
}

unsigned long NNUIPulseIdleARGB()
{
    return g_NNPaletteCyan;
}

// Retail: 0x0059d570
float NNUIPulsePhaseNorm()
{
    // Every caller stores it as a float.
    return g_PulsePhase / 0.3f;
}

// Retail: 0x0059d560
unsigned char NNUIPulseDirection()
{
    return g_PulseDir;
}

// Retail: 0x00561da0
void NNUIPulseBlendARGB(unsigned long* outARGB)
{
    if (!g_PulseMidInited)
    {
        // The local static's atexit registration is not ported.
        g_PulseMidInited = true;
        g_PulseMidARGB = 0xFFB9B9B9;
    }

    float const norm = g_PulsePhase / 0.3f;
    unsigned long from = 0;
    unsigned long to = 0;
    float t = 0.0f;

    if (g_PulseDir == 0)
    {
        if (norm < 0.5f)
        {
            from = g_PulseMidARGB;
            to = g_NNPaletteCyan;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteAmber;
            to = g_PulseMidARGB;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }
    else
    {
        if (norm < 0.5f)
        {
            from = g_PulseMidARGB;
            to = g_NNPaletteAmber;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteCyan;
            to = g_PulseMidARGB;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }

    *outARGB = BlendARGB(from, to, t);
}

// Retail: 0x00561f20
void NNUIPulseBlendFromARGB(unsigned long* outARGB, unsigned long baseARGB)
{
    float const norm = g_PulsePhase / 0.3f;
    unsigned char const dir = g_PulseDir;

    // Per channel, byte arithmetic with a double -0.5; dimARGB is the grey of their mean at
    // full alpha.
    int midSum = 0;
    for (int channel = 0; channel < 3; ++channel)
    {
        int const shift = channel * 8;
        int const baseByte = (int)((baseARGB >> shift) & 0xff);
        int const hotByte = (int)((g_NNPaletteAmber >> shift) & 0xff);
        int const half = (int)((double)(hotByte - baseByte) * -0.5);
        midSum += (unsigned char)(baseByte - half);
    }
    unsigned long const grey = (unsigned long)(midSum / 3) & 0xff;
    unsigned long const dimARGB = grey | (grey << 8) | (grey << 16) | 0xff000000;

    unsigned long from = 0;
    unsigned long to = 0;
    float t = 0.0f;
    if (dir == 0)
    {
        if (norm < 0.5f)
        {
            from = dimARGB;
            to = baseARGB;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteAmber;
            to = dimARGB;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }
    else
    {
        if (norm < 0.5f)
        {
            from = dimARGB;
            to = g_NNPaletteAmber;
            t = norm + norm;
        }
        else
        {
            from = baseARGB;
            to = dimARGB;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }

    *outARGB = BlendARGB(from, to, t);
}

// Retail: 0x0045a650
void NNReputationColorARGB(unsigned long* outARGB, float attitude)
{
    // An unordered (NaN) attitude ends up white.
    if (attitude <= -0.6f)
    {
        *outARGB = g_NNPaletteRed;
        return;
    }
    if (attitude <= -0.2f)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }
    if (attitude >= 0.6f)
    {
        *outARGB = g_NNPaletteGreen;
        return;
    }
    // Both ways white, as in the original.
    if (attitude >= 0.2f)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }
    *outARGB = g_NNPaletteWhite;
}
