// The two pixel-format tables (D3DFORMAT per id, descriptors per id) and the accessors that
// index them.
//
// Retail: freelancer.exe, the PixelFormat helpers (005b7000..005b7050).

#include "Common/Graphics/pixel_format.h"

namespace
{
    // DAT_00615e70 (.data, 0x58 bytes): D3DFORMAT per id; ids 10..21 are FourCC codes
    // ('DXT1'..'DXT5' first).
    unsigned long g_PixelFormatD3D[0x16] = {
        0,          41,         20,         23,         24,         26,
        25,         21,         22,         0,          827611204,  844388420,
        861165636,  877942852,  894720068,  1347371332, 1414480196, 1094795588,
        1279344964, 826360132,  876691780,  943800644};

    // DAT_00615ec8 (.data, 15 x 0x4c bytes).
    PixelFormatDesc g_PixelFormatDescs[15] = {
        {0, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        {1, 8, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        // R8G8B8
        {2, 0x18, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
        // R5G6B5
        {3, 0x10, {5, 0xf800, 0xb, 3}, {6, 0x7e0, 5, 2}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
        // X1R5G5B5
        {4, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
        // A4R4G4B4
        {5, 0x10, {4, 0xf00, 8, 4}, {4, 0xf0, 4, 4}, {4, 0xf, 0, 4}, {4, 0xf000, 0xc, 4}, 1},
        // A1R5G5B5
        {6, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {1, 0x8000, 0xf, 7}, 1},
        // A8R8G8B8
        {7, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0},
         {8, 0xff000000, 0x18, 0}, 1},
        // X8R8G8B8
        {8, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
        {9, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        {0xa, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, 1},
        {0xb, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xc, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xd, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xe, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1}};
}

unsigned long* PixelFormatGetD3DFormats()
{
    // FUN_005b7000.
    return g_PixelFormatD3D;
}

int PixelFormatFromD3D(unsigned long D3DFormat)
{
    // FUN_005b7010.
    unsigned long const* const formats = PixelFormatGetD3DFormats();
    for (int index = 0; index < 0x16; ++index)
    {
        if (formats[index] == D3DFormat)
            return index;
    }
    return 0;
}

PixelFormatDesc* PixelFormatGetDesc(int id)
{
    // FUN_005b7030. Signed compare: a negative Id is not caught.
    if (id > 0xe)
        return &g_PixelFormatDescs[0];
    return &g_PixelFormatDescs[id];
}

bool PixelFormatFind(unsigned long* outID, unsigned long bpp, unsigned long redBits,
                     unsigned long greenBits, unsigned long blueBits, unsigned long alphaBits)
{
    // FUN_005b7050: only descriptors 0..8 are searched.
    PixelFormatDesc const* desc = PixelFormatGetDesc(0);
    for (int index = 0; index < 9; ++index, ++desc)
    {
        if (desc->bpp != bpp)
            continue;
        // Only the low byte of +0x48 is compared.
        unsigned long const hasAlpha = (unsigned char)desc->hasAlpha;
        if ((alphaBits != 0 ? 1u : 0u) != hasAlpha)
            continue;
        if (desc->red.bits != redBits)
            continue;
        if (desc->green.bits != greenBits)
            continue;
        // Retail quirk (see the header).
        if (desc->red.bits != blueBits)
            continue;
        if (desc->alpha.bits != alphaBits)
            continue;
        *outID = desc->id;
        return true;
    }
    *outID = (unsigned long)PixelFormatFromD3D(0);
    return false;
}
