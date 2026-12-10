// The full-screen picture: loading a BMP or TGA into a BigImage, drawing it tiled over the
// screen, and the widescreen alignment.
//
// The classes are declared in Image.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "Image.h"

#include "Core/DataConfigProgress.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
#include "Render/PixelFormat.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Common/Graphics/OpenGL.h"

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

// Types and helpers local to this file.
namespace
{
    // The TGA header's image type (byte 2, low three bits).
    constexpr unsigned char TGA_COLOUR_MAPPED = 1;
    constexpr unsigned char TGA_GREYSCALE = 3;

    char const g_IntroCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp";
    char const g_BigImageFailed[] = "Failed to create a BigImage from an image source!\n";

    // Sets one render state and puts the saved value back when destroyed. CUIImage::Draw builds
    // seven; they are destroyed in reverse order.
    struct ImageRenderStateSave
    {
        ImageRenderStateSave(int newState, int value)
        {
            Pipeline = DALib::g_Pipeline;
            State = newState;
            Pipeline->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
            Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, value);
        }
        // Retail: 0x00405840
        ~ImageRenderStateSave()
        {
            Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
        }

        IRenderPipeline* Pipeline;
        int State;
        int Saved;

    private:
        ImageRenderStateSave(ImageRenderStateSave const&) = delete;
        ImageRenderStateSave& operator=(ImageRenderStateSave const&) = delete;
    };

    // {D3DTEXTURESTAGESTATETYPE, value} pairs for stage 0 and stage 1, zero-terminated.
    struct TextureStageSetting
    {
        int Type;
        int Value;
    };
    TextureStageSetting const g_ImageStage0[] = {
        {1, 4}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {0, 0}};
    TextureStageSetting const g_ImageStage1[] = {
        {1, 1}, {2, 2}, {3, 1}, {4, 1}, {5, 2}, {6, 1}, {0, 0}};

    // A file mapped into memory through an IFileSystem; CUIImage::LoadTGA keeps one on the
    // stack. The constructor keeps a reference to the file system.
    struct ImageMappedFile
    {
        // Retail: 0x00575570
        explicit ImageMappedFile(IFileSystem* newFs)
        {
            Fs = newFs;
            if (Fs != nullptr)
                Fs->AddRef();
            // Mapping is left unwritten: Open stores it before anything reads it, and Close
            // reads it only behind a valid Handle.
            Handle = 0xffffffff;
            Size = 0;
            View = 0;
        }

        // Retail: 0x00565830
        ~ImageMappedFile()
        {
            // Close's body, then the release of Fs, which is already null by then.
            Close();
            if (Fs != nullptr)
            {
                Fs->Release();
                Fs = nullptr;
            }
        }

        // 0 when the file is mapped; -8 open failed, -6 mapping
        // failed, -1 view failed.
        // Retail: 0x005658d0
        int Open(char const* path, unsigned long findHandle)
        {
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");
            desc.FindHandle = findHandle;
            Handle = (unsigned long)Fs->OpenByDesc(&desc);
            if (Handle == 0xffffffff)
                return -8;
            Size = Fs->GetSize(Handle, 0);
            Mapping = (unsigned long)Fs->CreateMapping(Handle, 0, 2, 0, 0, 0);
            if (Mapping == 0xffffffff)
                return -6;
            View = (unsigned long)Fs->MapFileView(Mapping, 4, 0, 0, 0);
            if (View != 0)
                return 0;
            return -1;
        }

        // Retail: 0x005659b0
        void Close()
        {
            if (Handle != 0xffffffff)
            {
                if (Mapping != 0xffffffff)
                {
                    if (View != 0)
                    {
                        Fs->UnmapFileView(View);
                        View = 0;
                    }
                    Fs->CloseFile(Mapping);
                }
                Fs->CloseFile(Handle);
                Handle = 0xffffffff;
            }
            if (Fs != nullptr)
            {
                Fs->Release();
                Fs = nullptr;
            }
        }

        unsigned long Handle;
        unsigned long Size;
        unsigned long Mapping;
        unsigned long View;
        IFileSystem* Fs;

    private:
        ImageMappedFile(ImageMappedFile const&) = delete;
        ImageMappedFile& operator=(ImageMappedFile const&) = delete;
    };

    // The pixel depth -- header byte 7 (colour-map entry size) for a colour-mapped image, else
    // byte 16 -- equal to 32 means 8 alpha bits.
    // Retail: 0x005657d0
    bool TGAHasAlpha(unsigned char const* header)
    {
        unsigned char const bits = ((header[2] & 7) == TGA_COLOUR_MAPPED) ? header[7] : header[0x10];
        int const alphaBits = (bits == 32) ? 8 : 0;
        return alphaBits > 0;
    }

    // The header words are signed.
    // Retail: 0x00565800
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

    // The number of set bits in one DIB colour mask.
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
} // namespace

// Retail: 0x00565080
IImage::~IImage()
{
}

CUIImage::CUIImage()
    : m_BigImage(nullptr)
{
}

