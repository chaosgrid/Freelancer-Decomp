// The font string atlas: renders a string with GDI into a shared scratch bitmap and uploads it
// as 16-bit texture pages for the font string drawing code.
//
// The page record and the scratch setup are described in FontAtlas.h.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontAtlas.h"

#include "IFont.h"
#include "FontImp.h"
#include "FontString.h"
#include "Render/PixelFormat.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <wchar.h>

// DAT_00616698 -- set to 1 when the string's grid does not fit the scratch bitmap
// (FUN_004127d0, 0041288e `mov byte ptr [00616698h],1`). Nothing reads it; it is volatile so that
// link-time optimisation keeps the store.
volatile unsigned char g_AtlasSizeCheckFailed = 0;

// Types and helpers local to this file.
namespace
{

// Retail DAT_00616654..6c — shared GDI scratch for glyph upload.
HBITMAP g_AtlasBitmap = nullptr;   // DAT_00616654
HGDIOBJ g_AtlasPrevObj = nullptr;  // DAT_00616658
unsigned short* g_AtlasBits = nullptr; // DAT_0061665c
BITMAPINFO* g_AtlasBmi = nullptr;  // DAT_00616660
HDC g_AtlasDc = nullptr;           // DAT_00616664
// DAT_00616668 / DAT_0061666c are 0 in the PE; FUN_00412670 (the scratch object's +0x14 / +0x18,
// thiscall on DAT_00616654) is their only writer and sets both to 0x100.
unsigned g_AtlasMaxW = 0;          // DAT_00616668
unsigned g_AtlasMaxH = 0;          // DAT_0061666c
// DAT_00616670 -- seeded at load time by XC thunk LAB_00412650. Swapped by FUN_00417790.
unsigned g_AtlasMaterialKey = DACOM_CRC::GetCRC32("font");
// DAT_00616674 -- zeroed by XC thunk LAB_00412620; the only writer after that is
// FUN_00417780 (FontAtlasSetDrawColor).
unsigned g_AtlasDrawColor = 0;
unsigned g_AtlasTexBytes = 0;      // DAT_00616640+0x10

// DAT_00616644..4c — free page pointer vector (FUN_00412cc0 / FUN_00537260 push).
std::vector<FontAtlasPage*> g_AtlasFreePages;

unsigned RoundUpPow2(unsigned value)
{
    // Inlined in FUN_004127d0 / FUN_00412cc0. 0 is kept as it is.
    if ((value & (value - 1)) == 0)
    {
        return value;
    }
    unsigned result = (value > 0x40) ? 0x80u : 1u;
    while (result < value)
    {
        result <<= 1;
    }
    return result;
}

IRenderPipeline* Pipe()
{
    if (DALib::g_Pipeline == nullptr)
    {
        return nullptr;
    }
    return DALib::g_Pipeline;
}

FontAtlasPage* CreateAtlasPage(unsigned needW, unsigned needH)
{
    // FUN_00412cc0 (thiscall on the pool DAT_00616640, RET 8). A reused page keeps the offsets,
    // used size and content height its last string left there.
    for (std::vector<FontAtlasPage*>::iterator it = g_AtlasFreePages.begin();
         it != g_AtlasFreePages.end(); ++it)
    {
        FontAtlasPage* const page = *it;
        if (page->PageW >= needW && page->PageH >= needH)
        {
            g_AtlasFreePages.erase(it);
            return page;
        }
    }

    // operator new(0x28).
    FontAtlasPage* const page = new FontAtlasPage();
    memset(page, 0, sizeof(*page));

    // FUN_005b7050 -- 16-bit 5/5/5/1.
    unsigned long format = 0;
    PixelFormatFind(&format, 0x10, 5, 5, 5, 1);

    unsigned const texW = RoundUpPow2(needW);
    page->PageW = texW;
    unsigned const texH = RoundUpPow2(needH);
    page->PageH = texH;
    page->Texture = nullptr;

    unsigned format32 = (unsigned)format;
    Genresult const gr = DALib::g_Pipeline->CreateTexture(
        (int)texW, (int)texH, &format32, 1, 0, &page->Texture);
    if (gr != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x192,
              "FontString - failed to create texture");
        delete page;
        return nullptr;
    }
    g_AtlasTexBytes += texW * texH * 2;
    return page;
}

