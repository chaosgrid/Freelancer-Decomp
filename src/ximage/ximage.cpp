// The BigImage component (IBigImage2): cuts a large raster into texture tiles within the device
// limits and submits each tile to the caller's draw callback. The drawing itself is done by the
// caller.
//
// Intermediate floating-point conversions keep retail's rounding sites.
//
// Retail: ximage.dll, Src\ximage\bigimage.cpp.

#include "dacom.h"
#include "dacom_factory.h"   // CDacomComponentFactory
#include "ximage.h"
#include "render/render.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <stdarg.h>
#include <stdio.h>

namespace
{
    void* const g_RegisterPriority = (void*)0x40000000;
    const unsigned long BIG_IMAGE_DESC_SIZE = 0x2C;
    const unsigned int FORMAT_SCRATCH_SIZE = 0x2000; // FUN_06f81a40 _vsnprintf cap
    const char g_BigImageCpp[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ximage\\bigimage.cpp"; // 06f84060
    const char g_WarningFormat[] = "%s(%d) : WARNING:General:%s";                  // 06f84040
    const char g_NoticeFormat[] = "%s(%d) : NOTICE:General:%s";                    // 06f840d4
    const char g_SetLevelFailed[] = " failed to set texture level data ";          // 06f8401c
    const char g_AllocateFailed[] = "Failed to allocate %d by %d, %d bpp texture."; // 06f840a4

    // DAT_06f84150 (22 PixelFormat ids, returned by FUN_06f828f0).
    const unsigned long g_FormatIDs[22] = {
        0,
        0x29,
        0x14,
        0x17,
        0x18,
        0x1A,
        0x19,
        0x15,
        0x16,
        0,
        0x31545844,
        0x32545844,
        0x33545844,
        0x34545844,
        0x35545844,
        0x504F4144,
        0x544F4144,
        0x41414144,
        0x4C414144,
        0x31414144,
        0x34414144,
        0x38414144};

    // DAT_06f841a8: 15 records of 0x4C bytes; ximage only reads record+4 (bits per pixel).
    const unsigned long g_FormatBits[15] = {0, 8, 24, 16, 16, 16, 16, 32, 32, 0, 0, 0, 0, 0, 0};

    // FUN_06f82900: index of Id in DAT_06f84150, 0 when absent.
    int FormatIDToIndex(unsigned long id)
    {
        int index = 0;
        while (index < 22)
        {
            if (g_FormatIDs[index] == id)
                return index;
            index = index + 1;
        }
        return 0;
    }

    // FUN_06f82920 + record+4: CMP 0xE / JLE -> record[Value]; else record 0 (bpp 0).
    unsigned long FormatBits(unsigned long value)
    {
        unsigned long index = 0;
        if (value <= 14)
            index = value;
        return g_FormatBits[index];
    }

    // Every caller turns the bit count into bytes the same way: (bits + 7) >> 3.
    unsigned long FormatBytes(const unsigned long* format)
    {
        return (FormatBits(*format) + 7) >> 3;
    }

    // FUN_06f81a70 thiscall RET 4: *this = *param (one dword). Used to pass a PixelFormat by value.
    void CopyDword(unsigned long* dest, const unsigned long* src)
    {
        *dest = *src;
    }

    // FUN_06f81a40: _vsnprintf(Buffer, 0x2000, Format, ...) then return Buffer.
    char* FormatScratch(char* buffer, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        _vsnprintf(buffer, FORMAT_SCRATCH_SIZE, format, args);
        va_end(args);
        return buffer;
    }

    // FUN_06f81180 allocation-failure FDUMP: the message carries the WHOLE image size and a
    // literal 0x10 bpp (PUSH 0x10), not the tile that failed.
    void DumpAllocateFail(int line, unsigned long width, unsigned long height)
    {
        char message[FORMAT_SCRATCH_SIZE];
        g_Fdump(FDUMP_WARNING, g_WarningFormat, g_BigImageCpp, line,
              FormatScratch(message, g_AllocateFailed, width, height, 0x10));
    }

    void DumpSetLevelWarning(int line)
    {
        g_Fdump(FDUMP_WARNING, g_WarningFormat, g_BigImageCpp, line, g_SetLevelFailed);
    }

    void DumpSetLevelNotice(int line)
    {
        g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_BigImageCpp, line, g_SetLevelFailed);
    }

