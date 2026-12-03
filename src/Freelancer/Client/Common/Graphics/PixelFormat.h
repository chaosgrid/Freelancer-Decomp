// Pixel format helpers: every BigImage descriptor, texture-format query and display-mode
// record identifies a pixel format by the small integer id that these two tables index.
//
//   DAT_00615e70 -- 0x16 D3DFORMAT codes, indexed by id (FUN_005b7000 returns the array,
//                   FUN_005b7010 maps a D3DFORMAT back to its id).
//   DAT_00615ec8 -- 15 descriptors of 0x4c bytes, indexed by id (FUN_005b7030).
//
// The only code references to either table are those accessors; nothing writes them after
// load.
//
// Retail: freelancer.exe, the PixelFormat helpers (005b7000..005b7050) and their two .data
// tables.

#pragma once

// One colour channel of a descriptor.
struct PixelFormatChannel
{
    unsigned long bits;  // +0x00
    unsigned long mask;  // +0x04
    unsigned long shift; // +0x08
    unsigned long loss;  // +0x0c -- 8 - Bits
};

// DAT_00615ec8 entry.
struct PixelFormatDesc
{
    unsigned long id;             // +0x00
    unsigned long bpp;            // +0x04
    PixelFormatChannel red;      // +0x08
    PixelFormatChannel green;    // +0x18
    PixelFormatChannel blue;     // +0x28
    PixelFormatChannel alpha;    // +0x38
    unsigned long hasAlpha;       // +0x48 -- FUN_005b7050 reads its low byte
};

static_assert(sizeof(PixelFormatDesc) == 0x4c, "retail PixelFormat descriptor is 0x4c bytes");

// FUN_005b7000 -- DAT_00615e70, the 0x16-entry D3DFORMAT array.
unsigned long* PixelFormatGetD3DFormats();

// FUN_005b7010 (cdecl) -- the id whose D3DFORMAT equals D3DFormat, or 0 when none does. Every
// caller seeds a format id with FUN_005b7010(0), i.e. id 0.
int PixelFormatFromD3D(unsigned long D3DFormat);

// FUN_005b7030 (cdecl) -- the descriptor of Id; an Id above 14 (signed compare) gives entry 0.
PixelFormatDesc* PixelFormatGetDesc(int id);

// FUN_005b7050 (thiscall on the id, RET 0x14) -- the first of the first nine descriptors with
// this Bpp, hasAlpha == (AlphaBits != 0), and matching channel widths. Stores its id in *OutId
// and returns true; otherwise stores FUN_005b7010(0) and returns false.
//
// Retail quirk kept: the blue width is compared against the descriptor's RED width, not its
// blue width.
bool PixelFormatFind(unsigned long* outID, unsigned long bpp, unsigned long redBits,
                     unsigned long greenBits, unsigned long blueBits, unsigned long alphaBits);