// FUN_00412cb0 -- the font selection FUN_004127d0 holds over its draw loop. Its destructor runs
// inline on the normal exit and as the EH unwind funclet (005b87f0).
struct AtlasFontSelection
{
    HDC Dc;
    HGDIOBJ Previous;

    AtlasFontSelection(HDC deviceContext, HGDIOBJ font)
        : Dc(deviceContext)
        , Previous(SelectObject(deviceContext, font))
    {
    }

    ~AtlasFontSelection()
    {
        SelectObject(Dc, Previous);
    }

    AtlasFontSelection(AtlasFontSelection const&) = delete;
    AtlasFontSelection& operator=(AtlasFontSelection const&) = delete;
};

// The 0x20028-byte block FUN_00412670 mallocs: a packed DIB, the header g_AtlasBmi points at,
// then the 256 x 256 16-bit pixels (biSizeImage 0x20000) g_AtlasBits points at.
struct FontAtlasScratch
{
    BITMAPINFOHEADER Header;        // +0x00
    unsigned short Bits[256 * 256]; // +0x28
};

static_assert(offsetof(FontAtlasScratch, Bits) == 0x28, "atlas pixels +0x28");
static_assert(sizeof(FontAtlasScratch) == 0x20028, "atlas scratch 0x20028");

} // namespace

void FontAtlasEnsureScratch()
{
    // FUN_00412670 (thiscall on DAT_00616654, RET 4 with DALib::g_Pipeline, which it never reads).
    // Its only caller is FUN_004180c0, which deletes the previous objects first: there is no
    // lazy latch and no allocation check. Only the 0x28-byte header is zeroed; the pixel area
    // is left as malloc returns it.
    g_AtlasMaxW = 256;
    g_AtlasMaxH = 256;

    FontAtlasScratch* block = static_cast<FontAtlasScratch*>(std::malloc(sizeof(FontAtlasScratch)));
    memset(&block->Header, 0, sizeof(block->Header));
    g_AtlasBmi = reinterpret_cast<BITMAPINFO*>(block);
    g_AtlasBits = block->Bits;

    BITMAPINFOHEADER& hdr = g_AtlasBmi->bmiHeader;
    hdr.biSize = sizeof(BITMAPINFOHEADER);
    hdr.biWidth = (LONG)g_AtlasMaxW;
    hdr.biHeight = -(LONG)g_AtlasMaxH;
    hdr.biPlanes = 1;
    hdr.biBitCount = 16;
    hdr.biCompression = BI_RGB;
    hdr.biSizeImage = 0x20000;

    HDC screen = GetDC(nullptr);
    g_AtlasDc = CreateCompatibleDC(screen);
    g_AtlasBitmap = CreateCompatibleBitmap(screen, (int)g_AtlasMaxW,
                                           (int)g_AtlasMaxH);
    GetDIBits(g_AtlasDc, g_AtlasBitmap, 0, 1, nullptr, g_AtlasBmi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);

    g_AtlasPrevObj = SelectObject(g_AtlasDc, g_AtlasBitmap);
    SetTextAlign(g_AtlasDc, TA_LEFT | TA_TOP);
    SetBkColor(g_AtlasDc, RGB(0, 0, 0));
    SetBkMode(g_AtlasDc, TRANSPARENT);
    SetTextColor(g_AtlasDc, RGB(255, 255, 255));
}

void FontDeviceReset()
{
    // FUN_004180c0 (called from the render-manager init).
    // The layout generation skips 0 on wrap.
    ++g_FontLayoutGeneration;
    if (g_FontLayoutGeneration == 0)
    {
        g_FontLayoutGeneration = 1;
    }
    // FUN_00415050 inlined.
    NumberFaceResetAll();
    FontAtlasReleaseScratch();
    // FUN_00412670.
    FontAtlasEnsureScratch();
}

void FontAtlasReleaseScratch()
{
    // Inlined in FUN_004180c0 and FUN_004174a0.
    std::free(g_AtlasBmi);
    g_AtlasBmi = nullptr;
    SelectObject(g_AtlasDc, g_AtlasPrevObj);
    DeleteObject(g_AtlasBitmap);
    DeleteDC(g_AtlasDc);
}

