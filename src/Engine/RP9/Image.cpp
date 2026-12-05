// Implementation of the image helpers: native DDS and TGA decoders, the Windows Imaging
// Component for BMP, PNG, JPG and other formats, pixel format conversion between D3D formats,
// texture creation with the stored mip levels, and the HRESULT name table. Declared in
// Image.h.
//
// Port-only: replaces the D3DX and DxErr calls of retail's renderer.

#include "Image.h"

#include <wincodec.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

// Types and helpers local to this file.
namespace
{
    // =========================================================================
    // DDS file format structures & constants
    // =========================================================================
    const uint32_t DDS_MAGIC = 0x20534444; // "DDS "
    const uint32_t DDPF_ALPHA_PIXELS = 0x00000001;
    const uint32_t RP9_DDPF_ALPHA       = 0x00000002;
    const uint32_t DDPF_FOUR_CC      = 0x00000004;
    const uint32_t RP9_DDPF_RGB         = 0x00000040;
    const uint32_t RP9_DDPF_LUMINANCE   = 0x00020000;

    const uint32_t DDS_CAPS2_CUBEMAP          = 0x00000200;
    const uint32_t DDS_CAPS2_CUBEMAP_POS_X      = 0x00000400;
    const uint32_t DDS_CAPS2_CUBEMAP_NEG_X      = 0x00000800;
    const uint32_t DDS_CAPS2_CUBEMAP_POS_Y      = 0x00001000;
    const uint32_t DDS_CAPS2_CUBEMAP_NEG_Y      = 0x00002000;
    const uint32_t DDS_CAPS2_CUBEMAP_POS_Z      = 0x00004000;
    const uint32_t DDS_CAPS2_CUBEMAP_NEG_Z      = 0x00008000;
    const uint32_t DDS_CAPS2_VOLUME           = 0x00200000;

    // DDS_HEADER.Flags (DDSD_*) and Caps (DDSCAPS_TEXTURE).
    const uint32_t RP9_DDSD_CAPS        = 0x00000001;
    const uint32_t RP9_DDSD_HEIGHT      = 0x00000002;
    const uint32_t RP9_DDSD_WIDTH       = 0x00000004;
    const uint32_t RP9_DDSD_PITCH       = 0x00000008;
    const uint32_t DDSD_PIXEL_FORMAT = 0x00001000;
    const uint32_t DDS_CAPS_TEXTURE  = 0x00001000;

    // TGA header: image type (byte 2) and image descriptor bits (byte 17).
    const int TGA_COLOR_MAPPED    = 1;
    const int TGA_TRUE_COLOR      = 2;
    const int TGA_GRAYSCALE      = 3;
    const int TGA_RLE_COLOR_MAPPED = 9;
    const int TGA_RLE_TRUE_COLOR   = 10;
    const int TGA_RLE_GRAYSCALE   = 11;
    const uint32_t TGA_DESC_TOP_ORIGIN = 0x20;

    struct DDSPixelFormat
    {
        uint32_t size;
        uint32_t flags;
        uint32_t fourCC;
        uint32_t rgbBitCount;
        uint32_t rBitMask;
        uint32_t gBitMask;
        uint32_t bBitMask;
        uint32_t aBitMask;
    };

    struct DDSHeader
    {
        uint32_t size;
        uint32_t flags;
        uint32_t height;
        uint32_t width;
        uint32_t pitchOrLinearSize;
        uint32_t depth;
        uint32_t mipMapCount;
        uint32_t Reserved1[11];
        DDSPixelFormat pixelFormat;
        uint32_t caps;
        uint32_t caps2;
        uint32_t caps3;
        uint32_t caps4;
        uint32_t Reserved2;
    };

    static_assert(sizeof(DDSHeader) == 124, "DDS_HEADER must be 124 bytes");

    bool IsDxtFormat(D3DFORMAT fmt)
    {
        return fmt == D3DFMT_DXT1 || fmt == D3DFMT_DXT2 || fmt == D3DFMT_DXT3 ||
               fmt == D3DFMT_DXT4 || fmt == D3DFMT_DXT5;
    }

    UINT DxtBlockBytes(D3DFORMAT fmt)
    {
        return (fmt == D3DFMT_DXT1) ? 8u : 16u;
    }

    UINT UncompressedBytesPerPixel(D3DFORMAT fmt)
    {
        switch (fmt)
        {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
        case D3DFMT_A8B8G8R8:
        case D3DFMT_X8B8G8R8:
        case D3DFMT_A2R10G10B10:
        case D3DFMT_A2B10G10R10:
            return 4;
        case D3DFMT_R8G8B8:
            return 3;
        case D3DFMT_R5G6B5:
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5:
        case D3DFMT_A4R4G4B4:
        case D3DFMT_X4R4G4B4:
        case D3DFMT_A8L8:
        case D3DFMT_A8P8:
            return 2;
        case D3DFMT_A8:
        case D3DFMT_L8:
        case D3DFMT_P8:
        case D3DFMT_A4L4:
        case D3DFMT_R3G3B2:
            return 1;
        default:
            return 0;
        }
    }

    UINT ComputeSurfacePitch(D3DFORMAT fmt, UINT width)
    {
        if (IsDxtFormat(fmt))
            return std::max<UINT>(1u, (width + 3) / 4u) * DxtBlockBytes(fmt);
        return width * UncompressedBytesPerPixel(fmt);
    }

    UINT ComputeSurfaceRows(D3DFORMAT fmt, UINT height)
    {
        if (IsDxtFormat(fmt))
            return std::max<UINT>(1u, (height + 3) / 4u);
        return height;
    }

    UINT ComputeSurfaceByteSize(D3DFORMAT fmt, UINT width, UINT height)
    {
        return ComputeSurfacePitch(fmt, width) * ComputeSurfaceRows(fmt, height);
    }

    D3DFORMAT DDSPixelFormatToD3d(const DDSPixelFormat& pf)
    {
        if ((pf.flags & DDPF_FOUR_CC) != 0)
        {
            switch (pf.fourCC)
            {
            case MAKEFOURCC('D', 'X', 'T', '1'): return D3DFMT_DXT1;
            case MAKEFOURCC('D', 'X', 'T', '2'): return D3DFMT_DXT2;
            case MAKEFOURCC('D', 'X', 'T', '3'): return D3DFMT_DXT3;
            case MAKEFOURCC('D', 'X', 'T', '4'): return D3DFMT_DXT4;
            case MAKEFOURCC('D', 'X', 'T', '5'): return D3DFMT_DXT5;
            // Legacy DDS files store the D3DFORMAT value itself in the fourCC field.
            case D3DFMT_A16B16G16R16:  return D3DFMT_A16B16G16R16;
            case D3DFMT_R16F: return D3DFMT_R16F;
            case D3DFMT_G16R16F: return D3DFMT_G16R16F;
            case D3DFMT_A16B16G16R16F: return D3DFMT_A16B16G16R16F;
            case D3DFMT_R32F: return D3DFMT_R32F;
            case D3DFMT_G32R32F: return D3DFMT_G32R32F;
            case D3DFMT_A32B32G32R32F: return D3DFMT_A32B32G32R32F;
            default:  return D3DFMT_UNKNOWN;
            }
        }
        if ((pf.flags & RP9_DDPF_RGB) != 0)
        {
            if (pf.rgbBitCount == 32)
            {
                if (pf.rBitMask == 0x00FF0000 && pf.gBitMask == 0x0000FF00 && pf.bBitMask == 0x000000FF)
                    return (pf.aBitMask == 0xFF000000) ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
                if (pf.rBitMask == 0x000000FF && pf.gBitMask == 0x0000FF00 && pf.bBitMask == 0x00FF0000)
                    return (pf.aBitMask == 0xFF000000) ? D3DFMT_A8B8G8R8 : D3DFMT_X8B8G8R8;
            }
            else if (pf.rgbBitCount == 24)
            {
                if (pf.rBitMask == 0x00FF0000 && pf.gBitMask == 0x0000FF00 && pf.bBitMask == 0x000000FF)
                    return D3DFMT_R8G8B8;
            }
            else if (pf.rgbBitCount == 16)
            {
                if (pf.rBitMask == 0xF800 && pf.gBitMask == 0x07E0 && pf.bBitMask == 0x001F && pf.aBitMask == 0)
                    return D3DFMT_R5G6B5;
                if (pf.rBitMask == 0x7C00 && pf.gBitMask == 0x03E0 && pf.bBitMask == 0x001F)
                    return (pf.aBitMask == 0x8000) ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5;
                if (pf.rBitMask == 0x0F00 && pf.gBitMask == 0x00F0 && pf.bBitMask == 0x000F)
                    return (pf.aBitMask == 0xF000) ? D3DFMT_A4R4G4B4 : D3DFMT_X4R4G4B4;
            }
        }
        if ((pf.flags & RP9_DDPF_LUMINANCE) != 0)
        {
            if (pf.rgbBitCount == 8 && pf.rBitMask == 0xFF)
                return D3DFMT_L8;
            if (pf.rgbBitCount == 16 && pf.rBitMask == 0x00FF && pf.aBitMask == 0xFF00)
                return D3DFMT_A8L8;
        }
        if ((pf.flags & RP9_DDPF_ALPHA) != 0 && pf.rgbBitCount == 8)
            return D3DFMT_A8;
        return D3DFMT_UNKNOWN;
    }

