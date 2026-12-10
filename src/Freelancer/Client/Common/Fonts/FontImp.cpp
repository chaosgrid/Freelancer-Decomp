// CFontImp, the TrueType font: realising the GDI face at the current resolution, measuring and
// auto-scaling text, and the font list loaded from fonts.ini.
//
// The class is described in FontImp.h. The widescreen adjustments are port-only.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontImp.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "FontAtlas.h"
#include "FontString.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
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

// The calibration pangram every autoscale search measures.
wchar_t const g_Pangram[] = L"In the beginning the Earth was without form and void.";

// The reference width factor (1/800) of the ComputeScaleDelta target.
float const PANGRAM_WIDTH_SCALE = 0.00125f;

// The 800 x 600 reference surface the font heights are designed for.
int const REFERENCE_SURFACE_WIDTH = 800;
double const REFERENCE_SURFACE_HEIGHT = 600.0;

// The font list. At exit every font left in it is destroyed.
std::list<CFontImp> g_FontList;

// "Measure the whole string in one call", initially set. The first MeasureString settles it from
// the OS version: set when dwMajorVersion > 4, cleared when GetVersionExA fails.
bool g_FontWholeStringExtent = true;
// Once-guard of that probe, set before GetVersionExA is called.
bool g_FontOsVersionProbed = false;

// FixedString<64> formatting: vsprintf into a 0x40-byte stack buffer, then the FixedString<64>
// assignment (strlen clamped to 0x3f, copy, terminator, length).
// Retail: 0x004183c0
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

// Retail: 0x00417d50
CFontImp::CFontImp()
    : m_FixedHeight(0.0f)
    , m_InitLineHeight(0)
    , m_Dc(nullptr)
    , m_Font(nullptr)
    , m_RealizedHeight(0)
    , m_LayoutGeneration(0)
{
    m_Name.Length = 0;
    m_Name.Data[0] = '\0';
    m_ID.Length = 0;
    m_ID.Data[0] = '\0';
    m_Face.Length = 0;
    m_Face.Data[0] = '\0';
}

// Retail: 0x00416490
CFontImp::~CFontImp()
{
    // The handles are only forgotten -- no DeleteObject / DeleteDC.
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

// Retail: 0x00417ca0
void CFontImp::SetName(char const* nickname)
{
    if (m_ID.Length == 0)
    {
        m_ID = nickname;
    }
    m_Name = nickname;
}

// Retail: 0x00415ea0
bool CFontImp::Realize(int height)
{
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
              m_Name.Data, height);
        return false;
    }
    m_RealizedHeight = height;
    SelectObject(m_Dc, m_Font);
    GetTextMetricsA(m_Dc, &m_Metrics);
    m_LayoutGeneration = g_FontLayoutGeneration;
    return true;
}

// Retail: 0x00415e40
double CFontImp::MeasurePangramRatio(int height, int width)
{
    // The measured width is read unsigned.
    Realize(height);
    int extent[2];
    MeasureString(extent, g_Pangram, -1);
    return (double)(unsigned)extent[0] / (double)width;
}

// Retail: 0x00416f50
int CFontImp::SearchScaleDelta(float fixed, int screenW, int screenH, float target)
{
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
    // The tolerance is a double.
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
    // The surface width both scale-delta searches read. The original uses the surface width
    // itself; here it is the width a 4:3 surface of this height would have, so the
    // pangram is fitted to the same share of the (Hor+, height-scaled) interface as on 4:3 --
    // the full width would grow every font by the Hor+ factor. It is also the cache key, which
    // then tells 1280x720 from 1280x960.
    int FontSurfaceWidth()
    {
        return (int)std::floor(WidescreenEquivalentSurfaceWidth() + 0.5);
    }
} // namespace

// Retail: 0x00416110
int CFontImp::ComputeScaleDelta()
{
    if (m_FixedHeight == 0.0f)
    {
        return 0;
    }
    // Cached per surface width.
    int const surfaceWidth = FontSurfaceWidth();
    std::map<int, int>::iterator const hit = m_ScaleDeltaByWidth.find(surfaceWidth);
    if (hit != m_ScaleDeltaByWidth.end())
    {
        return hit->second;
    }
    bool const hadFont = m_Font != nullptr;
    int const oldHeight = m_RealizedHeight;
    Realize((int)std::floor((double)m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5));
    int extent[2];
    MeasureString(extent, g_Pangram, -1);
    float const target = (float)((double)(unsigned)extent[0] *
                                            (double)PANGRAM_WIDTH_SCALE);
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
        (int)std::floor((double)m_FixedHeight * REFERENCE_SURFACE_HEIGHT + 0.5),
        REFERENCE_SURFACE_WIDTH);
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

// Retail: 0x00415a80
bool CFontImp::Init(FontDesc const& desc)
{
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
    // As in the original: the format has %d but no argument is passed, so the number is
    // whatever vsprintf finds in the argument list.
    FontIDFormat(&m_ID, "%s,%d", desc.Face);
    m_Face = desc.Face;
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_LogFont.lfWidth = 0;
    m_LogFont.lfEscapement = 0;
    m_LogFont.lfOrientation = 0;
    m_LogFont.lfWeight = desc.Bold ? 700 : 400;
    m_LogFont.lfCharSet = 1;                     // DEFAULT_CHARSET
    m_LogFont.lfOutPrecision = 4;                // OUT_TT_PRECIS
    m_LogFont.lfClipPrecision = 0;
    m_LogFont.lfQuality = 4;                     // ANTIALIASED_QUALITY
    m_LogFont.lfPitchAndFamily = 0;
    strncpy(m_LogFont.lfFaceName, m_Face.Data, 0x1f);
    m_LogFont.lfFaceName[0x1f] = '\0';
    m_LogFont.lfItalic = desc.Italic ? 1 : 0;
    m_LogFont.lfUnderline = desc.Underline ? 1 : 0;
    m_LogFont.lfStrikeOut = 0;
    if (m_Dc == nullptr)
    {
        m_Dc = CreateCompatibleDC(nullptr);
    }
    m_FixedHeight = desc.FixedHeight;
    // The autoscale prelude (the generation is 0 here and g_FontLayoutGeneration never is, so
    // it always runs).
    RefreshScale(false);
    m_InitLineHeight = m_Metrics.tmHeight;
    return true;
}