void FontAtlasReleasePagePool()
{
    // Part of FUN_004174a0. DALib::g_Pipeline is re-read for every page.
    while (!g_AtlasFreePages.empty())
    {
        FontAtlasPage* const page = g_AtlasFreePages.front();
        IRenderPipeline* const rp = Pipe();
        if (rp != nullptr)
        {
            rp->DestroyTexture(page->Texture);
            g_AtlasTexBytes -= page->PageH * page->PageW * 2;
        }
        delete page;
        g_AtlasFreePages.erase(g_AtlasFreePages.begin());
    }
}

void FontAtlasFreePages(FontAtlasPage*& head)
{
    // FUN_00413e80 (thiscall on the pool DAT_00616640, RET 4). Textures stay alive. The
    // callers clear their grid pointer (+0x14) afterwards -- done here through the reference.
    FontAtlasPage* row = head;
    while (row != nullptr)
    {
        FontAtlasPage* const nextRow = row->NextY;
        FontAtlasPage* col = row;
        while (col != nullptr)
        {
            FontAtlasPage* const nextCol = col->NextX;
            col->NextY = nullptr;
            col->NextX = nullptr;
            g_AtlasFreePages.push_back(col);
            col = nextCol;
        }
        row = nextRow;
    }
    head = nullptr;
}

unsigned FontAtlasMaterialKey()
{
    return g_AtlasMaterialKey;
}

void FontAtlasSetMaterialKey(unsigned key)
{
    g_AtlasMaterialKey = key;
}

unsigned FontAtlasDrawColor()
{
    return g_AtlasDrawColor;
}

void FontAtlasSetDrawColor(unsigned packedARGB)
{
    g_AtlasDrawColor = packedARGB;
}

