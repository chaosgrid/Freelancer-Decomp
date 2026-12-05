// FontImp, the TrueType font: realising the GDI face at the current resolution, measuring and
// auto-scaling text, and the font list loaded from fonts.ini.
//
// The class is described in FontImp.h. The widescreen adjustments are port-only.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontImp.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath
#include "DACOM/DACOM.h"
#include "FontAtlas.h"
#include "FontString.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Common/Graphics/ScreenQuadState.h"

#include <cmath>
#include <cstring>
#include <cwchar>
#include <list>
#include <stdarg.h>
#include <stdio.h>

// Helpers local to this file.
namespace
{
char const g_FontCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Font.cpp";

// .rdata:005c8d38 -- the calibration pangram every autoscale search measures.
wchar_t const g_Pangram[] = L"In the beginning the Earth was without form and void.";

// .rdata:005c8d30 -- the reference width factor (1/800) of the A-variant target.
float const PANGRAM_WIDTH_SCALE = 0.00125f;

// DAT_0061651c / DAT_00616520 -- the font list (std::list<FontImp>, node 0x178 = links + 0x170).
// Built by the XC thunk LAB_004163e0 (head node, size 0), torn down by its atexit thunk
// LAB_00416420, which runs FUN_00416490 on every node left.
std::list<CFontImp> g_FontList;

// DAT_006105b4 -- "measure the whole string in one call" (PE init 1). The first MeasureString
// settles it from the OS version: set when dwMajorVersion > 4, cleared when GetVersionExA fails.
bool g_FontWholeStringExtent = true;
// DAT_0061669b -- once-guard of that probe (BSS 0), set before GetVersionExA is called.
bool g_FontOsVersionProbed = false;

// FUN_004183c0 (cdecl, varargs): TString<64>::format -- vsprintf into a 0x40-byte stack buffer,
// then the TString<64> assignment (strlen clamped to 0x3f, copy, terminator, length).
void FontIDFormat(FixedString<64>* dst, char const* fmt, ...)
{
    char buffer[0x40];
    va_list args;
    va_start(args, fmt);
#pragma warning(push)
#pragma warning(disable : 4996) // vsprintf is deprecated; retail calls it here.
    vsprintf(buffer, fmt, args);
#pragma warning(pop)
    va_end(args);
    *dst = buffer;
}
} // namespace

CFontImp::CFontImp()
    : m_FixedHeight(0.0f)
    , m_InitLineHeight(0)
    , m_Dc(nullptr)
    , m_Font(nullptr)
    , m_RealizedHeight(0)
    , m_LayoutGeneration(0)
{
    // FUN_00417d50 (IFont vtable 005c8e1c, FontImp vtable 005c8dec).
    m_Name.length = 0;
    m_Name.data[0] = '\0';
    m_ID.length = 0;
    m_ID.data[0] = '\0';
    m_Face.length = 0;
    m_Face.data[0] = '\0';
}

CFontImp::~CFontImp()
{
    // FUN_00416490: the handles are only forgotten -- no DeleteObject / DeleteDC.
    if (m_Font != nullptr)
    {
        m_Font = nullptr;
    }
    if (m_Dc != nullptr)
    {
        m_Dc = nullptr;
    }
    m_LayoutGeneration = 0;
}

void CFontImp::SetName(char const* nickname)
{
    // FUN_00417ca0
    if (m_ID.length == 0)
    {
        m_ID = nickname;
    }
    m_Name = nickname;
}

bool CFontImp::Realize(int height)
{
    // FUN_00415ea0
    if (m_Font != nullptr)
    {
        if (m_RealizedHeight == height || height == m_Metrics.tmHeight)
        {
            return true;
        }
        DeleteObject(m_Font);
        m_Font = nullptr;
    }
    m_LogFont.lfHeight = height;
    m_Font = CreateFontIndirectA(&m_LogFont);
    if (m_Font == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to create font %s height=%d\n", g_FontCpp, 0x9ae,
              m_Name.data, height);
        return false;
    }
    m_RealizedHeight = height;
    SelectObject(m_Dc, m_Font);
    GetTextMetricsA(m_Dc, &m_Metrics);
    m_LayoutGeneration = g_FontLayoutGeneration;
    return true;
}

double CFontImp::MeasurePangramRatio(int height, int width)
{
    // FUN_00415e40. The measured width is read unsigned.
    Realize(height);
    int extent[2];
    MeasureString(extent, g_Pangram, -1);
    return (double)(unsigned)extent[0] / (double)width;
}

