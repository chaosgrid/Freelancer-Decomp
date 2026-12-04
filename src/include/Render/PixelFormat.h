// Pixel format helpers: every BigImage descriptor, texture-format query and display-mode record
// identifies a pixel format by the small integer id that these two tables index.
//
//   g_PixelFormatD3D   -- 0x16 D3DFORMAT codes, indexed by id (PixelFormatGetD3DFormats returns
//                         the array, PixelFormatFromD3D maps a D3DFORMAT back to its id).
//   g_PixelFormatDescs -- 15 descriptors of 0x4c bytes, indexed by id (PixelFormatGetDesc).
//
// The original links this code into every module that uses it, each with its own copy of the two
// .data tables; the tables are defined here as inline variables, so each module still has its
// own. Nothing writes them after load. The copies: freelancer DAT_00615e70 / DAT_00615ec8
// (FUN_005b7000, FUN_005b7010, FUN_005b7030, FUN_005b7050), Deformable2 DAT_06602c30 /
// DAT_06602c88 (FUN_06600d90, FUN_06600da0, FUN_06600dc0), Shading DAT_06ed51d8 / DAT_06ed5230
// (FUN_06ed0b50, FUN_06ed0b60, FUN_06ed0ba0, FUN_06ed0bc0), flmaterials DAT_06704098 /
// DAT_067040f0 (FUN_06700680, FUN_06700690, FUN_067006b0), ximage DAT_06f84150 / DAT_06f841a8
// (FUN_06f828f0, FUN_06f82900, FUN_06f82920), rp8 DAT_06d6ffa8 (FUN_06d5cc20, FUN_06d5cc70).
//
// Retail: the RenderPipeline utility library's RPUL\Pixel.cpp, compiled into each module.

#pragma once

// One colour channel of a descriptor.
struct PixelFormatChannel
{
    unsigned long bits;  // +0x00
    unsigned long mask;  // +0x04
    unsigned long shift; // +0x08
    unsigned long loss;  // +0x0c -- 8 - bits
};

struct PixelFormatDesc
{
    unsigned long id;            // +0x00
    unsigned long bpp;           // +0x04
    PixelFormatChannel red;      // +0x08
    PixelFormatChannel green;    // +0x18
    PixelFormatChannel blue;     // +0x28
    PixelFormatChannel alpha;    // +0x38
    unsigned long hasAlpha;      // +0x48 -- readers use its low byte
};

static_assert(sizeof(PixelFormatDesc) == 0x4c, "retail PixelFormat descriptor is 0x4c bytes");

// D3DFORMAT per id; ids 10..21 are FourCC codes ('DXT1'..'DXT5' first).
inline unsigned long g_PixelFormatD3D[0x16] = {
    0,          0x29,       0x14,       0x17,       0x18,       0x1a,
    0x19,       0x15,       0x16,       0,          0x31545844, 0x32545844,
    0x33545844, 0x34545844, 0x35545844, 0x504f4144, 0x544f4144, 0x41414144,
    0x4c414144, 0x31414144, 0x34414144, 0x38414144};

inline PixelFormatDesc g_PixelFormatDescs[15] = {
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

// The 0x16-entry D3DFORMAT array.
inline unsigned long* PixelFormatGetD3DFormats()
{
    return g_PixelFormatD3D;
}

// (cdecl) The id whose D3DFORMAT equals d3dFormat, or 0 when none does. Every caller seeds a format
// id with PixelFormatFromD3D(0), i.e. id 0.
inline int PixelFormatFromD3D(unsigned long d3dFormat)
{
    const unsigned long* const formats = PixelFormatGetD3DFormats();
    for (int index = 0; index < 0x16; ++index)
    {
        if (formats[index] == d3dFormat)
            return index;
    }
    return 0;
}

// (cdecl) The descriptor of id; an id above 14 gives entry 0. The compare is signed: a negative id
// is not caught.
inline PixelFormatDesc* PixelFormatGetDesc(int id)
{
    if (id > 0xe)
        return &g_PixelFormatDescs[0];
    return &g_PixelFormatDescs[id];
}

// (thiscall on the id, RET 0x14) The first of the first nine descriptors with this bpp,
// hasAlpha == (alphaBits != 0), and matching channel widths. Stores its id in *outID and returns
// true; otherwise stores PixelFormatFromD3D(0) and returns false.
//
// Retail quirk kept: the blue width is compared against the descriptor's RED width, not its blue
// width (the two are equal in all nine descriptors).
inline bool PixelFormatFind(unsigned long* outID, unsigned long bpp, unsigned long redBits,
                            unsigned long greenBits, unsigned long blueBits, unsigned long alphaBits)
{
    const PixelFormatDesc* desc = PixelFormatGetDesc(0);
    for (int index = 0; index < 9; ++index, ++desc)
    {
        if (desc->bpp != bpp)
            continue;
        // Only the low byte of +0x48 is compared.
        const unsigned long hasAlpha = (unsigned char)desc->hasAlpha;
        if ((alphaBits != 0 ? 1u : 0u) != hasAlpha)
            continue;
        if (desc->red.bits != redBits)
            continue;
        if (desc->green.bits != greenBits)
            continue;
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