unsigned char CFontStringChild::Rasterize(unsigned char skipSizeCheck)
{
    // FUN_004127d0 (thiscall on a m_FontString, RET 4).
    if (m_Font == nullptr)
    {
        return 0;
    }

    // GetSize (vt+0x18, LAB_00414a40) may itself send a stale grid back to the pool before
    // +0x14 is read below. The grid is checked and built with the Check extents, the text
    // drawn with the raw ones.
    int size[2];
    GetSize(size);
    int const rawW = size[0];
    int const rawH = size[1];
    unsigned checkW = (unsigned)rawW;
    unsigned checkH = (unsigned)rawH;

    // With a zero argument both extents go to a power of two and must fit the scratch. On a
    // miss retail also sets the byte DAT_00616698 (0041288e), which nothing reads.
    if (skipSizeCheck == 0)
    {
        checkW = RoundUpPow2(checkW);
        checkH = RoundUpPow2(checkH);
        if (checkW > g_AtlasMaxW || checkH > g_AtlasMaxH)
        {
            g_AtlasSizeCheckFailed = 1;
            return 0;
        }
    }

    // An existing grid is kept when its first row's widths and first column's heights cover
    // the checked extents; with the head's content height equal to the raw height it needs no
    // redraw. A grid that does not cover goes back to the pool (FUN_00413e80 inlined).
    if (m_GlyphHead != nullptr)
    {
        unsigned sumW = 0;
        for (FontAtlasPage* page = m_GlyphHead; page != nullptr; page = page->NextX)
        {
            sumW += page->PageW;
        }
        bool covers = sumW >= checkW;
        if (covers)
        {
            unsigned sumH = 0;
            for (FontAtlasPage* page = m_GlyphHead; page != nullptr; page = page->NextY)
            {
                sumH += page->PageH;
            }
            covers = sumH >= checkH;
        }
        if (covers)
        {
            if (m_GlyphHead->ContentH == (unsigned)rawH)
            {
                return 1;
            }
        }
        else
        {
            FontAtlasFreePages(m_GlyphHead);
        }
    }

    // Build the grid: unsigned clamps, signed loop tests, both limits re-read every step. The
    // pool's result is not tested.
    if (m_GlyphHead == nullptr)
    {
        FontAtlasPage* head = nullptr;
        FontAtlasPage* rowTail = nullptr;
        for (int leftH = (int)checkH; leftH > 0;
             leftH -= (int)g_AtlasMaxH)
        {
            unsigned tileH = (unsigned)leftH;
            if (tileH >= g_AtlasMaxH)
            {
                tileH = g_AtlasMaxH;
            }
            int const srcY = (int)checkH - leftH;
            FontAtlasPage* previous = nullptr;
            for (int leftW = (int)checkW; leftW > 0;
                 leftW -= (int)g_AtlasMaxW)
            {
                unsigned tileW = g_AtlasMaxW;
                if ((unsigned)leftW < tileW)
                {
                    tileW = (unsigned)leftW;
                }
                FontAtlasPage* const page = CreateAtlasPage(tileW, tileH);
                if (previous != nullptr)
                {
                    previous->NextX = page;
                }
                else if (head == nullptr)
                {
                    head = page;
                    rowTail = page;
                }
                else
                {
                    rowTail->NextY = page;
                    rowTail = page;
                }
                page->SrcX = (int)checkW - leftW;
                page->SrcY = srcY;
                previous = page;
            }
        }
        m_GlyphHead = head;
        if (head == nullptr)
        {
            return 0;
        }
    }

    // IFont vt+0x0c (LAB_00416570) returns the HFONT, selected without a test.
    unsigned char ok = 1;
    FontAtlasPage* row = m_GlyphHead;
    HFONT const font = m_Font->GetHFont();
    AtlasFontSelection const selection(g_AtlasDc, font);

    // Row and column counts follow the raw extents alone (no null test on the page links).
    for (int leftH = rawH; leftH > 0; leftH -= (int)g_AtlasMaxH)
    {
        unsigned tileH = (unsigned)leftH;
        if (tileH >= g_AtlasMaxH)
        {
            tileH = g_AtlasMaxH;
        }
        FontAtlasPage* page = row;
        for (int leftW = rawW; leftW > 0; leftW -= (int)g_AtlasMaxW)
        {
            unsigned tileW = g_AtlasMaxW;
            if ((unsigned)leftW < tileW)
            {
                tileW = (unsigned)leftW;
            }
            int const srcX = page->SrcX;
            int const srcY = page->SrcY;
            page->UsedW = tileW;
            page->UsedH = tileH;
            RECT clip;
            clip.left = 0;
            clip.top = 0;
            clip.right = (LONG)tileW;
            clip.bottom = (LONG)tileH;

            // ExtTextOutW goes through the unicows thunk FUN_005b7420 in retail.
            UINT const length =
                m_Text != nullptr ? (UINT)wcslen(m_Text) : 0;
            if (ExtTextOutW(g_AtlasDc, -srcX, -srcY, ETO_OPAQUE, &clip, m_Text, length,
                            nullptr) == FALSE)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x329,
                      "FontString - ExtTextOutW failed.\n");
                ok = 0;
            }
            else if (ok != 0)
            {
                // GetDIBits over the full scratch height.
                SelectObject(g_AtlasDc, g_AtlasPrevObj);
                GetDIBits(g_AtlasDc, g_AtlasBitmap, 0, g_AtlasMaxH, g_AtlasBits, g_AtlasBmi,
                          DIB_RGB_COLORS);
                SelectObject(g_AtlasDc, g_AtlasBitmap);
                unsigned short const* source = g_AtlasBits;

                // Only out+0x10 is seeded, with FUN_005b7010(0). out+8 = pitch, out+0xc = bits.
                unsigned long lockOut[5];
                lockOut[4] = (unsigned long)PixelFormatFromD3D(0);
                IRenderPipeline* const pipeline =
                    DALib::g_Pipeline;
                if (pipeline->LockTexture(page->Texture, 0, lockOut) != GR_OK)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp", 0x34c,
                          "FontString - Could not lock texture.");
                    ok = 0;
                }
                else
                {
                    // Bit 15 (alpha) set on every non-zero pixel.
                    unsigned long const pitch = lockOut[2];
                    unsigned char* destRow = reinterpret_cast<unsigned char*>(lockOut[3]);
                    for (unsigned rowsLeft = tileH; rowsLeft != 0; --rowsLeft)
                    {
                        unsigned short* const dest = reinterpret_cast<unsigned short*>(destRow);
                        for (unsigned col = 0; col < tileW; ++col)
                        {
                            unsigned short const pixel = source[col];
                            dest[col] = (unsigned short)(
                                ((pixel != 0) ? 0x8000u : 0u) | pixel);
                        }
                        source += g_AtlasMaxW;
                        destRow += pitch;
                    }
                    // DALib::g_Pipeline is re-read.
                    DALib::g_Pipeline
                        ->UnlockTexture(page->Texture, 0);
                }
            }
            page = page->NextX;
        }
        row = row->NextY;
    }

    if (ok != 0)
    {
        m_GlyphHead->ContentH = (unsigned)rawH;
    }
    return ok;
}
