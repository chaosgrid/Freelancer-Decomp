// The byte sizes of the parts of a Direct3D flexible vertex format (FVF) and the vertex stride
// they add up to.
//
// The original has its own copy in every module that walks vertices: Shading FUN_06eb5940
// (position), FUN_06eb5980 (colours), FUN_06eb3310 (texture coordinates); Deformable2
// FUN_065f71c0 (texture coordinates), FUN_065f7220 (colours); RendComp FUN_06c2e290 (texture
// coordinates, the other terms inlined in FUN_06c2e020 / FUN_06c31500); flmaterials. RP9 keeps its
// own as CDirectX9::FvfStride.
//
// Retail: one copy per module (the functions above).

#pragma once

#include <d3d9types.h>

// 0x1C for XYZB4 (and XYZB5), 0x10 for XYZRHW, 0xC for XYZ, else 0. The tests are retail's: the
// XYZB1..XYZB3 position types are not told apart.
inline unsigned long FvfPositionSize(unsigned long fvf)
{
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        return 0x1C;
    if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        return 0x10;
    if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        return 0xC;
    return 0;
}

inline unsigned long FvfNormalSize(unsigned long fvf)
{
    return (fvf & D3DFVF_NORMAL) != 0 ? 0xC : 0;
}

// Diffuse and specular, four bytes each.
inline unsigned long FvfColorSize(unsigned long fvf)
{
    unsigned long size = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        size += 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        size += 4;
    return size;
}

// The texture-coordinate sets (count in bits 8..11), each of the size its two-bit code at bit
// 16 + 2 * set gives: 8, 0xC, 0x10 or 4 bytes.
inline unsigned long FvfTexSize(unsigned long fvf)
{
    unsigned long size = 0;
    unsigned long remaining = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    unsigned long shift = 0x10;
    while (remaining != 0)
    {
        switch ((fvf >> (shift & 0x1F)) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            size += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            size += 0xC;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            size += 0x10;
            break;
        default: // D3DFVF_TEXTUREFORMAT1
            size += 4;
            break;
        }
        shift += 2;
        remaining -= 1;
    }
    return size;
}

inline unsigned long FvfStride(unsigned long fvf)
{
    return FvfPositionSize(fvf) + FvfNormalSize(fvf) + FvfColorSize(fvf) + FvfTexSize(fvf);
}