// Retail: 0x00416550
char const* CFontImp::GetID()
{
    return m_ID.Data;
}

// Retail: 0x00416560
char const* CFontImp::GetName()
{
    return m_Name.Data;
}

// Retail: 0x00416ad0
float CFontImp::GetFixedHeight()
{
    return m_FixedHeight;
}

// Retail: 0x00416570
HFONT__* CFontImp::GetHFont()
{
    RefreshScale(false);
    return m_Font;
}

// Retail: 0x00416820
LOGFONTA const* CFontImp::GetLogFont()
{
    RefreshScale(false);
    return &m_LogFont;
}

// Retail: 0x00416dc0
float CFontImp::GetGlyphAdvance(wchar_t ch)
{
    RefreshScale(true);
    // GetCharWidthW result not checked.
    HDC const selectedDc = m_Dc;
    HGDIOBJ const previous = SelectObject(selectedDc, m_Font);
    UINT const glyph = (unsigned short)ch;
    INT width = 0;
    GetCharWidthW(m_Dc, glyph, glyph, &width);
    float const advance = (float)width;
    SelectObject(selectedDc, previous);
    return advance;
}

// Retail: 0x00416af0
int CFontImp::GetLineHeight()
{
    RefreshScale(false);
    if (m_Font != nullptr)
    {
        return m_Metrics.tmHeight;
    }
    return GetInitLineHeight();
}

// Retail: 0x00416ae0
int CFontImp::GetInitLineHeight()
{
    return m_InitLineHeight;
}

// Retail: 0x00415f60
void CFontImp::MeasureString(int* outWH, wchar_t const* text, int len)
{
    // outWH is the SIZE the caller passes by pointer; both halves are written on every path.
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
            ok = GetTextExtentPointW(selectedDc, text, len, &extent);
        }
        else
        {
            // Per-glyph sum through GetCharWidthW. The count is compared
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

// Retail: 0x004172b0
int CFontImp::ProbeString(int maxWidth, wchar_t const* text, int len)
{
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
    // Stop once the sum reaches maxWidth or the next character would pass it; both compares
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

// Retail: 0x004170e0
int CFontImp::GetCharWidths(wchar_t const* text, int len, int* outWidths)
{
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

// Retail: 0x00417800
int LoadFonts(char const* path, IFileSystem* filesys)
{
    // Called at startup with DALib::g_Data.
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
        nickname.Length = 0;
        nickname.Data[0] = '\0';
        FixedString<0x80> fontName;
        fontName.Length = 0;
        fontName.Data[0] = '\0';
        float fixedHeight = 0.0f;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr)
                {
                    nickname.Length = 0;
                    nickname.Data[0] = '\0';
                }
                else
                {
                    nickname.Length = CopyBoundedString(nickname.Data, 0x80, value);
                }
            }
            else if (reader.IsValue("font"))
            {
                char const* const value = reader.GetValueString(0);
                if (value == nullptr)
                {
                    fontName.Length = 0;
                    fontName.Data[0] = '\0';
                }
                else
                {
                    fontName.Length = CopyBoundedString(fontName.Data, 0x80, value);
                }
            }
            else if (reader.IsValue("fixed_height"))
            {
                fixedHeight = reader.GetValueFloat(0);
            }
        }
        // A default CFontImp copied onto the list's end.
        {
            CFontImp temp;
            g_FontList.insert(g_FontList.end(), temp);
        }
        CFontImp* const imp = &g_FontList.back();
        imp->SetName(nickname.Data);
        // As in the original: a test of the node pointer, which is never null.
        if (imp == nullptr)
            continue;

        FontDesc desc;
        desc.Face = fontName.Data;
        desc.FixedHeight = fixedHeight;
        desc.Bold = false;
        desc.Italic = false;
        desc.Underline = false;
        if (imp->Init(desc))
        {
            ++count;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to create FONT font %s", g_FontCpp,
                  0xae4, nickname.Data);
        }
    } while (reader.ReadHeader());
    return count;
}

// Retail: 0x004177b0
IFont* FindMenuFontImp(char const* nickname)
{
    // First list entry whose GetName() matches, DACOM stricmp.
    for (std::list<CFontImp>::iterator it = g_FontList.begin(); it != g_FontList.end(); ++it)
    {
        if (_stricmp(it->GetName(), nickname) == 0)
        {
            return &*it;
        }
    }
    return nullptr;
}

// Retail: 0x004174a0
void FontShutdown()
{
    FontAtlasReleaseScratch();
    std::list<CFontImp>::iterator it = g_FontList.begin();
    while (it != g_FontList.end())
    {
        it = g_FontList.erase(it);
    }
    FontAtlasReleasePagePool();
    NumberFaceResetAll();
    ScreenQuadResetDrawBatchCache();
}
