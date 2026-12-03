// The full-screen picture: loading a BMP or TGA into a BigImage, drawing it tiled over the
// screen, and the widescreen alignment.
//
// The classes are declared in Image.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "Image.h"

#include "Core/DataConfigProgress.h" // GetIntroConfigState: tgaPath DAT_0067c18c
#include "Core/Globals.h"             // g_Display.m_DataPath DAT_00679e0c
#include "Core/RenderMgr.h"           // g_RenderSurfaceWidth/Height
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Common/Graphics/PixelFormat.h"
#include "Common/Graphics/ScreenQuadState.h"    // ScreenQuadDrawBigImageTile (FUN_00404720)
#include "Common/Graphics/OpenGL.h"     // Win3DSetOrtho2D (FUN_004225e0)

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "XImage/XImage.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <new>
#include <string>

static_assert(sizeof(void*) != 4 || offsetof(CUIImage, m_BigImage) == 0x14, "Image +0x14 BigImage");

namespace
{
    // The TGA header's image type (byte 2, low three bits).
    constexpr unsigned char TGA_COLOUR_MAPPED = 1;
    constexpr unsigned char TGA_GREYSCALE = 3;

    char const g_IntroCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp"; // 0x005e2724
    char const g_BigImageFailed[] = "Failed to create a BigImage from an image source!\n"; // 0x005e2754

    // The render-state saver FUN_00565a10 builds seven of; its destructor FUN_00405840 puts the
    // saved value back. Destroyed in reverse order, as the EH states 6..0 unwind them.
    struct ImageRenderStateSave
    {
        ImageRenderStateSave(int newState, int value)
        {
            pipeline = DALib::g_Pipeline;
            state = newState;
            pipeline->GetRenderState((D3DRENDERSTATETYPE)state, &saved);
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, value);
        }
        ~ImageRenderStateSave()
        {
            // FUN_00405840.
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, saved);
        }

        IRenderPipeline* pipeline;
        int state;
        int saved;

    private:
        ImageRenderStateSave(ImageRenderStateSave const&) = delete;
        ImageRenderStateSave& operator=(ImageRenderStateSave const&) = delete;
    };

    // {D3DTEXTURESTAGESTATETYPE, value} pairs, zero-terminated: .rdata 0x005e2558 (stage 0) and
    // 0x005e2590 (stage 1).
    struct TextureStageSetting
    {
        int type;
        int value;
    };
    TextureStageSetting const g_ImageStage0[] = {
        {1, 4}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {0, 0}};
    TextureStageSetting const g_ImageStage1[] = {
        {1, 1}, {2, 2}, {3, 1}, {4, 1}, {5, 2}, {6, 1}, {0, 0}};

    // The mapped-file object FUN_00565490 keeps on its stack: FUN_00575570 is its IFileSystem
    // AddRef copy, FUN_005658d0 Open, FUN_005659b0 Close, FUN_00565830 the dtor the EH unwind
    // runs.
    struct ImageMappedFile
    {
        explicit ImageMappedFile(IFileSystem* newFs)
        {
            // FUN_00575570 (RET 4).
            m_Fs = newFs;
            if (m_Fs != nullptr)
                m_Fs->AddRef();
            // Mapping (+0x08) is left unwritten: Open stores it before anything reads it, and
            // Close reads it only behind a valid Handle.
            m_Handle = 0xffffffff;
            m_Size = 0;
            m_View = 0;
        }

        ~ImageMappedFile()
        {
            // FUN_00565830: Close's body, then the IFileSystem member's own release (already
            // null by then).
            Close();
            if (m_Fs != nullptr)
            {
                m_Fs->Release();
                m_Fs = nullptr;
            }
        }

        // FUN_005658d0 (thiscall, RET 8): 0 when the file is mapped; -8 open failed, -6 mapping
        // failed, -1 view failed.
        int Open(char const* path, unsigned long findHandle)
        {
            FileSystemDesc desc;
            memset(&desc, 0, offsetof(FileSystemDesc, m_MemBuffer));
            desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
            desc.m_ComponentName = "FileSystem";
            desc.m_Path = path;
            desc.m_Access = GENERIC_READ;
            desc.m_ShareMode = FILE_SHARE_READ;
            desc.m_Creation = OPEN_EXISTING;
            desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
            desc.m_FindHandle = findHandle;
            m_Handle = (unsigned long)m_Fs->OpenByDesc(&desc);
            if (m_Handle == 0xffffffff)
                return -8;
            m_Size = m_Fs->GetSize(m_Handle, 0);
            m_Mapping = (unsigned long)m_Fs->CreateMapping(m_Handle, 0, 2, 0, 0, 0);
            if (m_Mapping == 0xffffffff)
                return -6;
            m_View = (unsigned long)m_Fs->MapFileView(m_Mapping, 4, 0, 0, 0);
            if (m_View != 0)
                return 0;
            return -1;
        }

        // FUN_005659b0.
        void Close()
        {
            if (m_Handle != 0xffffffff)
            {
                if (m_Mapping != 0xffffffff)
                {
                    if (m_View != 0)
                    {
                        m_Fs->UnmapFileView(m_View);
                        m_View = 0;
                    }
                    m_Fs->CloseFile(m_Mapping);
                }
                m_Fs->CloseFile(m_Handle);
                m_Handle = 0xffffffff;
            }
            if (m_Fs != nullptr)
            {
                m_Fs->Release();
                m_Fs = nullptr;
            }
        }

        unsigned long m_Handle;  // +0x00
        unsigned long m_Size;    // +0x04
        unsigned long m_Mapping; // +0x08
        unsigned long m_View;    // +0x0c
        IFileSystem* m_Fs;       // +0x10

    private:
        ImageMappedFile(ImageMappedFile const&) = delete;
        ImageMappedFile& operator=(ImageMappedFile const&) = delete;
    };

    // FUN_005657d0 (thiscall on the TGA header): the pixel depth -- byte +7 (colour-map entry
    // size) for a colour-mapped image, else byte +0x10 -- equal to 32 means 8 alpha bits.
    bool TGAHasAlpha(unsigned char const* header)
    {
        unsigned char const bits = ((header[2] & 7) == TGA_COLOUR_MAPPED) ? header[7] : header[0x10];
        int const alphaBits = (bits == 32) ? 8 : 0;
        return alphaBits > 0;
    }

    // FUN_00565800 (thiscall on the TGA header). The header words are signed.
    int TGAPaletteEntries(unsigned char const* header)
    {
        unsigned char const type = (unsigned char)(header[2] & 7);
        if (type == TGA_COLOUR_MAPPED)
        {
            short length = 0;
            short first = 0;
            memcpy(&length, header + 5, sizeof(length));
            memcpy(&first, header + 3, sizeof(first));
            return (int)length + (int)first;
        }
        if (type == TGA_GREYSCALE)
            return 0x100;
        return 0;
    }

    short TGAShort(unsigned char const* at)
    {
        short value = 0;
        memcpy(&value, at, sizeof(value));
        return value;
    }

    // The bit count FUN_005650f0 inlines over one DIB colour mask.
    unsigned long CountMaskBits(unsigned long mask)
    {
        unsigned long count = 0;
        for (int bit = 0; bit < 0x20; ++bit)
        {
            if ((mask & 1) != 0)
                ++count;
            mask >>= 1;
        }
        return count;
    }
}