int CFontImp::SearchScaleDelta(float fixed, int screenW, int screenH, float target)
{
    // FUN_00416f50
    int const startHeight = (int)(
        std::floor((double)screenH * (double)fixed + 0.5));
    int delta = 0;
    Realize(startHeight);
    int extent[2];
    MeasureString(extent, g_Pangram, -1);
    // The width becomes a float once, every ratio divides by it.
    float const widthF = (float)screenW;
    double ratio = (double)(unsigned)extent[0] / widthF;
    // NaN takes 1.
    int step = -1;
    if (!(ratio > target))
    {
        step = 1;
    }
    // DAT_005c75f8 (double 0.001).
    if (!(std::fabs(ratio - target) > 0.001))
        return delta;

    for (;;)
    {
        // Compared unsigned.
        if ((unsigned)GetLineHeight() > (unsigned)(startHeight + delta))
        {
            break;
        }
        Realize(startHeight + step + delta);
        MeasureString(extent, g_Pangram, -1);
        ratio = (double)(unsigned)extent[0] / widthF;
        if (step > 0)
        {
            // Growing -- stop before taking a step that overshoots.
            if (ratio > target)
            {
                break;
            }
            delta += step;
        }
        else
        {
            // Shrinking -- take the step, then stop at or below the target or height 4.
            delta += step;
            if (ratio <= target)
            {
                break;
            }
            if (startHeight + delta <= 4)
            {
                break;
            }
        }
        if (!(std::fabs(ratio - target) > 0.001))
        {
            break;
        }
    }
    return delta;
}

// Helpers local to this file.
namespace
{
    // DAT_00610850 as both scale-delta searches read it (retail uses the surface width itself).
    // Port-only: the width a 4:3 surface of this height would have, so the
    // pangram is fitted to the same share of the (Hor+, height-scaled) interface as on 4:3 --
    // the full width would grow every font by the Hor+ factor. It is also the cache key, which
    // then tells 1280x720 from 1280x960.
    int FontSurfaceWidth()
    {
        return (int)std::floor(WidescreenEquivalentSurfaceWidth() + 0.5);
    }
} // namespace

int CFontImp::ComputeScaleDelta()
{
    // FUN_00416110
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    // Cached per surface width DAT_00610850.
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    // DAT_005c8da4 = 600.
    Realize((int)std::floor((double)m_FixedHeight * 600.0 + 0.5));
    int extent[2];
    MeasureString(extent, g_Pangram, -1);
    float const target = (float)((double)(unsigned)extent[0] *
                                            (double)PANGRAM_WIDTH_SCALE);
    // FUN_00416f50's body inlined.
    int const delta = SearchScaleDelta(m_FixedHeight, surfaceWidth,
                                       (int)g_RenderSurfaceHeight, target);
    m_ScaleDeltaByWidth[surfaceWidth] = delta;
    if (hadFont)
    {
        Realize(oldHeight);
    }
    return delta;
}

int CFontImp::ComputeScaleDeltaByRatio()
{
    // The prelude body of LAB_00416dc0, LAB_004170e0 and LAB_004172b0.
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    float const target = (float)MeasurePangramRatio(
        (int)std::floor((double)m_FixedHeight * 600.0 + 0.5), 0x320);
    int const delta = SearchScaleDelta(m_FixedHeight, surfaceWidth,
                                       (int)g_RenderSurfaceHeight, target);
    m_ScaleDeltaByWidth[surfaceWidth] = delta;
    if (hadFont)
    {
        Realize(oldHeight);
    }
    return delta;
}

void CFontImp::RefreshScale(bool ratioTarget)
{
    // The prelude of every face slot (e.g. LAB_00416570).
    if (m_LayoutGeneration == g_FontLayoutGeneration)
    {
        return;
    }
    m_LayoutGeneration = g_FontLayoutGeneration;
    float const base = (float)((double)GetFixedHeight() *
                                          (double)(int)g_RenderSurfaceHeight);
    int const delta = ratioTarget ? ComputeScaleDeltaByRatio() : ComputeScaleDelta();
    Realize((int)(
        std::floor((double)delta + (double)base + 0.5)));
}