    // =========================================================================
    // Pixel unpack/pack helpers (canonical intermediate = 0xAARRGGBB)
    // =========================================================================
    inline uint8_t Expand5(uint32_t v) { return (uint8_t)((v << 3) | (v >> 2)); }
    inline uint8_t Expand6(uint32_t v) { return (uint8_t)((v << 2) | (v >> 4)); }
    inline uint8_t Expand4(uint32_t v) { return (uint8_t)((v << 4) | v); }

    inline uint32_t PackARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
    {
        return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }

    uint32_t ReadPixelARGB(const uint8_t* ptr, D3DFORMAT fmt, const PALETTEENTRY* palette)
    {
        switch (fmt)
        {
        case D3DFMT_A8R8G8B8:
        {
            uint32_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return v;
        }
        case D3DFMT_X8R8G8B8:
        {
            uint32_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return v | 0xFF000000;
        }
        case D3DFMT_A8B8G8R8:
        {
            uint32_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB((uint8_t)(v >> 24), (uint8_t)(v), (uint8_t)(v >> 8), (uint8_t)(v >> 16));
        }
        case D3DFMT_X8B8G8R8:
        {
            uint32_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB(255, (uint8_t)(v), (uint8_t)(v >> 8), (uint8_t)(v >> 16));
        }
        case D3DFMT_R8G8B8:
            return PackARGB(255, ptr[2], ptr[1], ptr[0]);
        case D3DFMT_R5G6B5:
        {
            uint16_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB(255, Expand5((v >> 11) & 0x1F), Expand6((v >> 5) & 0x3F), Expand5(v & 0x1F));
        }
        case D3DFMT_A1R5G5B5:
        {
            uint16_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB((v & 0x8000) ? 255u : 0u, Expand5((v >> 10) & 0x1F),
                            Expand5((v >> 5) & 0x1F), Expand5(v & 0x1F));
        }
        case D3DFMT_X1R5G5B5:
        {
            uint16_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB(255, Expand5((v >> 10) & 0x1F), Expand5((v >> 5) & 0x1F), Expand5(v & 0x1F));
        }
        case D3DFMT_A4R4G4B4:
        {
            uint16_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB(Expand4((v >> 12) & 0xF), Expand4((v >> 8) & 0xF),
                            Expand4((v >> 4) & 0xF), Expand4(v & 0xF));
        }
        case D3DFMT_X4R4G4B4:
        {
            uint16_t v;
            std::memcpy(&v, ptr, sizeof(v));
            return PackARGB(255, Expand4((v >> 8) & 0xF), Expand4((v >> 4) & 0xF), Expand4(v & 0xF));
        }
        case D3DFMT_A8:
            return PackARGB(ptr[0], 255, 255, 255);
        case D3DFMT_L8:
            return PackARGB(255, ptr[0], ptr[0], ptr[0]);
        case D3DFMT_A8L8:
            return PackARGB(ptr[1], ptr[0], ptr[0], ptr[0]);
        case D3DFMT_A4L4:
        {
            uint8_t l = Expand4(ptr[0] & 0xF);
            uint8_t a = Expand4((ptr[0] >> 4) & 0xF);
            return PackARGB(a, l, l, l);
        }
        case D3DFMT_P8:
        {
            if (palette != nullptr)
            {
                const PALETTEENTRY& e = palette[ptr[0]];
                return PackARGB(e.peFlags, e.peRed, e.peGreen, e.peBlue);
            }
            return PackARGB(255, ptr[0], ptr[0], ptr[0]);
        }
        case D3DFMT_A8P8:
        {
            if (palette != nullptr)
            {
                const PALETTEENTRY& e = palette[ptr[0]];
                return PackARGB(ptr[1], e.peRed, e.peGreen, e.peBlue);
            }
            return PackARGB(ptr[1], ptr[0], ptr[0], ptr[0]);
        }
        default:
            return 0xFF000000;
        }
    }