IImage::~IImage()
{
    // FUN_00565080: the base vptr store only.
}

CUIImage::CUIImage()
    : m_BigImage(nullptr)
{
}

CUIImage::~CUIImage()
{
    // FUN_00565010: Release, then the member's own release, which finds it null.
    Release();
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

void CUIImage::Release()
{
    // FUN_005650d0.
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

bool CUIImage::Load(char const* path)
{
    // FUN_00565430.
    char const* const dot = strrchr(path, '.');
    if (dot != nullptr)
    {
        char const* const extension = dot + 1;
        if (_stricmp(extension, "bmp") == 0)
            return LoadBmp(path);
        // Retail compares against "tga" too; the result is not read.
        (void)_stricmp(extension, "tga");
    }
    return LoadTGA(path);
}

bool CUIImage::LoadBmp(char const* path)
{
    // FUN_005650f0.
    if (m_BigImage != nullptr)
        return true;

    // Data path, a '\\' unless it is empty or already ends in one, tgaPath, then Path.
    std::string fullPath(g_Display.m_DataPath.CStr());
    if (!fullPath.empty() && fullPath[fullPath.size() - 1] != '\\')
        fullPath.append("\\");
    fullPath.append(GetIntroConfigState()->tgaPath.text);
    fullPath.append(path);

    bool result = false;
    HBITMAP const bitmap = static_cast<HBITMAP>(
        LoadImageA(nullptr, fullPath.c_str(), IMAGE_BITMAP, 0, 0, 0x2010));
    if (bitmap == nullptr)
        return result;

    DIBSECTION dib;
    memset(&dib, 0, sizeof(dib));
    if (GetObjectA(bitmap, sizeof(dib), &dib) == sizeof(dib))
    {
        unsigned long const compression = dib.dsBmih.biCompression;
        unsigned short const bitCount = dib.dsBmih.biBitCount;
        if ((compression == 0 || compression == 3) &&
            (bitCount == 16 || bitCount == 24 || bitCount == 32))
        {
            unsigned long redBits = 8;
            unsigned long greenBits = 8;
            unsigned long blueBits = 8;
            if (compression != 0)
            {
                // BI_BITFIELDS: the widths are the masks' bit counts.
                redBits = CountMaskBits(dib.dsBitfields[0]);
                greenBits = CountMaskBits(dib.dsBitfields[1]);
                blueBits = CountMaskBits(dib.dsBitfields[2]);
            }
            unsigned long imageFormat = 0;
            PixelFormatFind(&imageFormat, bitCount, redBits, greenBits, blueBits, 0);
            unsigned long targetFormat = 0;
            PixelFormatFind(&targetFormat, 32, 8, 8, 8, 0);

            // Descriptor +0x10 is the 32-bit target format, +0x14 the DIB's own (the header
            // calls them srcFormat / dstFormat; ximage uses +0x10 to choose the texture format
            // and +0x14 to step the pixels).
            BigImageDesc desc;
            desc.size = 0x2c;
            desc.name = "BigImage";
            desc.pipeline = DALib::g_Pipeline;
            desc.imageSource = nullptr;
            desc.srcFormat = &targetFormat;
            desc.dstFormat = &imageFormat;
            desc.pixels = dib.dsBm.bmBits;
            desc.width = (unsigned long)dib.dsBm.bmWidth;
            desc.height = (unsigned long)dib.dsBm.bmHeight;
            desc.pitch = (unsigned long)dib.dsBm.bmWidthBytes;
            desc.drawTile = &ScreenQuadDrawBigImageTile;

            Release();
            if (DALib::g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                             reinterpret_cast<void**>(&m_BigImage)) == 0)
            {
                result = true;
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_IntroCpp, 0x1ab, g_BigImageFailed);
                result = false;
            }
        }
    }
    DeleteObject(bitmap);
    return result;
}