// Retail: 0x00565010
CUIImage::~CUIImage()
{
    // Release, then the member's own release, which finds it null.
    Release();
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

// Retail: 0x005650d0
void CUIImage::Release()
{
    if (m_BigImage != nullptr)
    {
        m_BigImage->Release();
        m_BigImage = nullptr;
    }
}

// Retail: 0x00565430
bool CUIImage::Load(char const* path)
{
    char const* const dot = strrchr(path, '.');
    if (dot != nullptr)
    {
        char const* const extension = dot + 1;
        if (_stricmp(extension, "bmp") == 0)
            return LoadBmp(path);
        // As in the original, it also compares against "tga" and drops the result.
        (void)_stricmp(extension, "tga");
    }
    return LoadTGA(path);
}

// Retail: 0x005650f0
bool CUIImage::LoadBmp(char const* path)
{
    if (m_BigImage != nullptr)
        return true;

    // Data path, a '\\' unless it is empty or already ends in one, tgaPath, then path.
    std::string fullPath(g_Display.DataPath.CStr());
    if (!fullPath.empty() && fullPath[fullPath.size() - 1] != '\\')
        fullPath.append("\\");
    fullPath.append(GetIntroConfigState()->TGAPath.Text);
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

            // SrcFormat is the 32-bit target format and DstFormat the DIB's own: ximage chooses
            // the texture format from SrcFormat and steps the pixels with DstFormat.
            BigImageDesc desc;
            desc.Size = 0x2c;
            desc.InterfaceName = "BigImage";
            desc.Pipeline = DALib::g_Pipeline;
            desc.ImageSource = nullptr;
            desc.SrcFormat = &targetFormat;
            desc.DstFormat = &imageFormat;
            desc.Pixels = dib.dsBm.bmBits;
            desc.Width = (unsigned long)dib.dsBm.bmWidth;
            desc.Height = (unsigned long)dib.dsBm.bmHeight;
            desc.Pitch = (unsigned long)dib.dsBm.bmWidthBytes;
            desc.DrawTile = &ScreenQuadDrawBigImageTile;

            Release();
            if (DALib::g_Dacom->CreateInstance(&desc,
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

// Retail: 0x00565490
bool CUIImage::LoadTGA(char const* path)
{
    if (m_BigImage != nullptr)
        return true;

    // A "FileSystem" rooted at tgaPath under DALib::g_DataFileSystem.
    FileSystemDesc desc;
    desc.Init(GetIntroConfigState()->TGAPath.Text, "FileSystem");
    IFileSystem* subFs = nullptr;
    if (DALib::g_DataFileSystem->CreateInstance(&desc,
                                    reinterpret_cast<void**>(&subFs)) != 0)
    {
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
                reinterpret_cast<unsigned char const*>((uintptr_t)mapped.View);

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
            unsigned long const bpp = PixelFormatGetDesc((int)imageFormat)->Bpp;
            if (bpp >= 0x20)
            {
                // The header width and height are signed.
                long const width = (long)TGAShort(header + 0xc);
                long const height = (long)TGAShort(header + 0xe);
                unsigned long const pitch =
                    ((bpp + 7) >> 3) * (unsigned long)width;
                unsigned long targetFormat = 0;
                PixelFormatFind(&targetFormat, 0x20, 8, 8, 8, 8);

                // The pixels follow the 18-byte header, the id field and, for a colour-mapped
                // image, 3 bytes per palette entry.
                unsigned char const* pixels = nullptr;
                if ((header[2] & 7) == TGA_COLOUR_MAPPED)
                    pixels = header + header[0] + 3 * (TGAPaletteEntries(header) + 6);
                else
                    pixels = header + header[0] + 0x12;

                BigImageDesc imageDesc;
                imageDesc.Size = 0x2c;
                imageDesc.InterfaceName = "BigImage";
                imageDesc.Pipeline = DALib::g_Pipeline;
                imageDesc.ImageSource = nullptr;
                imageDesc.SrcFormat = &targetFormat; // see LoadBmp
                imageDesc.DstFormat = &imageFormat;
                imageDesc.Pixels = pixels;
                imageDesc.Width = (unsigned long)width;
                imageDesc.Height = (unsigned long)height;
                imageDesc.Pitch = pitch;
                imageDesc.DrawTile = &ScreenQuadDrawBigImageTile;

                Release();
                if (DALib::g_Dacom->CreateInstance(&imageDesc,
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
        // Every exit closes the mapping; the destructor then finds Fs already cleared.
        mapped.Close();
    }
    if (subFs != nullptr)
        subFs->Release();
    return result;
}

// Variables local to this file.
namespace
{
    int g_ImageWidescreenAlign = 0;
} // namespace

void ImageSetWidescreenAlign(int side)
{
    g_ImageWidescreenAlign = side;
}

// Retail: 0x00565a10
void CUIImage::Draw()
{
    if (m_BigImage == nullptr)
        return;

    Win3DSetOrtho2D();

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
    for (TextureStageSetting const* setting = g_ImageStage0; setting->Type != 0; ++setting)
        pipeline->SetTextureStageState(0, setting->Type, setting->Value);
    pipeline = DALib::g_Pipeline;
    for (TextureStageSetting const* setting = g_ImageStage1; setting->Type != 0; ++setting)
        pipeline->SetTextureStageState(1, setting->Type, setting->Value);

    RECT dest;
    // Hor+: the 4:3 picture keeps its own aspect instead of stretching -- centred, or against
    // the edge ImageSetWidescreenAlign asked for (the main menu logo). The original stretches
    // it over the whole surface: left 0, top = height, right = width, bottom 0.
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

// Retail: 0x00565d90
CUIImage* CreateImage()
{
    return new (std::nothrow) CUIImage();
}