    void WritePixelARGB(uint8_t* ptr, D3DFORMAT fmt, uint32_t argb)
    {
        const uint8_t a = (uint8_t)(argb >> 24);
        const uint8_t r = (uint8_t)(argb >> 16);
        const uint8_t g = (uint8_t)(argb >> 8);
        const uint8_t b = (uint8_t)(argb);
        switch (fmt)
        {
        case D3DFMT_A8R8G8B8:
            std::memcpy(ptr, &argb, sizeof(argb));
            break;
        case D3DFMT_X8R8G8B8:
        {
            uint32_t v = argb | 0xFF000000;
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_A8B8G8R8:
        {
            uint32_t v = PackARGB(a, b, g, r);
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_X8B8G8R8:
        {
            uint32_t v = PackARGB(255, b, g, r);
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_R8G8B8:
            ptr[0] = b;
            ptr[1] = g;
            ptr[2] = r;
            break;
        case D3DFMT_R5G6B5:
        {
            uint16_t v = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_A1R5G5B5:
        {
            uint16_t v = (uint16_t)(((a >= 128u ? 1u : 0u) << 15) | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_X1R5G5B5:
        {
            uint16_t v = (uint16_t)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_A4R4G4B4:
        {
            uint16_t v = (uint16_t)(((a >> 4) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4));
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_X4R4G4B4:
        {
            uint16_t v = (uint16_t)(((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4));
            std::memcpy(ptr, &v, sizeof(v));
            break;
        }
        case D3DFMT_A8:
            ptr[0] = a;
            break;
        case D3DFMT_L8:
            ptr[0] = (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
            break;
        case D3DFMT_A8L8:
            ptr[0] = (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
            ptr[1] = a;
            break;
        case D3DFMT_A4L4:
        {
            uint8_t l = (uint8_t)((77u * r + 150u * g + 29u * b) >> 12);
            ptr[0] = (uint8_t)(((a >> 4) << 4) | (l & 0xFu));
            break;
        }
        default:
            break;
        }
    }

    // =========================================================================
    // Software DXT1 / DXT3 / DXT5 decompressor (for DXT -> uncompressed fallback)
    // =========================================================================
    void DecodeDxtColorBlock(const uint8_t* block, bool dxt1Alpha, uint32_t outColors[16])
    {
        uint16_t c0, c1;
        uint32_t bits;
        std::memcpy(&c0, block, sizeof(c0));
        std::memcpy(&c1, block + 2, sizeof(c1));
        std::memcpy(&bits, block + 4, sizeof(bits));

        uint8_t r[4], g[4], b[4], a[4];
        r[0] = Expand5((c0 >> 11) & 0x1F);
        g[0] = Expand6((c0 >> 5) & 0x3F);
        b[0] = Expand5(c0 & 0x1F);
        a[0] = 255;

        r[1] = Expand5((c1 >> 11) & 0x1F);
        g[1] = Expand6((c1 >> 5) & 0x3F);
        b[1] = Expand5(c1 & 0x1F);
        a[1] = 255;

        if (!dxt1Alpha || c0 > c1)
        {
            r[2] = (uint8_t)((2u * r[0] + r[1]) / 3u);
            g[2] = (uint8_t)((2u * g[0] + g[1]) / 3u);
            b[2] = (uint8_t)((2u * b[0] + b[1]) / 3u);
            a[2] = 255;

            r[3] = (uint8_t)((r[0] + 2u * r[1]) / 3u);
            g[3] = (uint8_t)((g[0] + 2u * g[1]) / 3u);
            b[3] = (uint8_t)((b[0] + 2u * b[1]) / 3u);
            a[3] = 255;
        }
        else
        {
            r[2] = (uint8_t)((r[0] + r[1]) / 2u);
            g[2] = (uint8_t)((g[0] + g[1]) / 2u);
            b[2] = (uint8_t)((b[0] + b[1]) / 2u);
            a[2] = 255;

            r[3] = g[3] = b[3] = a[3] = 0;
        }

        for (int i = 0; i < 16; ++i)
        {
            const uint32_t idx = (bits >> (i * 2)) & 3;
            outColors[i] = PackARGB(a[idx], r[idx], g[idx], b[idx]);
        }
    }

    void DecompressDxtToARGB(const uint8_t* src, UINT srcPitch, D3DFORMAT fmt,
                             UINT width, UINT height, std::vector<uint32_t>& outARGB)
    {
        outARGB.assign((size_t)width * (size_t)height, 0u);
        const UINT blocksX = std::max<UINT>(1u, (width + 3) / 4u);
        const UINT blocksY = std::max<UINT>(1u, (height + 3) / 4u);
        const UINT stride = DxtBlockBytes(fmt);

        for (UINT by = 0; by < blocksY; ++by)
        {
            const uint8_t* row = src + (size_t)by * srcPitch;
            for (UINT bx = 0; bx < blocksX; ++bx)
            {
                const uint8_t* blk = row + (size_t)bx * stride;
                uint32_t colors[16];
                uint8_t alphas[16];
                bool hasExplicitAlpha = false;

                if (fmt == D3DFMT_DXT1)
                {
                    DecodeDxtColorBlock(blk, true, colors);
                }
                else if (fmt == D3DFMT_DXT2 || fmt == D3DFMT_DXT3)
                {
                    hasExplicitAlpha = true;
                    for (int i = 0; i < 8; ++i)
                    {
                        alphas[i * 2]     = Expand4(blk[i] & 0xF);
                        alphas[i * 2 + 1] = Expand4((blk[i] >> 4) & 0xF);
                    }
                    DecodeDxtColorBlock(blk + 8, false, colors);
                }
                else // DXT4 / DXT5
                {
                    hasExplicitAlpha = true;
                    uint8_t pal[8];
                    pal[0] = blk[0];
                    pal[1] = blk[1];
                    if (pal[0] > pal[1])
                    {
                        for (int k = 1; k <= 6; ++k)
                            pal[k + 1] = (uint8_t)(((7 - k) * pal[0] + k * pal[1]) / 7);
                    }
                    else
                    {
                        for (int k = 1; k <= 4; ++k)
                            pal[k + 1] = (uint8_t)(((5 - k) * pal[0] + k * pal[1]) / 5);
                        pal[6] = 0;
                        pal[7] = 255;
                    }
                    uint64_t alphaBits = 0;
                    for (int i = 0; i < 6; ++i)
                        alphaBits |= ((uint64_t)blk[2 + i]) << (i * 8);
                    for (int i = 0; i < 16; ++i)
                        alphas[i] = pal[(alphaBits >> (i * 3)) & 7];
                    DecodeDxtColorBlock(blk + 8, false, colors);
                }

                for (UINT py = 0; py < 4; ++py)
                {
                    const UINT y = by * 4 + py;
                    if (y >= height)
                        break;
                    for (UINT px = 0; px < 4; ++px)
                    {
                        const UINT x = bx * 4 + px;
                        if (x >= width)
                            break;
                        uint32_t c = colors[py * 4 + px];
                        if (hasExplicitAlpha)
                            c = (c & 0x00FFFFFF) | ((uint32_t)alphas[py * 4 + px] << 24);
                        outARGB[(size_t)y * width + x] = c;
                    }
                }
            }
        }
    }

    // =========================================================================
    // Resampling (nearest or bilinear)
    // =========================================================================
    void ResampleARGB(const uint32_t* src, UINT srcW, UINT srcH,
                      std::vector<uint32_t>& dst, UINT dstW, UINT dstH, DWORD filter)
    {
        dst.resize((size_t)dstW * (size_t)dstH);
        const bool nearest = (filter == D3DX_FILTER_NONE || filter == D3DX_FILTER_POINT ||
                               (srcW == dstW && srcH == dstH));
        if (nearest)
        {
            for (UINT y = 0; y < dstH; ++y)
            {
                const UINT sy = (srcH == dstH) ? y : (UINT)(((uint64_t)y * srcH) / dstH);
                const uint32_t* srcRow = src + (size_t)sy * srcW;
                uint32_t* dstRow = dst.data() + (size_t)y * dstW;
                if (srcW == dstW)
                {
                    std::memcpy(dstRow, srcRow, (size_t)dstW * 4);
                }
                else
                {
                    for (UINT x = 0; x < dstW; ++x)
                    {
                        const UINT sx = (UINT)(((uint64_t)x * srcW) / dstW);
                        dstRow[x] = srcRow[sx];
                    }
                }
            }
            return;
        }

        // Bilinear filter
        for (UINT y = 0; y < dstH; ++y)
        {
            const float fy = ((float)y + 0.5f) * ((float)srcH / (float)dstH) - 0.5f;
            const int y0 = std::max<int>(0, std::min<int>((int)srcH - 1, (int)std::floor(fy)));
            const int y1 = std::min<int>((int)srcH - 1, y0 + 1);
            const float wy = std::max<float>(0.0f, std::min<float>(1.0f, fy - (float)y0));
            const uint32_t* row0 = src + (size_t)y0 * srcW;
            const uint32_t* row1 = src + (size_t)y1 * srcW;
            uint32_t* dstRow = dst.data() + (size_t)y * dstW;

            for (UINT x = 0; x < dstW; ++x)
            {
                const float fx = ((float)x + 0.5f) * ((float)srcW / (float)dstW) - 0.5f;
                const int x0 = std::max<int>(0, std::min<int>((int)srcW - 1, (int)std::floor(fx)));
                const int x1 = std::min<int>((int)srcW - 1, x0 + 1);
                const float wx = std::max<float>(0.0f, std::min<float>(1.0f, fx - (float)x0));

                const uint32_t c00 = row0[x0];
                const uint32_t c10 = row0[x1];
                const uint32_t c01 = row1[x0];
                const uint32_t c11 = row1[x1];

                const float w00 = (1.0f - wx) * (1.0f - wy);
                const float w10 = wx * (1.0f - wy);
                const float w01 = (1.0f - wx) * wy;
                const float w11 = wx * wy;

                auto blend = [&](int shift) -> uint8_t {
                    const float v = ((c00 >> shift) & 0xFF) * w00 +
                                    ((c10 >> shift) & 0xFF) * w10 +
                                    ((c01 >> shift) & 0xFF) * w01 +
                                    ((c11 >> shift) & 0xFF) * w11 + 0.5f;
                    return (uint8_t)std::max<int>(0, std::min<int>(255, (int)v));
                };
                dstRow[x] = PackARGB(blend(24), blend(16), blend(8), blend(0));
            }
        }
    }

    // =========================================================================
    // TGA decoder (uncompressed & RLE, 8/16/24/32-bit, top/bottom origin)
    // =========================================================================
    bool ParseTGAHeader(const uint8_t* data, UINT size, UINT& outW, UINT& outH,
                        D3DFORMAT& outFmt, uint8_t& outImgType, uint8_t& outBpp,
                        uint8_t& outDescriptor, UINT& outPixelOffset,
                        const uint8_t*& outColorMap, UINT& outColorMapEntries, uint8_t& outColorMapBpp)
    {
        if (size < 18)
            return false;
        const uint8_t idLen = data[0];
        const uint8_t colorMapType = data[1];
        const uint8_t imgType = data[2];
        const uint16_t cmLen = (uint16_t)(data[5] | (data[6] << 8));
        const uint8_t cmBpp = data[7];
        const uint16_t w = (uint16_t)(data[12] | (data[13] << 8));
        const uint16_t h = (uint16_t)(data[14] | (data[15] << 8));
        const uint8_t bpp = data[16];
        const uint8_t desc = data[17];

        if (colorMapType > 1)
            return false;
        if (imgType != TGA_COLOR_MAPPED && imgType != TGA_TRUE_COLOR && imgType != TGA_GRAYSCALE &&
            imgType != TGA_RLE_COLOR_MAPPED && imgType != TGA_RLE_TRUE_COLOR && imgType != TGA_RLE_GRAYSCALE)
            return false;
        if (w == 0 || h == 0)
            return false;
        if (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32)
            return false;

        const UINT cmBytes = (colorMapType == 1) ? (UINT)cmLen * ((cmBpp + 7u) / 8u) : 0u;
        const UINT pixOff = 18 + (UINT)idLen + cmBytes;
        if (pixOff >= size)
            return false;

        outW = w;
        outH = h;
        outImgType = imgType;
        outBpp = bpp;
        outDescriptor = desc;
        outPixelOffset = pixOff;
        outColorMap = (colorMapType == 1) ? (data + 18 + idLen) : nullptr;
        outColorMapEntries = cmLen;
        outColorMapBpp = cmBpp;

        if (bpp == 32)
            outFmt = D3DFMT_A8R8G8B8;
        else if (bpp == 24)
            outFmt = D3DFMT_R8G8B8;
        else if (bpp == 16 || bpp == 15)
            outFmt = D3DFMT_A1R5G5B5;
        else
            outFmt = (imgType == TGA_GRAYSCALE || imgType == TGA_RLE_GRAYSCALE) ? D3DFMT_L8 : D3DFMT_A8R8G8B8;
        return true;
    }

    uint32_t DecodeTGASample(const uint8_t* p, uint8_t bpp, uint8_t imgType,
                             const uint8_t* colorMap, UINT colorMapEntries, uint8_t colorMapBpp)
    {
        if (imgType == TGA_COLOR_MAPPED || imgType == TGA_RLE_COLOR_MAPPED)
        {
            const uint8_t idx = p[0];
            if (colorMap != nullptr && idx < colorMapEntries)
            {
                const UINT stride = (colorMapBpp + 7u) / 8u;
                return DecodeTGASample(colorMap + (size_t)idx * stride, colorMapBpp, TGA_TRUE_COLOR, nullptr, 0, 0);
            }
            return PackARGB(255, idx, idx, idx);
        }
        if (imgType == TGA_GRAYSCALE || imgType == TGA_RLE_GRAYSCALE)
            return PackARGB(255, p[0], p[0], p[0]);
        if (bpp == 32)
            return PackARGB(p[3], p[2], p[1], p[0]);
        if (bpp == 24)
            return PackARGB(255, p[2], p[1], p[0]);
        if (bpp == 16 || bpp == 15)
        {
            const uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
            const uint8_t a = (bpp == 16 && (v & 0x8000) == 0) ? 0u : 255u;
            return PackARGB(a, Expand5((v >> 10) & 0x1F), Expand5((v >> 5) & 0x1F), Expand5(v & 0x1F));
        }
        return PackARGB(255, p[0], p[0], p[0]);
    }

    bool DecodeTGAToARGB(const uint8_t* data, UINT size, UINT& outW, UINT& outH,
                         std::vector<uint32_t>& outARGB)
    {
        D3DFORMAT fmt = D3DFMT_UNKNOWN;
        uint8_t imgType = 0, bpp = 0, desc = 0, cmBpp = 0;
        UINT pixOff = 0, cmEntries = 0;
        const uint8_t* colorMap = nullptr;
        if (!ParseTGAHeader(data, size, outW, outH, fmt, imgType, bpp, desc, pixOff, colorMap, cmEntries, cmBpp))
            return false;

        const UINT pixelBytes = (bpp + 7u) / 8u;
        const size_t totalPixels = (size_t)outW * (size_t)outH;
        std::vector<uint32_t> linear(totalPixels, 0u);

        const uint8_t* cur = data + pixOff;
        const uint8_t* end = data + size;
        const bool rle = (imgType >= TGA_RLE_COLOR_MAPPED);

        if (!rle)
        {
            if ((size_t)(end - cur) < totalPixels * pixelBytes)
                return false;
            for (size_t i = 0; i < totalPixels; ++i)
            {
                linear[i] = DecodeTGASample(cur, bpp, imgType, colorMap, cmEntries, cmBpp);
                cur += pixelBytes;
            }
        }
        else
        {
            size_t written = 0;
            while (written < totalPixels && cur < end)
            {
                const uint8_t header = *cur++;
                const UINT count = (header & 0x7Fu) + 1u;
                if ((header & 0x80) != 0)
                {
                    if ((size_t)(end - cur) < pixelBytes)
                        break;
                    const uint32_t val = DecodeTGASample(cur, bpp, imgType, colorMap, cmEntries, cmBpp);
                    cur += pixelBytes;
                    for (UINT k = 0; k < count && written < totalPixels; ++k)
                        linear[written++] = val;
                }
                else
                {
                    for (UINT k = 0; k < count && written < totalPixels; ++k)
                    {
                        if ((size_t)(end - cur) < pixelBytes)
                            break;
                        linear[written++] = DecodeTGASample(cur, bpp, imgType, colorMap, cmEntries, cmBpp);
                        cur += pixelBytes;
                    }
                }
            }
        }

        const bool topOrigin = (desc & TGA_DESC_TOP_ORIGIN) != 0;
        outARGB.resize(totalPixels);
        for (UINT y = 0; y < outH; ++y)
        {
            const UINT srcY = topOrigin ? y : (outH - 1 - y);
            std::memcpy(outARGB.data() + (size_t)y * outW, linear.data() + (size_t)srcY * outW, (size_t)outW * 4);
        }
        return true;
    }

    // =========================================================================
    // WIC helper (BMP / PNG / JPG / GIF / TIFF decoding & PNG/JPG encoding)
    // =========================================================================
    struct WicInit
    {
        bool needUninit = false;
        IWICImagingFactory* factory = nullptr;

        WicInit()
        {
            const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            needUninit = (coHr == S_OK || coHr == S_FALSE);
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(&factory));
        }

        ~WicInit()
        {
            if (factory != nullptr)
                factory->Release();
            if (needUninit)
                CoUninitialize();
        }
    };

    D3DXIMAGE_FILEFORMAT WicContainerToIff(const GUID& container)
    {
        if (IsEqualGUID(container, GUID_ContainerFormatBmp)) return D3DXIFF_BMP;
        if (IsEqualGUID(container, GUID_ContainerFormatJpeg)) return D3DXIFF_JPG;
        if (IsEqualGUID(container, GUID_ContainerFormatPng)) return D3DXIFF_PNG;
        return D3DXIFF_BMP;
    }

    bool DecodeWicImageInfo(const void* srcData, UINT srcSize, _D3DXIMAGE_INFO* info)
    {
        WicInit wic;
        if (wic.factory == nullptr)
            return false;

        IWICStream* stream = nullptr;
        if (FAILED(wic.factory->CreateStream(&stream)))
            return false;
        HRESULT hr = stream->InitializeFromMemory((BYTE*)srcData, srcSize);
        IWICBitmapDecoder* decoder = nullptr;
        if (SUCCEEDED(hr))
            hr = wic.factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        IWICBitmapFrameDecode* frame = nullptr;
        if (SUCCEEDED(hr))
            hr = decoder->GetFrame(0, &frame);
        if (SUCCEEDED(hr))
        {
            UINT w = 0, h = 0;
            GUID container = {};
            frame->GetSize(&w, &h);
            decoder->GetContainerFormat(&container);
            info->Width = w;
            info->Height = h;
            info->Depth = 1;
            info->MipLevels = 1;
            info->Format = D3DFMT_A8R8G8B8;
            info->ResourceType = D3DRTYPE_TEXTURE;
            info->ImageFileFormat = WicContainerToIff(container);
        }
        if (frame != nullptr) frame->Release();
        if (decoder != nullptr) decoder->Release();
        stream->Release();
        return SUCCEEDED(hr);
    }

    bool DecodeWicToARGB(const void* srcData, UINT srcSize, UINT& outW, UINT& outH,
                         std::vector<uint32_t>& outARGB, D3DXIMAGE_FILEFORMAT* outIff = nullptr)
    {
        WicInit wic;
        if (wic.factory == nullptr)
            return false;

        IWICStream* stream = nullptr;
        if (FAILED(wic.factory->CreateStream(&stream)))
            return false;
        HRESULT hr = stream->InitializeFromMemory((BYTE*)srcData, srcSize);
        IWICBitmapDecoder* decoder = nullptr;
        if (SUCCEEDED(hr))
            hr = wic.factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        IWICBitmapFrameDecode* frame = nullptr;
        if (SUCCEEDED(hr))
            hr = decoder->GetFrame(0, &frame);
        IWICFormatConverter* conv = nullptr;
        if (SUCCEEDED(hr))
            hr = wic.factory->CreateFormatConverter(&conv);
        if (SUCCEEDED(hr))
            hr = conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                  nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr))
        {
            UINT w = 0, h = 0;
            frame->GetSize(&w, &h);
            outW = w;
            outH = h;
            outARGB.resize((size_t)w * (size_t)h);
            hr = conv->CopyPixels(nullptr, w * 4, w * h * 4, (BYTE*)outARGB.data());
            if (SUCCEEDED(hr) && outIff != nullptr)
            {
                GUID container = {};
                decoder->GetContainerFormat(&container);
                *outIff = WicContainerToIff(container);
            }
        }
        if (conv != nullptr) conv->Release();
        if (frame != nullptr) frame->Release();
        if (decoder != nullptr) decoder->Release();
        stream->Release();
        return SUCCEEDED(hr);
    }

    bool IsDDSBuffer(const void* srcData, UINT srcSize)
    {
        if (srcData == nullptr || srcSize < 4 + sizeof(DDSHeader))
            return false;
        uint32_t magic = 0;
        std::memcpy(&magic, srcData, sizeof(magic));
        if (magic != DDS_MAGIC)
            return false;
        DDSHeader hdr;
        std::memcpy(&hdr, (const uint8_t*)srcData + 4, sizeof(hdr));
        return hdr.size == sizeof(DDSHeader) && hdr.width > 0 && hdr.height > 0;
    }

    bool CheckDeviceFormatSupported(IDirect3DDevice9* device, D3DFORMAT format, D3DRESOURCETYPE rType)
    {
        IDirect3D9* d3d = nullptr;
        if (FAILED(device->GetDirect3D(&d3d)) || d3d == nullptr)
            return false;
        D3DDEVICE_CREATION_PARAMETERS cp = {};
        D3DDISPLAYMODE mode = {};
        bool ok = false;
        if (SUCCEEDED(device->GetCreationParameters(&cp)) &&
            SUCCEEDED(d3d->GetAdapterDisplayMode(cp.AdapterOrdinal, &mode)))
        {
            ok = SUCCEEDED(d3d->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, mode.Format,
                                                   0, rType, format));
        }
        d3d->Release();
        return ok;
    }

    HRESULT SaveWicFile(LPCSTR fileName, const GUID& containerFormat,
                        const uint32_t* bgra, UINT width, UINT height)
    {
        WicInit wic;
        if (wic.factory == nullptr)
            return E_FAIL;

        int wideLen = MultiByteToWideChar(CP_ACP, 0, fileName, -1, nullptr, 0);
        if (wideLen <= 0)
            return E_INVALIDARG;
        std::vector<wchar_t> widePath((size_t)wideLen);
        MultiByteToWideChar(CP_ACP, 0, fileName, -1, widePath.data(), wideLen);

        IWICStream* stream = nullptr;
        HRESULT hr = wic.factory->CreateStream(&stream);
        if (SUCCEEDED(hr))
            hr = stream->InitializeFromFilename(widePath.data(), GENERIC_WRITE);
        IWICBitmapEncoder* encoder = nullptr;
        if (SUCCEEDED(hr))
            hr = wic.factory->CreateEncoder(containerFormat, nullptr, &encoder);
        if (SUCCEEDED(hr))
            hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
        IWICBitmapFrameEncode* frame = nullptr;
        if (SUCCEEDED(hr))
            hr = encoder->CreateNewFrame(&frame, nullptr);
        if (SUCCEEDED(hr))
            hr = frame->Initialize(nullptr);
        if (SUCCEEDED(hr))
            hr = frame->SetSize(width, height);
        WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
        if (SUCCEEDED(hr))
            hr = frame->SetPixelFormat(&pixFmt);
        if (SUCCEEDED(hr))
            hr = frame->WritePixels(height, width * 4, width * height * 4, (BYTE*)bgra);
        if (SUCCEEDED(hr))
            hr = frame->Commit();
        if (SUCCEEDED(hr))
            hr = encoder->Commit();

        if (frame != nullptr) frame->Release();
        if (encoder != nullptr) encoder->Release();
        if (stream != nullptr) stream->Release();
        return hr;
    }

    HRESULT SaveBmpFile(LPCSTR fileName, const uint32_t* bgra, UINT width, UINT height)
    {
        FILE* fp = std::fopen(fileName, "wb");
        if (fp == nullptr)
            return E_FAIL;
        const UINT rowBytes = ((width * 3 + 3u) & ~3u);
        const UINT pixelBytes = rowBytes * height;

        BITMAPFILEHEADER bfh = {};
        bfh.bfType = 0x4D42; // "BM"
        bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        bfh.bfSize = bfh.bfOffBits + pixelBytes;

        BITMAPINFOHEADER bih = {};
        bih.biSize = sizeof(BITMAPINFOHEADER);
        bih.biWidth = (LONG)width;
        bih.biHeight = (LONG)height; // bottom-up
        bih.biPlanes = 1;
        bih.biBitCount = 24;
        bih.biCompression = BI_RGB;
        bih.biSizeImage = pixelBytes;

        std::fwrite(&bfh, sizeof(bfh), 1, fp);
        std::fwrite(&bih, sizeof(bih), 1, fp);

        std::vector<uint8_t> row(rowBytes, 0u);
        for (int y = (int)height - 1; y >= 0; --y)
        {
            const uint32_t* src = bgra + (size_t)y * width;
            for (UINT x = 0; x < width; ++x)
            {
                const uint32_t c = src[x];
                row[x * 3 + 0] = (uint8_t)(c);
                row[x * 3 + 1] = (uint8_t)(c >> 8);
                row[x * 3 + 2] = (uint8_t)(c >> 16);
            }
            std::fwrite(row.data(), 1, rowBytes, fp);
        }
        std::fclose(fp);
        return S_OK;
    }

    HRESULT SaveTGAFile(LPCSTR fileName, const uint32_t* bgra, UINT width, UINT height)
    {
        FILE* fp = std::fopen(fileName, "wb");
        if (fp == nullptr)
            return E_FAIL;
        uint8_t header[18] = {};
        header[2] = TGA_TRUE_COLOR;
        header[12] = (uint8_t)(width & 0xFF);
        header[13] = (uint8_t)((width >> 8) & 0xFF);
        header[14] = (uint8_t)(height & 0xFF);
        header[15] = (uint8_t)((height >> 8) & 0xFF);
        header[16] = 32;
        header[17] = 0x28; // top-left origin + 8 alpha bits
        std::fwrite(header, 1, sizeof(header), fp);
        std::fwrite(bgra, 4, (size_t)width * (size_t)height, fp);
        std::fclose(fp);
        return S_OK;
    }

    HRESULT SaveDDSFile(LPCSTR fileName, const uint32_t* bgra, UINT width, UINT height)
    {
        FILE* fp = std::fopen(fileName, "wb");
        if (fp == nullptr)
            return E_FAIL;
        DDSHeader hdr = {};
        hdr.size = sizeof(DDSHeader);
        hdr.flags = RP9_DDSD_CAPS | RP9_DDSD_HEIGHT | RP9_DDSD_WIDTH | RP9_DDSD_PITCH | DDSD_PIXEL_FORMAT;
        hdr.height = height;
        hdr.width = width;
        hdr.pitchOrLinearSize = width * 4;
        hdr.pixelFormat.size = sizeof(DDSPixelFormat);
        hdr.pixelFormat.flags = RP9_DDPF_RGB | DDPF_ALPHA_PIXELS;
        hdr.pixelFormat.rgbBitCount = 32;
        hdr.pixelFormat.rBitMask = 0x00FF0000;
        hdr.pixelFormat.gBitMask = 0x0000FF00;
        hdr.pixelFormat.bBitMask = 0x000000FF;
        hdr.pixelFormat.aBitMask = 0xFF000000;
        hdr.caps = DDS_CAPS_TEXTURE;
        std::fwrite(&DDS_MAGIC, 4, 1, fp);
        std::fwrite(&hdr, sizeof(hdr), 1, fp);
        std::fwrite(bgra, 4, (size_t)width * (size_t)height, fp);
        std::fclose(fp);
        return S_OK;
    }
} // namespace

const char* Rp9HrToString(HRESULT hr)
{
    switch (hr)
    {
    case D3D_OK:                                return "D3D_OK";
    case S_FALSE:                               return "S_FALSE";
    case E_FAIL:                                return "E_FAIL";
    case E_INVALIDARG:                          return "E_INVALIDARG";
    case E_OUTOFMEMORY:                         return "E_OUTOFMEMORY";
    case E_NOINTERFACE:                         return "E_NOINTERFACE";
    case E_POINTER:                             return "E_POINTER";
    case E_NOTIMPL:                             return "E_NOTIMPL";
    case E_ACCESSDENIED:                        return "E_ACCESSDENIED";
    case D3DERR_WRONGTEXTUREFORMAT:             return "D3DERR_WRONGTEXTUREFORMAT";
    case D3DERR_UNSUPPORTEDCOLOROPERATION:      return "D3DERR_UNSUPPORTEDCOLOROPERATION";
    case D3DERR_UNSUPPORTEDCOLORARG:            return "D3DERR_UNSUPPORTEDCOLORARG";
    case D3DERR_UNSUPPORTEDALPHAOPERATION:      return "D3DERR_UNSUPPORTEDALPHAOPERATION";
    case D3DERR_UNSUPPORTEDALPHAARG:            return "D3DERR_UNSUPPORTEDALPHAARG";
    case D3DERR_TOOMANYOPERATIONS:              return "D3DERR_TOOMANYOPERATIONS";
    case D3DERR_CONFLICTINGTEXTUREFILTER:       return "D3DERR_CONFLICTINGTEXTUREFILTER";
    case D3DERR_UNSUPPORTEDFACTORVALUE:         return "D3DERR_UNSUPPORTEDFACTORVALUE";
    case D3DERR_CONFLICTINGRENDERSTATE:         return "D3DERR_CONFLICTINGRENDERSTATE";
    case D3DERR_UNSUPPORTEDTEXTUREFILTER:       return "D3DERR_UNSUPPORTEDTEXTUREFILTER";
    case D3DERR_CONFLICTINGTEXTUREPALETTE:      return "D3DERR_CONFLICTINGTEXTUREPALETTE";
    case D3DERR_DRIVERINTERNALERROR:            return "D3DERR_DRIVERINTERNALERROR";
    case D3DERR_NOTFOUND:                       return "D3DERR_NOTFOUND";
    case D3DERR_MOREDATA:                       return "D3DERR_MOREDATA";
    case D3DERR_DEVICELOST:                     return "D3DERR_DEVICELOST";
    case D3DERR_DEVICENOTRESET:                 return "D3DERR_DEVICENOTRESET";
    case D3DERR_NOTAVAILABLE:                   return "D3DERR_NOTAVAILABLE";
    case D3DERR_OUTOFVIDEOMEMORY:               return "D3DERR_OUTOFVIDEOMEMORY";
    case D3DERR_INVALIDDEVICE:                  return "D3DERR_INVALIDDEVICE";
    case D3DERR_INVALIDCALL:                    return "D3DERR_INVALIDCALL";
    case D3DERR_DRIVERINVALIDCALL:              return "D3DERR_DRIVERINVALIDCALL";
    case D3DERR_WASSTILLDRAWING:                return "D3DERR_WASSTILLDRAWING";
    case D3DOK_NOAUTOGEN:                       return "D3DOK_NOAUTOGEN";
    default:
    {
        static char unknownBuf[32];
        _snprintf(unknownBuf, sizeof(unknownBuf), "HRESULT(0x%08lX)", (unsigned long)hr);
        unknownBuf[sizeof(unknownBuf) - 1] = '\0';
        return unknownBuf;
    }
    }
}

HRESULT Rp9LoadSurfaceFromMemory(IDirect3DSurface9* dstSurface,
                                 const PALETTEENTRY* /*DstPalette*/,
                                 const RECT* dstRect,
                                 LPCVOID srcMemory,
                                 D3DFORMAT srcFormat,
                                 UINT srcPitch,
                                 const PALETTEENTRY* srcPalette,
                                 const RECT* srcRect,
                                 DWORD filter,
                                 D3DCOLOR colorKey)
{
    if (dstSurface == nullptr || srcMemory == nullptr || srcRect == nullptr)
        return D3DERR_INVALIDCALL;

    D3DSURFACE_DESC dstDesc;
    HRESULT hr = dstSurface->GetDesc(&dstDesc);
    if (FAILED(hr))
        return hr;

    RECT effDst = { 0, 0, (LONG)dstDesc.Width, (LONG)dstDesc.Height };
    if (dstRect != nullptr)
        effDst = *dstRect;

    const UINT srcW = (UINT)(srcRect->right - srcRect->left);
    const UINT srcH = (UINT)(srcRect->bottom - srcRect->top);
    const UINT dstW = (UINT)(effDst.right - effDst.left);
    const UINT dstH = (UINT)(effDst.bottom - effDst.top);
    if (srcW == 0 || srcH == 0 || dstW == 0 || dstH == 0)
        return D3DERR_INVALIDCALL;

    D3DLOCKED_RECT locked;
    hr = dstSurface->LockRect(&locked, (dstRect != nullptr) ? &effDst : nullptr, 0);
    if (FAILED(hr))
        return hr;

    const uint8_t* srcBase = (const uint8_t*)srcMemory;
    uint8_t* dstBase = (uint8_t*)locked.pBits;

    // Fast path: identical format and identical dimensions, no color key
    if (srcFormat == dstDesc.Format && srcW == dstW && srcH == dstH && colorKey == 0)
    {
        if (IsDxtFormat(srcFormat))
        {
            const UINT rowBytes = ComputeSurfacePitch(srcFormat, srcW);
            const UINT rows = ComputeSurfaceRows(srcFormat, srcH);
            const uint8_t* s = srcBase + ((size_t)(srcRect->top / 4) * srcPitch) +
                               ((size_t)(srcRect->left / 4) * DxtBlockBytes(srcFormat));
            for (UINT r = 0; r < rows; ++r)
                std::memcpy(dstBase + (size_t)r * locked.Pitch, s + (size_t)r * srcPitch, rowBytes);
        }
        else
        {
            const UINT bpp = UncompressedBytesPerPixel(srcFormat);
            if (bpp == 0)
            {
                dstSurface->UnlockRect();
                return D3DERR_INVALIDCALL;
            }
            const UINT rowBytes = srcW * bpp;
            const uint8_t* s = srcBase + (size_t)srcRect->top * srcPitch + (size_t)srcRect->left * bpp;
            for (UINT y = 0; y < srcH; ++y)
                std::memcpy(dstBase + (size_t)y * locked.Pitch, s + (size_t)y * srcPitch, rowBytes);
        }
        dstSurface->UnlockRect();
        return D3D_OK;
    }

    // Cannot encode uncompressed source into a compressed DXT destination on CPU.
    if (IsDxtFormat(dstDesc.Format))
    {
        dstSurface->UnlockRect();
        return E_NOTIMPL;
    }

    const UINT dstBpp = UncompressedBytesPerPixel(dstDesc.Format);
    if (dstBpp == 0)
    {
        dstSurface->UnlockRect();
        return D3DERR_INVALIDCALL;
    }

    // Decode source rect to canonical ARGB8888
    std::vector<uint32_t> srcARGB;
    if (IsDxtFormat(srcFormat))
    {
        const uint8_t* s = srcBase + ((size_t)(srcRect->top / 4) * srcPitch) +
                           ((size_t)(srcRect->left / 4) * DxtBlockBytes(srcFormat));
        DecompressDxtToARGB(s, srcPitch, srcFormat, srcW, srcH, srcARGB);
    }
    else
    {
        const UINT srcBpp = UncompressedBytesPerPixel(srcFormat);
        if (srcBpp == 0)
        {
            dstSurface->UnlockRect();
            return D3DERR_INVALIDCALL;
        }
        srcARGB.resize((size_t)srcW * (size_t)srcH);
        for (UINT y = 0; y < srcH; ++y)
        {
            const uint8_t* row = srcBase + (size_t)(srcRect->top + (LONG)y) * srcPitch +
                                 (size_t)srcRect->left * srcBpp;
            uint32_t* out = srcARGB.data() + (size_t)y * srcW;
            for (UINT x = 0; x < srcW; ++x)
            {
                uint32_t c = ReadPixelARGB(row + (size_t)x * srcBpp, srcFormat, srcPalette);
                if (colorKey != 0 && (c & 0x00FFFFFF) == (colorKey & 0x00FFFFFF))
                    c = 0;
                out[x] = c;
            }
        }
    }

    std::vector<uint32_t> resampled;
    const uint32_t* finalPixels = srcARGB.data();
    if (srcW != dstW || srcH != dstH)
    {
        ResampleARGB(srcARGB.data(), srcW, srcH, resampled, dstW, dstH, filter);
        finalPixels = resampled.data();
    }

    for (UINT y = 0; y < dstH; ++y)
    {
        uint8_t* dstRow = dstBase + (size_t)y * locked.Pitch;
        const uint32_t* srcRow = finalPixels + (size_t)y * dstW;
        for (UINT x = 0; x < dstW; ++x)
            WritePixelARGB(dstRow + (size_t)x * dstBpp, dstDesc.Format, srcRow[x]);
    }

    dstSurface->UnlockRect();
    return D3D_OK;
}

HRESULT Rp9LoadSurfaceFromSurface(IDirect3DSurface9* dstSurface,
                                  const PALETTEENTRY* dstPalette,
                                  const RECT* dstRect,
                                  IDirect3DSurface9* srcSurface,
                                  const PALETTEENTRY* srcPalette,
                                  const RECT* srcRect,
                                  DWORD filter,
                                  D3DCOLOR colorKey)
{
    if (dstSurface == nullptr || srcSurface == nullptr)
        return D3DERR_INVALIDCALL;

    D3DSURFACE_DESC srcDesc;
    HRESULT hr = srcSurface->GetDesc(&srcDesc);
    if (FAILED(hr))
        return hr;

    RECT effSrc = { 0, 0, (LONG)srcDesc.Width, (LONG)srcDesc.Height };
    if (srcRect != nullptr)
        effSrc = *srcRect;

    D3DLOCKED_RECT srcLock;
    hr = srcSurface->LockRect(&srcLock, &effSrc, D3DLOCK_READONLY);
    if (FAILED(hr))
        return hr;

    // EffSrc is locked directly, so SrcLock.pBits starts at (0,0) of EffSrc.
    RECT localSrc = { 0, 0, effSrc.right - effSrc.left, effSrc.bottom - effSrc.top };
    hr = Rp9LoadSurfaceFromMemory(dstSurface, dstPalette, dstRect,
                                  srcLock.pBits, srcDesc.Format, (UINT)srcLock.Pitch,
                                  srcPalette, &localSrc, filter, colorKey);
    srcSurface->UnlockRect();
    return hr;
}

HRESULT Rp9GetImageInfoFromMemory(LPCVOID srcData, UINT srcDataSize, _D3DXIMAGE_INFO* info)
{
    if (srcData == nullptr || srcDataSize == 0 || info == nullptr)
        return D3DERR_INVALIDCALL;

    if (IsDDSBuffer(srcData, srcDataSize))
    {
        DDSHeader hdr;
        std::memcpy(&hdr, (const uint8_t*)srcData + 4, sizeof(hdr));
        const D3DFORMAT fmt = DDSPixelFormatToD3d(hdr.pixelFormat);
        if (fmt == D3DFMT_UNKNOWN)
            return E_FAIL;
        info->Width = hdr.width;
        info->Height = hdr.height;
        info->Depth = (hdr.caps2 & DDS_CAPS2_VOLUME) ? std::max<UINT>(1u, hdr.depth) : 1;
        info->MipLevels = std::max<UINT>(1u, hdr.mipMapCount);
        info->Format = fmt;
        if ((hdr.caps2 & DDS_CAPS2_CUBEMAP) != 0)
            info->ResourceType = D3DRTYPE_CUBETEXTURE;
        else if ((hdr.caps2 & DDS_CAPS2_VOLUME) != 0)
            info->ResourceType = D3DRTYPE_VOLUMETEXTURE;
        else
            info->ResourceType = D3DRTYPE_TEXTURE;
        info->ImageFileFormat = D3DXIFF_DDS;
        return D3D_OK;
    }

    // Try WIC first (handles BMP, PNG, JPG, GIF, TIFF cleanly by magic header)
    if (DecodeWicImageInfo(srcData, srcDataSize, info))
        return D3D_OK;

    // Fallback: TGA (has no leading magic bytes)
    UINT w = 0, h = 0, pixOff = 0, cmEntries = 0;
    D3DFORMAT fmt = D3DFMT_UNKNOWN;
    uint8_t imgType = 0, bpp = 0, desc = 0, cmBpp = 0;
    const uint8_t* colorMap = nullptr;
    if (!ParseTGAHeader((const uint8_t*)srcData, srcDataSize, w, h, fmt, imgType, bpp, desc,
                       pixOff, colorMap, cmEntries, cmBpp))
        return E_FAIL;

    info->Width = w;
    info->Height = h;
    info->Depth = 1;
    info->MipLevels = 1;
    info->Format = fmt;
    info->ResourceType = D3DRTYPE_TEXTURE;
    info->ImageFileFormat = D3DXIFF_TGA;
    return D3D_OK;

}

HRESULT Rp9LoadSurfaceFromFileInMemory(IDirect3DSurface9* dstSurface,
                                       const PALETTEENTRY* dstPalette,
                                       const RECT* dstRect,
                                       LPCVOID srcData,
                                       UINT srcDataSize,
                                       const RECT* srcRect,
                                       DWORD filter,
                                       D3DCOLOR colorKey,
                                       _D3DXIMAGE_INFO* srcInfo)
{
    if (dstSurface == nullptr || srcData == nullptr || srcDataSize == 0)
        return D3DERR_INVALIDCALL;

    if (IsDDSBuffer(srcData, srcDataSize))
    {
        DDSHeader hdr;
        std::memcpy(&hdr, (const uint8_t*)srcData + 4, sizeof(hdr));
        const D3DFORMAT fmt = DDSPixelFormatToD3d(hdr.pixelFormat);
        if (fmt == D3DFMT_UNKNOWN)
            return E_FAIL;
        const UINT pitch = ComputeSurfacePitch(fmt, hdr.width);
        const UINT needed = ComputeSurfaceByteSize(fmt, hdr.width, hdr.height);
        if (4 + sizeof(DDSHeader) + needed > srcDataSize)
            return E_FAIL;

        if (srcInfo != nullptr)
            Rp9GetImageInfoFromMemory(srcData, srcDataSize, srcInfo);

        RECT fullRect = { 0, 0, (LONG)hdr.width, (LONG)hdr.height };
        return Rp9LoadSurfaceFromMemory(dstSurface, dstPalette, dstRect,
                                        (const uint8_t*)srcData + 4 + sizeof(DDSHeader),
                                        fmt, pitch, nullptr,
                                        (srcRect != nullptr) ? srcRect : &fullRect,
                                        filter, colorKey);
    }

    UINT w = 0, h = 0;
    std::vector<uint32_t> argb;
    D3DXIMAGE_FILEFORMAT iff = D3DXIFF_BMP;
    bool decoded = DecodeWicToARGB(srcData, srcDataSize, w, h, argb, &iff);
    if (!decoded)
    {
        decoded = DecodeTGAToARGB((const uint8_t*)srcData, srcDataSize, w, h, argb);
        iff = D3DXIFF_TGA;
    }
    if (!decoded)
        return E_FAIL;

    if (srcInfo != nullptr)
    {
        srcInfo->Width = w;
        srcInfo->Height = h;
        srcInfo->Depth = 1;
        srcInfo->MipLevels = 1;
        srcInfo->Format = D3DFMT_A8R8G8B8;
        srcInfo->ResourceType = D3DRTYPE_TEXTURE;
        srcInfo->ImageFileFormat = iff;
    }

    RECT fullRect = { 0, 0, (LONG)w, (LONG)h };
    return Rp9LoadSurfaceFromMemory(dstSurface, dstPalette, dstRect,
                                    argb.data(), D3DFMT_A8R8G8B8, w * 4, nullptr,
                                    (srcRect != nullptr) ? srcRect : &fullRect,
                                    filter, colorKey);
}

HRESULT Rp9CreateTextureFromFileInMemory(IDirect3DDevice9* device,
                                         LPCVOID srcData,
                                         UINT srcDataSize,
                                         IDirect3DTexture9** outTexture)
{
    if (device == nullptr || srcData == nullptr || srcDataSize == 0 || outTexture == nullptr)
        return D3DERR_INVALIDCALL;
    *outTexture = nullptr;

    if (IsDDSBuffer(srcData, srcDataSize))
    {
        DDSHeader hdr;
        std::memcpy(&hdr, (const uint8_t*)srcData + 4, sizeof(hdr));
        const D3DFORMAT srcFmt = DDSPixelFormatToD3d(hdr.pixelFormat);
        if (srcFmt == D3DFMT_UNKNOWN)
            return E_FAIL;

        const D3DFORMAT dstFmt = CheckDeviceFormatSupported(device, srcFmt, D3DRTYPE_TEXTURE)
                                     ? srcFmt
                                     : D3DFMT_A8R8G8B8;
        const UINT mips = std::max<UINT>(1u, hdr.mipMapCount);

        IDirect3DTexture9* tex = nullptr;
        HRESULT hr = device->CreateTexture(hdr.width, hdr.height, mips, 0, dstFmt,
                                           D3DPOOL_MANAGED, &tex, nullptr);
        if (FAILED(hr))
            return hr;

        const uint8_t* cur = (const uint8_t*)srcData + 4 + sizeof(DDSHeader);
        const uint8_t* end = (const uint8_t*)srcData + srcDataSize;
        UINT w = hdr.width;
        UINT h = hdr.height;
        const UINT createdLevels = tex->GetLevelCount();
        for (UINT level = 0; level < createdLevels && level < mips; ++level)
        {
            const UINT pitch = ComputeSurfacePitch(srcFmt, w);
            const UINT bytes = ComputeSurfaceByteSize(srcFmt, w, h);
            if (cur + bytes > end)
                break;

            IDirect3DSurface9* surf = nullptr;
            hr = tex->GetSurfaceLevel(level, &surf);
            if (SUCCEEDED(hr))
            {
                RECT r = { 0, 0, (LONG)w, (LONG)h };
                hr = Rp9LoadSurfaceFromMemory(surf, nullptr, nullptr, cur, srcFmt, pitch,
                                              nullptr, &r, D3DX_FILTER_NONE, 0);
                surf->Release();
            }
            if (FAILED(hr))
            {
                tex->Release();
                return hr;
            }
            cur += bytes;
            w = std::max<UINT>(1u, w >> 1);
            h = std::max<UINT>(1u, h >> 1);
        }

        *outTexture = tex;
        return D3D_OK;
    }

    // Non-DDS (WIC BMP/PNG/JPG or TGA)
    UINT w = 0, h = 0;
    std::vector<uint32_t> argb;
    if (!DecodeWicToARGB(srcData, srcDataSize, w, h, argb) &&
        !DecodeTGAToARGB((const uint8_t*)srcData, srcDataSize, w, h, argb))
        return E_FAIL;

    IDirect3DTexture9* tex = nullptr;
    HRESULT hr = device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr);
    if (FAILED(hr))
        return hr;

    IDirect3DSurface9* surf = nullptr;
    hr = tex->GetSurfaceLevel(0, &surf);
    if (SUCCEEDED(hr))
    {
        RECT r = { 0, 0, (LONG)w, (LONG)h };
        hr = Rp9LoadSurfaceFromMemory(surf, nullptr, nullptr, argb.data(),
                                      D3DFMT_A8R8G8B8, w * 4, nullptr, &r, D3DX_FILTER_NONE, 0);
        surf->Release();
    }
    if (FAILED(hr))
    {
        tex->Release();
        return hr;
    }

    *outTexture = tex;
    return D3D_OK;
}

HRESULT Rp9CreateCubeTextureFromFileInMemory(IDirect3DDevice9* device,
                                             LPCVOID srcData,
                                             UINT srcDataSize,
                                             IDirect3DCubeTexture9** outCube)
{
    if (device == nullptr || srcData == nullptr || srcDataSize == 0 || outCube == nullptr)
        return D3DERR_INVALIDCALL;
    *outCube = nullptr;

    if (!IsDDSBuffer(srcData, srcDataSize))
        return E_FAIL;

    DDSHeader hdr;
    std::memcpy(&hdr, (const uint8_t*)srcData + 4, sizeof(hdr));
    if ((hdr.caps2 & DDS_CAPS2_CUBEMAP) == 0 || hdr.width != hdr.height)
        return E_FAIL;

    const D3DFORMAT srcFmt = DDSPixelFormatToD3d(hdr.pixelFormat);
    if (srcFmt == D3DFMT_UNKNOWN)
        return E_FAIL;

    const D3DFORMAT dstFmt = CheckDeviceFormatSupported(device, srcFmt, D3DRTYPE_CUBETEXTURE)
                                 ? srcFmt
                                 : D3DFMT_A8R8G8B8;
    const UINT mips = std::max<UINT>(1u, hdr.mipMapCount);

    IDirect3DCubeTexture9* cube = nullptr;
    HRESULT hr = device->CreateCubeTexture(hdr.width, mips, 0, dstFmt, D3DPOOL_MANAGED, &cube, nullptr);
    if (FAILED(hr))
        return hr;

    static const uint32_t FACE_FLAGS[6] = {
        DDS_CAPS2_CUBEMAP_POS_X, DDS_CAPS2_CUBEMAP_NEG_X,
        DDS_CAPS2_CUBEMAP_POS_Y, DDS_CAPS2_CUBEMAP_NEG_Y,
        DDS_CAPS2_CUBEMAP_POS_Z, DDS_CAPS2_CUBEMAP_NEG_Z
    };
    static const D3DCUBEMAP_FACES D3D_FACES[6] = {
        D3DCUBEMAP_FACE_POSITIVE_X, D3DCUBEMAP_FACE_NEGATIVE_X,
        D3DCUBEMAP_FACE_POSITIVE_Y, D3DCUBEMAP_FACE_NEGATIVE_Y,
        D3DCUBEMAP_FACE_POSITIVE_Z, D3DCUBEMAP_FACE_NEGATIVE_Z
    };

    const uint8_t* cur = (const uint8_t*)srcData + 4 + sizeof(DDSHeader);
    const uint8_t* end = (const uint8_t*)srcData + srcDataSize;
    const UINT createdLevels = cube->GetLevelCount();

    for (int f = 0; f < 6; ++f)
    {
        if ((hdr.caps2 & FACE_FLAGS[f]) == 0)
            continue;
        UINT dim = hdr.width;
        for (UINT level = 0; level < mips; ++level)
        {
            const UINT pitch = ComputeSurfacePitch(srcFmt, dim);
            const UINT bytes = ComputeSurfaceByteSize(srcFmt, dim, dim);
            if (cur + bytes > end)
                break;

            if (level < createdLevels)
            {
                IDirect3DSurface9* surf = nullptr;
                hr = cube->GetCubeMapSurface(D3D_FACES[f], level, &surf);
                if (SUCCEEDED(hr))
                {
                    RECT r = { 0, 0, (LONG)dim, (LONG)dim };
                    hr = Rp9LoadSurfaceFromMemory(surf, nullptr, nullptr, cur, srcFmt, pitch,
                                                  nullptr, &r, D3DX_FILTER_NONE, 0);
                    surf->Release();
                }
                if (FAILED(hr))
                {
                    cube->Release();
                    return hr;
                }
            }
            cur += bytes;
            dim = std::max<UINT>(1u, dim >> 1);
        }
    }

    *outCube = cube;
    return D3D_OK;
}

HRESULT Rp9SaveSurfaceToFileA(LPCSTR destFile,
                              D3DXIMAGE_FILEFORMAT destFormat,
                              IDirect3DSurface9* srcSurface,
                              const PALETTEENTRY* srcPalette,
                              const RECT* srcRect)
{
    if (destFile == nullptr || srcSurface == nullptr)
        return D3DERR_INVALIDCALL;

    D3DSURFACE_DESC desc;
    HRESULT hr = srcSurface->GetDesc(&desc);
    if (FAILED(hr))
        return hr;

    RECT r = { 0, 0, (LONG)desc.Width, (LONG)desc.Height };
    if (srcRect != nullptr)
    {
        r.left   = std::max<LONG>(0, std::min<LONG>((LONG)desc.Width, srcRect->left));
        r.top    = std::max<LONG>(0, std::min<LONG>((LONG)desc.Height, srcRect->top));
        r.right  = std::max<LONG>(r.left, std::min<LONG>((LONG)desc.Width, srcRect->right));
        r.bottom = std::max<LONG>(r.top, std::min<LONG>((LONG)desc.Height, srcRect->bottom));
    }
    const UINT w = (UINT)(r.right - r.left);
    const UINT h = (UINT)(r.bottom - r.top);
    if (w == 0 || h == 0)
        return D3DERR_INVALIDCALL;

    D3DLOCKED_RECT locked;
    hr = srcSurface->LockRect(&locked, &r, D3DLOCK_READONLY);
    if (FAILED(hr))
        return hr;

    std::vector<uint32_t> bgra((size_t)w * (size_t)h);
    const UINT bpp = UncompressedBytesPerPixel(desc.Format);
    if (bpp == 0)
    {
        srcSurface->UnlockRect();
        return D3DERR_INVALIDCALL;
    }

    for (UINT y = 0; y < h; ++y)
    {
        const uint8_t* row = (const uint8_t*)locked.pBits + (size_t)y * locked.Pitch;
        uint32_t* out = bgra.data() + (size_t)y * w;
        for (UINT x = 0; x < w; ++x)
            out[x] = ReadPixelARGB(row + (size_t)x * bpp, desc.Format, srcPalette);
    }
    srcSurface->UnlockRect();

    switch (destFormat)
    {
    case D3DXIFF_BMP:
    case D3DXIFF_DIB:
        return SaveBmpFile(destFile, bgra.data(), w, h);
    case D3DXIFF_TGA:
        return SaveTGAFile(destFile, bgra.data(), w, h);
    case D3DXIFF_DDS:
        return SaveDDSFile(destFile, bgra.data(), w, h);
    case D3DXIFF_PNG:
        return SaveWicFile(destFile, GUID_ContainerFormatPng, bgra.data(), w, h);
    case D3DXIFF_JPG:
        return SaveWicFile(destFile, GUID_ContainerFormatJpeg, bgra.data(), w, h);
    default:
        return SaveBmpFile(destFile, bgra.data(), w, h);
    }
}