bool CFontImp::Init(FontDesc const& desc)
{
    // FUN_00415a80
    // The previous handles are only forgotten.
    if (m_Font != nullptr)
    {
        m_Font = nullptr;
    }
    if (m_Dc != nullptr)
    {
        m_Dc = nullptr;
    }
    m_LayoutGeneration = 0;
    // Retail bug kept: the format has %d but no argument is pushed, so it reads the next stack
    // slot (the caller's saved EDI).
    FontIDFormat(&m_ID, "%s,%d", desc.face);
    m_Face = desc.face;
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_LogFont.lfWidth = 0;
    m_LogFont.lfEscapement = 0;
    m_LogFont.lfOrientation = 0;
    m_LogFont.lfWeight = desc.bold ? 700 : 400;
    m_LogFont.lfCharSet = 1;                     // DEFAULT_CHARSET
    m_LogFont.lfOutPrecision = 4;                // OUT_TT_PRECIS
    m_LogFont.lfClipPrecision = 0;
    m_LogFont.lfQuality = 4;                     // ANTIALIASED_QUALITY
    m_LogFont.lfPitchAndFamily = 0;
    strncpy(m_LogFont.lfFaceName, m_Face.data, 0x1f);
    m_LogFont.lfFaceName[0x1f] = '\0';
    m_LogFont.lfItalic = desc.italic ? 1 : 0;
    m_LogFont.lfUnderline = desc.underline ? 1 : 0;
    m_LogFont.lfStrikeOut = 0;
    if (m_Dc == nullptr)
    {
        m_Dc = CreateCompatibleDC(nullptr);
    }
    m_FixedHeight = desc.fixedHeight;
    // The autoscale prelude inlined (the generation is 0 here and DAT_006105b0 never is, so it
    // always runs).
    RefreshScale(false);
    m_InitLineHeight = m_Metrics.tmHeight;
    return true;
}

char const* CFontImp::GetID()
{
    // LAB_00416550
    return m_ID.data;
}

char const* CFontImp::GetName()
{
    // LAB_00416560
    return m_Name.data;
}

float CFontImp::GetFixedHeight()
{
    // LAB_00416ad0
    return m_FixedHeight;
}

HFONT__* CFontImp::GetHFont()
{
    // LAB_00416570
    RefreshScale(false);
    return m_Font;
}

LOGFONTA const* CFontImp::GetLogFont()
{
    // LAB_00416820
    RefreshScale(false);
    return &m_LogFont;
}

float CFontImp::GetGlyphAdvance(wchar_t ch)
{
    // LAB_00416dc0
    RefreshScale(true);
    // GetCharWidthW (FUN_005b7445) result not checked.
    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    UINT const glyph = (unsigned short)ch;
    INT width = 0;
    GetCharWidthW(m_Dc, glyph, glyph, &width);
    float const advance = (float)width;
    SelectObject(selectedDc, previous);
    return advance;
}

int CFontImp::GetLineHeight()
{
    // LAB_00416af0
    RefreshScale(false);
    if (m_Font != nullptr)
    {
        return m_Metrics.tmHeight;
    }
    return GetInitLineHeight();
}

int CFontImp::GetInitLineHeight()
{
    // LAB_00416ae0
    return m_InitLineHeight;
}

void CFontImp::MeasureString(int* outWH, wchar_t const* text, int len)
{
    // LAB_00415f60 (vtable slot 8). OutWH is the SIZE the caller passes by pointer; retail
    // writes both halves on every path.
    RefreshScale(false);

    int width = 0;
    int height = 0;
    // A null string or a zero length measures as 0 x 0 without touching the DC.
    if (text != nullptr && len != 0)
    {
        HDC const selectedDc = m_Dc;
        HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
        if (len == -1)
        {
            len = (int)wcslen(text);
        }

        // The one-time OS probe.
        if (!g_FontOsVersionProbed)
        {
            g_FontOsVersionProbed = true;
            OSVERSIONINFOA version;
            version.dwOSVersionInfoSize = 0x94;
#pragma warning(push)
#pragma warning(disable : 4996) // GetVersionExA is deprecated; retail calls it here.
            BOOL const versionFlag = GetVersionExA(&version);
#pragma warning(pop)
            if (versionFlag)
            {
                g_FontWholeStringExtent = version.dwMajorVersion > 4;
            }
            else
            {
                g_FontWholeStringExtent = false;
            }
        }

        SIZE extent;
        BOOL ok = FALSE;
        if (g_FontWholeStringExtent)
        {
            // FUN_005b746a, the delay-load stub of gdi32!GetTextExtentPointW.
            ok = GetTextExtentPointW(selectedDc, text, len, &extent);
        }
        else
        {
            // Per-glyph sum through FUN_005b7445 (gdi32!GetCharWidthW). The count is compared
            // unsigned, and the first failing glyph zeroes the result.
            extent.cx = 0;
            extent.cy = m_Metrics.tmHeight;
            unsigned const count = (unsigned)len;
            for (unsigned index = 0; index < count; ++index)
            {
                UINT const glyph = (unsigned short)text[index];
                INT glyphWidth = 0;
                ok = GetCharWidthW(selectedDc, glyph, glyph, &glyphWidth);
                if (!ok)
                {
                    break;
                }
                extent.cx += glyphWidth;
            }
        }

        // Any failure (or an empty loop) reports 0 x 0.
        if (ok)
        {
            width = extent.cx;
            height = extent.cy;
        }
        SelectObject(selectedDc, previous);
    }
    outWH[0] = width;
    outWH[1] = height;
}