bool CUIImage::LoadTGA(char const* path)
{
    // FUN_00565490.
    if (m_BigImage != nullptr)
        return true;

    // A "FileSystem" rooted at tgaPath under DALib::g_Data.
    FileSystemDesc desc;
    memset(&desc, 0, offsetof(FileSystemDesc, m_MemBuffer));
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_ComponentName = "FileSystem";
    desc.m_Path = GetIntroConfigState()->tgaPath.text;
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.m_FindHandle = 0xffffffff;
    IFileSystem* subFs = nullptr;
    if (DALib::g_Data->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                    reinterpret_cast<void**>(&subFs)) != 0)
    {
        // FUN_00526a20 on the holder.
        if (subFs != nullptr)
        {
            subFs->Release();
            subFs = nullptr;
        }
        return false;
    }

    bool result = false;
    {
        ImageMappedFile mapped(subFs);
        if (mapped.Open(path, 0xffffffff) >= 0)
        {
            unsigned char const* const header =
                reinterpret_cast<unsigned char const*>((uintptr_t)mapped.m_View);

            // Seeded with FUN_005b7010(0).
            unsigned long imageFormat = (unsigned long)PixelFormatFromD3D(0);
            unsigned char const type = (unsigned char)(header[2] & 7);
            if (type == TGA_COLOUR_MAPPED && header[1] == 1)
                PixelFormatFind(&imageFormat, 8, 0, 0, 0, 0);
            else if (header[0x10] == 16)
                PixelFormatFind(&imageFormat, 16, 5, 5, 5, 0);
            else if (type == TGA_GREYSCALE)
                PixelFormatFind(&imageFormat, 8, 8, 0, 0, 0);
            else if (TGAHasAlpha(header))
                PixelFormatFind(&imageFormat, 0x20, 8, 8, 8, 8);
            else
                PixelFormatFind(&imageFormat, 0x18, 8, 8, 8, 0);

            // Anything under 32 bits fails.
            unsigned long const bpp = PixelFormatGetDesc((int)imageFormat)->bpp;
            if (bpp >= 0x20)
            {
                // The header width and height are signed.
                long const width = (long)TGAShort(header + 0xc);
                long const height = (long)TGAShort(header + 0xe);
                unsigned long const pitch =
                    ((bpp + 7) >> 3) * (unsigned long)width;
                unsigned long targetFormat = 0;
                PixelFormatFind(&targetFormat, 0x20, 8, 8, 8, 8);

                // The pixels follow the 0x12-byte header, the id field and, for a colour-mapped
                // image, 3 bytes per palette entry.
                unsigned char const* pixels = nullptr;
                if ((header[2] & 7) == TGA_COLOUR_MAPPED)
                    pixels = header + header[0] + 3 * (TGAPaletteEntries(header) + 6);
                else
                    pixels = header + header[0] + 0x12;

                BigImageDesc imageDesc;
                imageDesc.size = 0x2c;
                imageDesc.name = "BigImage";
                imageDesc.pipeline = DALib::g_Pipeline;
                imageDesc.imageSource = nullptr;
                imageDesc.srcFormat = &targetFormat; // +0x10 (see LoadBmp)
                imageDesc.dstFormat = &imageFormat;  // +0x14
                imageDesc.pixels = pixels;
                imageDesc.width = (unsigned long)width;
                imageDesc.height = (unsigned long)height;
                imageDesc.pitch = pitch;
                imageDesc.drawTile = &ScreenQuadDrawBigImageTile;

                Release();
                if (DALib::g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&imageDesc),
                                                 reinterpret_cast<void**>(&m_BigImage)) == 0)
                {
                    result = true;
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_IntroCpp, 0x1ff,
                          g_BigImageFailed);
                }
            }
        }
        // Every exit: FUN_005659b0, then FUN_00526a20 on the (already cleared) +0x10 holder.
        mapped.Close();
    }
    if (subFs != nullptr)
        subFs->Release();
    return result;
}