    // FUN_06f81a10: round up to a power of two (POT input stays, 0 -> 0). SAR, not SHR.
    long RoundUpPot(unsigned long value)
    {
        long work = (long)(value);
        long out = 1;
        if ((work & (work - 1)) == 0)
        {
            if (work == 0)
                return out >> 1;
            while (work != 0)
            {
                work = work >> 1;
                out = out << 1;
            }
            return out >> 1;
        }
        if (work == 0)
            return out;
        while (work != 0)
        {
            work = work >> 1;
            out = out << 1;
        }
        return out;
    }

    // FUN_06f822d0: 0 for an empty rect; otherwise swap inverted edges and return 1.
    int NormalizeRect(RECT* rect)
    {
        const long width = rect->right - rect->left;
        if (width == 0)
            return 0;
        const long height = rect->bottom - rect->top;
        if (height == 0)
            return 0;
        if (width < 0)
        {
            const long left = rect->left;
            rect->left = rect->right;
            rect->right = left;
        }
        if (height <= 0)
        {
            const long top = rect->top;
            rect->top = rect->bottom;
            rect->bottom = top;
        }
        return 1;
    }

    // FUN_06f82740: smart-pointer reset (Release + null) of an interface slot.
    template <typename InterfaceType>
    void ReleaseInterface(InterfaceType** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Release();
            *slot = nullptr;
        }
    }

    Genresult CreateTexture(IRenderPipeline* pipeline, long width, long height, unsigned long* format,
                            void** outHandle)
    {
        // OutHandle receives a pointer to RP8's 8-byte wrapper, not IDirect3DTexture8*.
        // Every retail call passes Levels = 1, Flags = 0.
        return pipeline->CreateTexture((int)(width), (int)(height),
                                                   reinterpret_cast<unsigned int*>(format), 1, 0,
                                                   outHandle);
    }

    Genresult DestroyTexture(IRenderPipeline* pipeline, void* handle)
    {
        return pipeline->DestroyTexture(handle);
    }

    Genresult SetTextureLevelData(IRenderPipeline* pipeline, void* handle, unsigned long srcW,
                                  unsigned long srcH, unsigned long pitch, unsigned long* format,
                                  const void* pixels)
    {
        // Every retail call: level 0, trailing two arguments 0.
        return pipeline->SetTextureLevelData(
            handle, 0, (int)(srcW), (int)(srcH),
            (unsigned int)(pitch), reinterpret_cast<unsigned int*>(format), pixels,
            nullptr, nullptr);
    }

    long FtolLow(double value)
    {
        // MSVCRT _ftol: truncate toward zero into EDX:EAX; callers use EAX.
        return (long)((long long)(value));
    }

    // 0x48-byte object (operator_new(0x48) @06f82445).
    class CBigImage : public IBigImage2
    {
    public:
        CBigImage()
            : m_Pipeline(nullptr)
            , m_TextureLibrary(nullptr)
            , m_Handles(nullptr)
            , m_Uvs(nullptr)
            , m_TileCount(0)
            , m_TilesX(0)
            , m_TilesY(0)
            , m_Width(0)
            , m_Height(0)
            , m_PackedRGB(0x00FFFFFF)
            , m_Alpha(0xFF)
            , Pad0_(0)
            , Pad1_(0)
            , Pad2_(0)
            , m_FormatID((unsigned long)(FormatIDToIndex(0)))
            , m_DrawTile(nullptr)
            , m_AbilitySquareOnly(0)
            , m_AbilityMaxWidth(0)
            , m_AbilityMaxHeight(0)
            , m_RefCount(1)
        {
        }

        ~CBigImage()
        {
            if (m_Handles != nullptr)
            {
                long index = 0;
                while (index < (long)(m_TileCount))
                {
                    if (m_Handles[index] != nullptr)
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                    index = index + 1;
                }
            }
            // Delete the byte arrays through their allocation type.
            delete[] reinterpret_cast<unsigned char*>(m_Handles);
            delete[] reinterpret_cast<unsigned char*>(m_Uvs);
            ReleaseInterface(&m_TextureLibrary);
            ReleaseInterface(&m_Pipeline);
        }

        // LAB_06f82760: {IID, offset} table 06f830e4 (IBigImage2, CIBigImage, null terminator).
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            struct QiEntry
            {
                const char* iid;
                unsigned long byteOffset;
                enum : unsigned long { INDIRECT = 0x80000000 }; // byteOffset bit: follow the pointer at the offset
            };
            static const QiEntry table[] = {
                {Iids::g_BigImage2, 0}, // 06f830e4 / 06f830e8
                {Iids::g_BigImage, 0},  // 06f830ec / 06f830f0
                {nullptr, 0},         // 06f830f4
            };

            unsigned int index = 0;
            while (table[index].iid != nullptr)
            {
                if (std::strcmp(table[index].iid, iid) == 0)
                {
                    unsigned char* base = reinterpret_cast<unsigned char*>(this);
                    const unsigned long offset = table[index].byteOffset;
                    IDAComponent* face = nullptr;
                    if ((offset & QiEntry::INDIRECT) != 0)
                        face = *reinterpret_cast<IDAComponent**>(base + (offset & ~QiEntry::INDIRECT));
                    else
                        face = reinterpret_cast<IDAComponent*>(base + offset);
                    face->AddRef();
                    *out = face;
                    return GR_OK;
                }
                index = index + 1;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // LAB_06f82810.
        unsigned long DACOM_API AddRef() override
        {
            m_RefCount = m_RefCount + 1;
            return m_RefCount;
        }

        // FUN_06f82820: guarded decrement; at zero, store 1, destroy, free.
        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount = m_RefCount - 1;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // LAB_06f82640: empty body, two arguments; retail returns whatever EAX held.
        // TODO: original purpose unknown.
        Genresult DACOM_API NoOp(void* a, void* b) override
        {
            (void)a;
            (void)b;
            return GR_OK;
        }

        // LAB_06f82060. Returns retail's EAX: 0 for an empty source rect, otherwise TilesX.
        Genresult DACOM_API Draw(const RECT* src, const RECT* dest) override
        {
            RECT rect;
            if (src != nullptr)
            {
                rect = *src;
                if (NormalizeRect(&rect) == 0)
                {
                    rect.right = (long)(m_Width);
                    rect.bottom = (long)(m_Height);
                    rect.top = 0;
                    rect.left = 0;
                }
            }
            else
            {
                rect.right = (long)(m_Width);
                rect.bottom = (long)(m_Height);
                rect.top = 0;
                rect.left = 0;
            }

            RebuildUV(&rect);

            const long srcW = rect.right - rect.left;
            if (srcW == 0)
                return 0;
            const long srcH = rect.bottom - rect.top;
            if (srcH == 0)
                return 0;

            // Integer division on the x87 stack, then rounded to float.
            float destX = (float)(dest->left);
            const float scaleX = (float)((double)(dest->right - dest->left) /
                                                    (double)(srcW));
            const float scaleY = (float)((double)(dest->bottom - dest->top) /
                                                    (double)(srcH));

            const long tilesX = (long)(m_TilesX);
            if (tilesX <= 0)
                return (Genresult)(tilesX);

            long col = 0;
            while (col < (long)(m_TilesX))
            {
                float destY = (float)(dest->top);
                // Column U span is read from the row-0 tile of this column.
                const float* colUV = m_Uvs + col * 8;
                const float uSpan = colUV[2] - colUV[0];
                unsigned long pixW = m_AbilityMaxWidth;
                if (col == (long)(m_TilesX) - 1)
                {
                    const unsigned long rem = m_Width % m_AbilityMaxWidth;
                    if (rem != 0)
                        pixW = rem;
                }
                const float colW = (float)((double)(pixW) *
                                                      (double)(scaleX) *
                                                      (double)(uSpan));

                long row = 0;
                while (row < (long)(m_TilesY))
                {
                    const unsigned long index = m_TilesX * (unsigned long)(row) +
                                                (unsigned long)(col);
                    float* uv = m_Uvs + index * 8;
                    // V span stays on the FPU stack.
                    const double vSpan = (double)(uv[5]) - (double)(uv[1]);
                    unsigned long pixH = m_AbilityMaxHeight;
                    if (row == (long)(m_TilesY) - 1)
                    {
                        const unsigned long rem = m_Height % m_AbilityMaxHeight;
                        if (rem != 0)
                            pixH = rem;
                    }
                    const float rowH = (float)((double)(pixH) *
                                                          (double)(scaleY) * vSpan);

                    // Skips only when USpan == 0 (unordered draws).
                    if (!(uSpan == 0.0f))
                    {
                        if (m_DrawTile != nullptr)
                        {
                            // The callback's Y endpoints reverse the destination RECT.
                            float destXy[4];
                            destXy[0] = (float)((double)(destX) - 0.5);
                            destXy[1] = (float)((double)(rowH) +
                                                           (double)(destY) - 0.5);
                            destXy[2] = (float)((double)(colW) +
                                                           (double)(destX) - 0.5);
                            destXy[3] = (float)((double)(destY) - 0.5);
                            const unsigned long color =
                                ((unsigned long)(m_Alpha) << 24) | m_PackedRGB;
                            m_DrawTile(m_Handles[index], color, destXy, uv);
                        }
                        destY = (float)((double)(rowH) +
                                                   (double)(destY));
                    }
                    row = row + 1;
                }
                destX = (float)((double)(colW) + (double)(destX));
                col = col + 1;
            }
            return (Genresult)(m_TilesX);
        }

        // LAB_06f82650: retail returns Height in EAX.
        Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) override
        {
            *width = m_Width;
            *height = m_Height;
            return (Genresult)(m_Height);
        }

        // LAB_06f82670 (255.0f = DAT_06f830e0); retail returns the _ftol result.
        Genresult DACOM_API SetAlpha(float alpha) override
        {
            const long value = FtolLow((double)(alpha) * 255.0);
            m_Alpha = (unsigned char)(value & 0xFF);
            return (Genresult)(value);
        }

        // FUN_06f82690: converted G, R, B order; packs 0xFFRRGGBB. Retail returns this in EAX.
        Genresult DACOM_API SetColor(const float* rgb) override
        {
            unsigned long packed = (unsigned long)(FtolLow((double)(rgb[1]) * 255.0)) & 0xFF;
            unsigned long red = (unsigned long)(FtolLow((double)(rgb[0]) * 255.0));
            red = red | 0xFFFFFF00;
            red = red << 8;
            packed = packed | red;
            packed = packed << 8;
            const unsigned long blue = (unsigned long)(FtolLow((double)(rgb[2]) * 255.0)) & 0xFF;
            packed = packed | blue;
            m_PackedRGB = packed;
            return (Genresult)((intptr_t)(static_cast<IBigImage2*>(this)));
        }

        // LAB_06f826f0.
        unsigned long DACOM_API GetTileCount() override
        {
            return m_TileCount;
        }

        // LAB_06f82700: signed range check against TileCount, then handle + SetRect(0,0,W,H).
        Genresult DACOM_API GetTile(int index, void** outHandle, RECT* outRect) override
        {
            if (index < 0 || index >= (long)(m_TileCount))
                return GR_GENERIC;
            *outHandle = m_Handles[index];
            SetRect(outRect, 0, 0, (int)(m_Width), (int)(m_Height));
            return GR_OK;
        }

        // LAB_06f81a80: re-upload pixels into the existing tiles (same order as FUN_06f81180).
        Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                          unsigned long width, unsigned long height,
                                          unsigned long pitch) override
        {
            if (width != m_Width || height != m_Height || pixels == nullptr || format == nullptr)
                return GR_INVALID_PARMS;

            const unsigned long tileW = m_AbilityMaxWidth;
            const unsigned long tileH = m_AbilityMaxHeight;
            const long fullX = (long)(width / tileW);
            const long fullY = (long)(height / tileH);
            const unsigned long bpp = FormatBytes(format);
            if (m_TileCount == 0)
                return GR_OK;

            const unsigned char* base = static_cast<const unsigned char*>(pixels);
            long index = 0;
            long row = 0;
            long col = 0;
            while (row < fullY)
            {
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, tileH, pitch, format,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelNotice(0x21e);
                        return GR_GENERIC;
                    }
                    index = index + 1;
                    col = col + 1;
                }
                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, tileH, pitch, format,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelNotice(0x22b);
                        return GR_GENERIC;
                    }
                    index = index + 1;
                }
                row = row + 1;
            }

            const unsigned long remY = height % tileH;
            if (remY == 0)
                return GR_OK;
            col = 0;
            while (col < fullX)
            {
                const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, remY, pitch, format,
                                        tilePixels) != GR_OK)
                {
                    DumpSetLevelNotice(0x23e);
                    return GR_GENERIC;
                }
                index = index + 1;
                col = col + 1;
            }
            const unsigned long remX = width % tileW;
            if (remX == 0)
                return GR_OK;
            const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
            if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, remY, pitch, format,
                                    tilePixels) != GR_OK)
            {
                DumpSetLevelNotice(0x24c);
                return GR_GENERIC;
            }
            return GR_OK;
        }

        // Slot 11. TODO: original purpose unknown.
        Genresult DACOM_API ReturnMinusSeven(void* unused) override
        {
            (void)unused;
            return (Genresult)-7;
        }

        // Body of FUN_06f823f0 after the inline ctor. Returns the
        // function's fail local: -1 unless the tile upload returned non-zero.
        Genresult Initialize(BigImageDesc* desc)
        {
            if (desc->size <= BIG_IMAGE_DESC_SIZE)
                m_DrawTile = desc->drawTile;

            Genresult result = GR_GENERIC;
            IRenderPipeline* pipeline = desc->pipeline;
            if (pipeline == nullptr)
                return result;
            if (m_Pipeline != pipeline)
            {
                ReleaseInterface(&m_Pipeline);
                m_Pipeline = pipeline;
                pipeline->AddRef();
            }

            // Results are not tested, as in retail.
            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &m_AbilitySquareOnly);
            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, &m_AbilityMaxWidth);
            m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, &m_AbilityMaxHeight);

            ReleaseInterface(&m_TextureLibrary);
            if (m_Pipeline->QueryInterface(Iids::g_TextureLibraryA,
                                          reinterpret_cast<void**>(&m_TextureLibrary)) < 0)
                return result;

            int uploaded = 0;
            if (desc->imageSource != nullptr)
                uploaded = LoadFromImageSource(desc->imageSource, desc->srcFormat);
            else
                uploaded = CreateTiles(desc->srcFormat, desc->dstFormat, desc->pixels, desc->width,
                                        desc->height, desc->pitch);
            if (uploaded != 0)
                result = GR_OK;
            return result;
        }

    private:
        int LoadFromImageSource(IBigImageSource* imageSource, unsigned long* srcFormat)
        {
            unsigned long sourceFormat = (unsigned long)(FormatIDToIndex(0));
            if (imageSource->GetFormat(&sourceFormat) != GR_OK)
                return 0;

            unsigned long width = 0;
            unsigned long height = 0;
            if (imageSource->GetSize(&width, &height) != GR_OK)
                return 0;

            const unsigned long srcBpp = FormatBytes(srcFormat);
            const unsigned long altBpp = FormatBytes(&sourceFormat);

            // Preserve wrapped byte sizing and the existing C-runtime allocation pair.
            void* buffer = std::malloc(srcBpp * width * height);
            unsigned long copiedFormat = 0;
            CopyDword(&copiedFormat, srcFormat);
            int result = 0;
            if (imageSource->CopyPixels(copiedFormat, buffer, srcBpp * width, 0) == GR_OK)
            {
                result = CreateTiles(srcFormat, srcFormat, buffer, width, height, srcBpp * width);
            }
            else
            {
                std::free(buffer);
                buffer = std::malloc(altBpp * width * height);
                CopyDword(&copiedFormat, &sourceFormat);
                if (imageSource->CopyPixels(copiedFormat, buffer, altBpp * width, 0) != GR_OK)
                {
                    std::free(buffer);
                    return 0;
                }
                result = CreateTiles(srcFormat, &sourceFormat, buffer, width, height, altBpp * width);
            }
            if (buffer != nullptr)
                std::free(buffer);
            return result;
        }

        int CreateTiles(unsigned long* srcFormat, unsigned long* dstFormat, const void* pixels,
                        unsigned long width, unsigned long height, unsigned long pitch)
        {
            if (m_TextureLibrary->PickGPUFormat(srcFormat, &m_FormatID) < 0)
                return 0;

            const unsigned long tileW = m_AbilityMaxWidth;
            const unsigned long tileH = m_AbilityMaxHeight;
            const long fullX = (long)(width / tileW);
            const unsigned long countX = (unsigned long)(fullX) + ((width % tileW != 0) ? 1u : 0u);
            m_Width = width;
            const long fullY = (long)(height / tileH);
            const unsigned long countY = (unsigned long)(fullY) + ((height % tileH != 0) ? 1u : 0u);
            m_TileCount = countY * countX;
            m_Height = height;
            const unsigned long bpp = FormatBytes(dstFormat);
            if (m_TileCount == 0)
                return 1;

            // Byte arrays preserve the wrapped DWORD extents; only handles are zeroed.
            m_Uvs = reinterpret_cast<float*>(new unsigned char[m_TileCount * 32]);
            m_Handles = reinterpret_cast<void**>(new unsigned char[m_TileCount * 4]);
            std::memset(m_Handles, 0, m_TileCount * 4);

            const unsigned char* base = static_cast<const unsigned char*>(pixels);
            long index = 0;
            long row = 0;
            long col = 0;
            while (row < fullY)
            {
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (CreateTexture(m_Pipeline, (long)(tileW), (long)(tileH),
                                      &m_FormatID, &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(0x179, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, tileH, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(0x17f);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    index = index + 1;
                    col = col + 1;
                }

                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        if (CreateTexture(m_Pipeline, (long)(tileW), (long)(tileH),
                                          &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(0x18f, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, RoundUpPot(remX), (long)(tileH),
                                           &m_FormatID, &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(0x197, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, tileH, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(0x19f);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    index = index + 1;
                }
                row = row + 1;
            }

            const unsigned long remY = height % tileH;
            if (remY != 0)
            {
                const long potY = RoundUpPot(remY);
                col = 0;
                while (col < fullX)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        if (CreateTexture(m_Pipeline, (long)(tileW), (long)(tileH),
                                          &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(0x1b6, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, (long)(tileW), potY, &m_FormatID,
                                           &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(0x1be, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], tileW, remY, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(0x1c5);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                    index = index + 1;
                    col = col + 1;
                }

                const unsigned long remX = width % tileW;
                if (remX != 0)
                {
                    const unsigned char* tilePixels = base + tileW * bpp * col + tileH * row * pitch;
                    if (m_AbilitySquareOnly != 0)
                    {
                        // Square side = max(POT(RemX), POT(RemY)), signed compare.
                        long side = RoundUpPot(remX);
                        if (side <= potY)
                            side = potY;
                        else
                            side = RoundUpPot(remX);
                        if (CreateTexture(m_Pipeline, side, side, &m_FormatID, &m_Handles[index]) != GR_OK)
                        {
                            DumpAllocateFail(0x1e1, width, height);
                            return 0;
                        }
                    }
                    else if (CreateTexture(m_Pipeline, RoundUpPot(remX), potY, &m_FormatID,
                                           &m_Handles[index]) != GR_OK)
                    {
                        DumpAllocateFail(0x1e9, width, height);
                        return 0;
                    }
                    if (SetTextureLevelData(m_Pipeline, m_Handles[index], remX, remY, pitch, dstFormat,
                                            tilePixels) != GR_OK)
                    {
                        DumpSetLevelWarning(0x1ef);
                        DestroyTexture(m_Pipeline, m_Handles[index]);
                        m_Handles[index] = nullptr;
                        return 0;
                    }
                }
            }

            m_TilesX = (unsigned long)(col) + ((width % tileW != 0) ? 1u : 0u);
            m_TilesY = (unsigned long)(row) + ((height % tileH != 0) ? 1u : 0u);
            return 1;
        }

        void RebuildUV(const RECT* src)
        {
            unsigned long col = 0;
            while (col < m_TilesX)
            {
                unsigned long spanW = m_AbilityMaxWidth;
                const unsigned long leftTile = (unsigned long)(src->left) / spanW;
                const unsigned long leftRem = (unsigned long)(src->left) % spanW;
                const unsigned long rightTile = (unsigned long)(src->right) / spanW;
                const unsigned long rightRem = (unsigned long)(src->right) % spanW;
                if (leftTile > col || rightTile < col)
                {
                    unsigned long rowClear = 0;
                    while (rowClear < m_TilesY)
                    {
                        int corner = 0;
                        while (corner < 4)
                        {
                            float* uv = m_Uvs + ((m_TilesX * rowClear + col) * 4 + corner) * 2;
                            uv[0] = 0.0f;
                            uv[1] = 0.0f;
                            corner = corner + 1;
                        }
                        rowClear = rowClear + 1;
                    }
                    col = col + 1;
                    continue;
                }

                if (col >= m_TilesX - 1)
                {
                    const unsigned long rem = m_Width % spanW;
                    if (rem != 0)
                        spanW = rem;
                }
                // Unsigned remainder / signed span, kept on the FPU stack.
                const double u0 = (leftTile == col)
                                      ? (double)(leftRem) / (double)((long)(spanW))
                                      : 0.0;
                const double u1 = (rightTile == col)
                                      ? (double)(rightRem) / (double)((long)(spanW))
                                      : 1.0;

                unsigned long row = 0;
                while (row < m_TilesY)
                {
                    float* uv = m_Uvs + (m_TilesX * row + col) * 8;
                    unsigned long spanH = m_AbilityMaxHeight;
                    const unsigned long topTile = (unsigned long)(src->top) / spanH;
                    const unsigned long topRem = (unsigned long)(src->top) % spanH;
                    const unsigned long botTile = (unsigned long)(src->bottom) / spanH;
                    const unsigned long botRem = (unsigned long)(src->bottom) % spanH;
                    if (topTile > row || botTile < row)
                    {
                        uv[0] = (float)(u0);
                        uv[2] = (float)(u1);
                        uv[4] = (float)(u0);
                        uv[6] = (float)(u1);
                        uv[1] = 0.0f;
                        uv[3] = 0.0f;
                        uv[5] = 0.0f;
                        uv[7] = 0.0f;
                    }
                    else
                    {
                        if (row >= m_TilesY - 1)
                        {
                            const unsigned long rem = m_Height % spanH;
                            if (rem != 0)
                                spanH = rem;
                        }
                        const double v0 = (topTile == row)
                                              ? (double)(topRem) / (double)((long)(spanH))
                                              : 0.0;
                        const double v1 = (botTile == row)
                                              ? (double)(botRem) / (double)((long)(spanH))
                                              : 1.0;
                        uv[0] = (float)(u0);
                        uv[1] = (float)(v0);
                        uv[2] = (float)(u1);
                        uv[3] = (float)(v0);
                        uv[4] = (float)(u0);
                        uv[5] = (float)(v1);
                        uv[6] = (float)(u1);
                        uv[7] = (float)(v1);
                    }
                    row = row + 1;
                }
                col = col + 1;
            }
        }

        IRenderPipeline* m_Pipeline;     // +0x04
        ITextureLibrary2* m_TextureLibrary; // +0x08
        void** m_Handles;                  // +0x0C
        float* m_Uvs;                      // +0x10 8 floats per tile
        unsigned long m_TileCount;         // +0x14
        unsigned long m_TilesX;            // +0x18
        unsigned long m_TilesY;            // +0x1C
        unsigned long m_Width;             // +0x20
        unsigned long m_Height;            // +0x24
        unsigned long m_PackedRGB;         // +0x28
        unsigned char m_Alpha;             // +0x2C
        unsigned char Pad0_;
        unsigned char Pad1_;
        unsigned char Pad2_;
        unsigned long m_FormatID;          // +0x30
        BigImageDrawTileFn m_DrawTile;      // +0x34
        unsigned long m_AbilitySquareOnly; // +0x38
        unsigned long m_AbilityMaxWidth;   // +0x3C
        unsigned long m_AbilityMaxHeight;  // +0x40
        unsigned long m_RefCount;          // +0x44
    };

    static_assert(sizeof(CBigImage) == 0x48, "operator_new(0x48) @06f82445");

    // 0xC-byte factory (operator_new(0xc) @06f8232c): vptr 06f83070, RefCount, Name
    // (s_BigImage_06f840f0). QueryInterface LAB_06f82370 (compares 0x17 bytes), AddRef
    // LAB_06f823b0 and Release FUN_06f823c0 are CDacomComponentFactory's.
    class CBigImageFactory : public CDacomComponentFactory
    {
    public:
        CBigImageFactory() : CDacomComponentFactory(Render::Factory::g_BigImage) {}

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override
        {
            BigImageDesc* big = reinterpret_cast<BigImageDesc*>(desc);
            if (big->size != BIG_IMAGE_DESC_SIZE || std::strcmp(big->name, m_Name) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            CBigImage* image = new (std::nothrow) CBigImage();
            if (image == nullptr)
            {
                *out = nullptr;
                return GR_OUT_OF_MEMORY;
            }

            const Genresult result = image->Initialize(big);
            if (result != GR_OK)
            {
                delete image;
                *out = nullptr;
                return result;
            }
            *out = static_cast<IBigImage2*>(image);
            return result;
        }
    };

    static_assert(sizeof(CBigImageFactory) == 0x0C, "operator_new(0xc) @06f8232c");

    // FUN_06f82320: DACOM_Acquire, operator_new(0xC) (null passes a null factory on, as
    // retail does), RegisterComponent(factory, "BigImage", 0x40000000), drop the creation ref.
    void RegisterBigImage()
    {
        ICOManager* manager = DACOM_Acquire();
        CBigImageFactory* factory = new (std::nothrow) CBigImageFactory();
        manager->RegisterComponent(factory, Render::Factory::g_BigImage,
                                   g_RegisterPriority);
        factory->Release();
    }
}

// FUN_06f828d0: always returns 1; attach registers the factory.
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID Reserved)
{
    (void)instance;
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
        RegisterBigImage();
    return TRUE;
}