int CFontImp::ProbeString(int maxWidth, wchar_t const* text, int len)
{
    // LAB_004172b0 (vtable slot 9, RET 0xc).
    RefreshScale(true);
    int count = 0;
    unsigned sum = 0;
    unsigned index = 0;
    if (len == -1)
    {
        len = (int)wcslen(text);
    }
    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    // Stop once the sum reaches MaxWidth or the next character would pass it; both compares
    // are unsigned.
    unsigned const limit = (unsigned)maxWidth;
    if ((unsigned)len > 0)
    {
        do
        {
            if (sum >= limit)
            {
                break;
            }
            UINT const glyph = (unsigned short)text[index];
            INT width = 0;
            GetCharWidthW(m_Dc, glyph, glyph, &width);
            unsigned const next = (unsigned)width + sum;
            if (next > limit)
            {
                break;
            }
            ++count;
            sum = next;
            ++index;
        } while (index < (unsigned)len);
    }
    SelectObject(selectedDc, previous);
    return count;
}

int CFontImp::GetCharWidths(wchar_t const* text, int len, int* outWidths)
{
    // LAB_004170e0 (vtable slot 10, RET 0xc).
    RefreshScale(true);

    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    if (len == -1)
    {
        len = (int)wcslen(text);
    }
    // Unsigned index loop; GetCharWidthW's result is not checked.
    int sum = 0;
    for (unsigned index = 0; index < (unsigned)len; ++index)
    {
        UINT const glyph = (unsigned short)text[index];
        INT width = 0;
        GetCharWidthW(m_Dc, glyph, glyph, &width);
        sum += width;
        outWidths[index] = width;
    }
    SelectObject(selectedDc, previous);
    return sum;
}

int LoadFonts(char const* path, IFileSystem* filesys)
{
    // FUN_00417800 (from FUN_005b0c30 with DALib::g_Data).
    char fullPath[MAX_PATH];
    int count = 0;
    GetFileSysPath(fullPath, path, filesys);
    INIReader reader;
    if (!reader.Open(fullPath, false) || !reader.ReadHeader())
        return count;

    do
    {
        if (!reader.IsHeader("TrueType"))
        {
            continue;
        }
        FixedString<0x80> nickname;
        nickname.length = 0;
        nickname.data[0] = '\0';
        FixedString<0x80> fontName;
        fontName.length = 0;
        fontName.data[0] = '\0';
        float fixedHeight = 0.0f;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr)
                {
                    nickname.length = 0;
                    nickname.data[0] = '\0';
                }
                else
                {
                    nickname.length = CopyBoundedString(nickname.data, 0x80, value);
                }
            }
            else if (reader.IsValue("font"))
            {
                char const* const value = reader.GetValueString(0);
                if (value == nullptr)
                {
                    fontName.length = 0;
                    fontName.data[0] = '\0';
                }
                else
                {
                    fontName.length = CopyBoundedString(fontName.data, 0x80, value);
                }
            }
            else if (reader.IsValue("fixed_height"))
            {
                fixedHeight = reader.GetValueFloat(0);
            }
        }
        // A default FontImp copied onto the list's end (FUN_00418bc0 / FUN_00418cd0).
        {
            CFontImp temp;
            g_FontList.insert(g_FontList.end(), temp);
        }
        CFontImp* const imp = &g_FontList.back();
        imp->SetName(nickname.data);
        // Retail's own test of the node pointer (never null).
        if (imp == nullptr)
            continue;

        FontDesc desc;
        desc.face = fontName.data;
        desc.fixedHeight = fixedHeight;
        desc.bold = false;
        desc.italic = false;
        desc.underline = false;
        if (imp->Init(desc))
        {
            ++count;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to create FONT font %s", g_FontCpp,
                  0xae4, nickname.data);
        }
    } while (reader.ReadHeader());
    return count;
}

IFont* FindMenuFontImp(char const* nickname)
{
    // FUN_004177b0: first list entry whose GetName() (vtable +0x04) matches, DACOM stricmp.
    for (std::list<CFontImp>::iterator it = g_FontList.begin(); it != g_FontList.end(); ++it)
    {
        if (_stricmp(it->GetName(), nickname) == 0)
        {
            return &*it;
        }
    }
    return nullptr;
}

void FontShutdown()
{
    // FUN_004174a0
    FontAtlasReleaseScratch();
    std::list<CFontImp>::iterator it = g_FontList.begin();
    while (it != g_FontList.end())
    {
        it = g_FontList.erase(it);
    }
    FontAtlasReleasePagePool();
    // FUN_00415050 inlined.
    NumberFaceResetAll();
    // Tail jump to FUN_00402d50.
    ScreenQuadResetDrawBatchCache();
}