namespace
{
    int g_ImageWidescreenAlign = 0;
}

void ImageSetWidescreenAlign(int side)
{
    g_ImageWidescreenAlign = side;
}

void CUIImage::Draw()
{
    // FUN_00565a10.
    if (m_BigImage == nullptr)
        return;

    Win3DSetOrtho2D(); // FUN_004225e0

    // D3DRS_CULLMODE none, ZFUNC always, ZWRITEENABLE off, ZENABLE off, SRCBLEND SRCALPHA,
    // DESTBLEND INVSRCALPHA, ALPHABLENDENABLE on.
    ImageRenderStateSave cullMode(0x16, 1);
    ImageRenderStateSave zFunc(0x17, 8);
    ImageRenderStateSave zWrite(0xe, 0);
    ImageRenderStateSave zEnable(7, 0);
    ImageRenderStateSave srcBlend(0x13, 5);
    ImageRenderStateSave destBlend(0x14, 6);
    ImageRenderStateSave alphaBlend(0x1b, 1);

    // The two stage tables are not restored.
    IRenderPipeline* pipeline = DALib::g_Pipeline;
    for (TextureStageSetting const* setting = g_ImageStage0; setting->type != 0; ++setting)
        pipeline->SetTextureStageState(0, setting->type, setting->value);
    pipeline = DALib::g_Pipeline;
    for (TextureStageSetting const* setting = g_ImageStage1; setting->type != 0; ++setting)
        pipeline->SetTextureStageState(1, setting->type, setting->value);

    RECT dest;
    // Port-only Hor+: the 4:3 picture keeps its own aspect instead of stretching -- centred,
    // or against the edge ImageSetWidescreenAlign asked for (the main menu logo). Retail
    // stretches it over the whole surface: left 0, top = height (DAT_00610854), right = width
    // (DAT_00610850), bottom 0.
    LONG const imageWidth = (LONG)(WidescreenEquivalentSurfaceWidth() + 0.5);
    LONG const spare = (LONG)g_RenderSurfaceWidth - imageWidth;
    if (g_ImageWidescreenAlign < 0)
        dest.left = 0;
    else if (g_ImageWidescreenAlign > 0)
        dest.left = spare;
    else
        dest.left = spare / 2;
    dest.top = (LONG)g_RenderSurfaceHeight;
    dest.right = dest.left + imageWidth;
    dest.bottom = 0;
    float const color[3] = {1.0f, 1.0f, 1.0f};
    m_BigImage->SetAlpha(1.0f);
    m_BigImage->SetColor(color);
    m_BigImage->Draw(nullptr, &dest);
}

CUIImage* CreateImage()
{
    // FUN_00565d90: operator new(0x18) (MSVCRT, null on failure).
    return new (std::nothrow) CUIImage();
}
