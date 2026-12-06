// TextRenderContext, DeviceTRC (fonts, images and GDI output) and the rich text font tables.
//
// The context that RenderDisplayList::execute draws or measures through; DeviceTRC is the GDI
// implementation, with its WinFont cache. The display list is in RenderDisplayList.cpp.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "Common/CmnMisc.h" // safe_strcpy (SetStandardFont)
#include "DACOM/DACOM.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <new>
#include <string>
#include <deque>
#include <list>
#include <vector>
#include <windows.h>

// ============================================================================
// TextRenderContext -- base class, virtual device interface.
// ============================================================================

CTextRenderContext::CTextRenderContext()
    : m_CurrentAttrs()
    , m_Unused20(0)
    , m_DefaultAttrs()
    , m_Unused28(0)
{
    // .text:06327380. Retail never writes +0x20 or +0x28; the port zeroes them.
    m_DefaultAttrs.packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_CurrentAttrs.packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_PosH = 0;
    m_PosV = 0;
    m_OriginH = 0;
    m_OriginV = 0;
}

CTextRenderContext::CTextRenderContext(const CTextRenderContext& other)
    : m_StateStack(other.m_StateStack)
    , m_AttrStack(other.m_AttrStack)
    , m_CurrentAttrs(other.m_CurrentAttrs)
    , m_Unused20(0)
    , m_DefaultAttrs(other.m_DefaultAttrs)
    , m_Unused28(0)
{
    // .text:06324e90 (list range inserts FUN_0632c3a0 / FUN_0632c420). +0x20 and +0x28 are not
    // copied (zeroed here).
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
    m_OriginV = other.m_OriginV;
    m_OriginH = other.m_OriginH;
}

CTextRenderContext& CTextRenderContext::operator=(const CTextRenderContext& other)
{
    // .text:06324f60. VC6 list::operator= on each list, same result as std::list's. +0x20 /
    // +0x28 are left alone. No self-assignment test beyond the lists'.
    m_StateStack = other.m_StateStack;
    m_AttrStack = other.m_AttrStack;
    m_CurrentAttrs = other.m_CurrentAttrs;
    m_DefaultAttrs = other.m_DefaultAttrs;
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
    m_OriginV = other.m_OriginV;
    m_OriginH = other.m_OriginH;
    return *this;
}

CTextRenderContext::~CTextRenderContext()
{
    // .text:06327c90 (ICF-shared with ~DeviceTRC): the two list destructors, m_AttrStack first.
}

const TextRenderAttributes& CTextRenderContext::GetCurrentAttributes()
{
    // .text:06327470 (ICF-shared with CSteering::GetAxisThrottle)
    return m_CurrentAttrs;
}

const TextRenderAttributes& CTextRenderContext::GetDefaultAttributes()
{
    // .text:06327480: the most recently pushed attributes, else m_DefaultAttrs (+0x24).
    if (m_AttrStack.size() == 0)
    {
        return m_DefaultAttrs;
    }
    return m_AttrStack.front();
}

void CTextRenderContext::SetCurrentAttributes(const TextRenderAttributes& attrs)
{
    // RVA 0xc74a0
    m_CurrentAttrs = attrs;
}

void CTextRenderContext::SetDefaultAttributes(const TextRenderAttributes& attrs)
{
    // RVA 0xc74b0
    m_DefaultAttrs = attrs;
}

void CTextRenderContext::PushDefaultAttributes()
{
    // .text:063274c0. Despite the name it pushes the CURRENT attributes;
    // get_default_attributes returns them.
    m_AttrStack.push_front(m_CurrentAttrs);
}

void CTextRenderContext::PopDefaultAttributes()
{
    // .text:06327510. No empty check in retail: an empty stack frees the head node itself (UB,
    // not reproduced); the port leaves an empty stack alone.
    if (m_AttrStack.empty())
    {
        return;
    }
    m_AttrStack.pop_front();
}

void CTextRenderContext::ClearDefaultAttributes()
{
    // .text:06327540
    m_AttrStack.clear();
}

void CTextRenderContext::SetPos(int h, int v)
{
    // RVA 0xC4E50
    m_PosH = h;
    m_PosV = v;
}

void CTextRenderContext::SetOrigin(int h, int v)
{
    // RVA 0xC4E70
    m_OriginH = h;
    m_OriginV = v;
}

int CTextRenderContext::GetPosH()
{
    // RVA 0xC75A0
    return m_PosH;
}

int CTextRenderContext::GetPosV()
{
    // RVA 0xC7580
    return m_PosV;
}

int CTextRenderContext::GetOriginH()
{
    // RVA 0xC75E0
    return m_OriginH;
}

int CTextRenderContext::GetOriginV()
{
    // RVA 0xC75C0
    return m_OriginV;
}

void CTextRenderContext::SetPosH(int h)
{
    // RVA 0xC75B0
    m_PosH = h;
}

void CTextRenderContext::SetPosV(int v)
{
    // RVA 0xC7590
    m_PosV = v;
}

void CTextRenderContext::SetOriginH(int h)
{
    // RVA 0xC75F0
    m_OriginH = h;
}

void CTextRenderContext::SetOriginV(int v)
{
    // RVA 0xC75D0
    m_OriginV = v;
}

void CTextRenderContext::PushState()
{
    // .text:06327690
    State saved;
    saved.attributes = m_CurrentAttrs.packed;
    saved.unused04 = 0; // retail leaves this stack dword unwritten; nothing reads it
    saved.posV = m_PosV;
    saved.posH = m_PosH;
    GetClipRect(saved.clipRect);
    m_StateStack.push_front(saved);
}

void CTextRenderContext::PopState()
{
    // .text:06327700. No empty check in retail: an empty stack restores from the head node's
    // uninitialised payload and frees the head (UB, not reproduced); the port leaves an empty
    // stack alone.
    if (m_StateStack.empty())
    {
        return;
    }
    const State& top = m_StateStack.front();
    m_CurrentAttrs.packed = top.attributes;
    m_PosV = top.posV;
    m_PosH = top.posH;
    SetClipRect(top.clipRect);
    m_StateStack.pop_front();
}

void CTextRenderContext::ResetToDefault()
{
    // .text:06327600. The "size %d" OutputDebugStringA is retail's own leak diagnostic
    // (FUN_06306fe0 formats). The non-empty branch after the clear is dead but kept as retail
    // has it. PosH / PosV are not touched.
    if (m_AttrStack.size() != 0)
    {
        char buffer[0x2000];
        _snprintf(buffer, 0x2000, "size %d\n", (int)m_AttrStack.size());
        OutputDebugStringA(buffer);
    }
    m_AttrStack.clear();
    if (m_AttrStack.size() == 0)
    {
        m_CurrentAttrs = m_DefaultAttrs;
    }
    else
    {
        m_CurrentAttrs = m_AttrStack.front();
    }
}

void CTextRenderContext::GetState(State& outState)
{
    // .text:06327410
    outState.attributes = m_CurrentAttrs.packed;
    outState.posH = m_PosH;
    outState.posV = m_PosV;
    GetClipRect(outState.clipRect);
}

void CTextRenderContext::SetState(const State& inState)
{
    // .text:06327440
    m_CurrentAttrs.packed = inState.attributes;
    m_PosV = inState.posV;
    m_PosH = inState.posH;
    SetClipRect(inState.clipRect);
}

// TextRenderContext's eleven device virtuals are pure (_purecall in .rdata:063a3de8).

// ============================================================================
// DeviceTRC -- GDI-based text rendering context.
// ============================================================================

// .data:063ed670 / .data:063ed674, both statically initialised to 2.
int CDeviceTRC::s_DropShadowX = 2;
int CDeviceTRC::s_DropShadowY = 2;

CDeviceTRC::CDeviceTRC()
{
    // .text:06327b40. MHdc +0x3C, ClipRect +0x40.
    m_MHdc = nullptr;
    m_ClipRect.left = 0;
    m_ClipRect.top = 0;
    m_ClipRect.right = 0;
    m_ClipRect.bottom = 0;
}

CDeviceTRC::CDeviceTRC(HDC inDC)
{
    // .text:06327bf0. Retail leaves ClipRect unwritten; the port zeroes it.
    m_MHdc = inDC;
    m_ClipRect.left = 0;
    m_ClipRect.top = 0;
    m_ClipRect.right = 0;
    m_ClipRect.bottom = 0;
}

CDeviceTRC::CDeviceTRC(const CDeviceTRC& other)
    : CTextRenderContext(other)
{
    // .text:063250f0
    m_MHdc = other.m_MHdc;
    m_ClipRect = other.m_ClipRect;
}

CDeviceTRC::~CDeviceTRC()
{
    // RVA 0xC7BA0
}

CDeviceTRC& CDeviceTRC::operator=(const CDeviceTRC& other)
{
    // .text:06325200
    CTextRenderContext::operator=(other);
    m_MHdc = other.m_MHdc;
    m_ClipRect = other.m_ClipRect;
    return *this;
}

// Constants local to this file.
namespace
{
    // The font table, retail DeviceTRC::mFont at .data:06401968: 32 styles x 8 bold/italic/
    // underline combinations of 0x7C-byte WinFont entries. A font index is (Style << 3) |
    // Combination, one byte of TextRenderAttributes::Packed.
    const int MAX_FONT_INDICES = 32;
    const int SUB_ENTRIES_PER_FONT = 8;
} // namespace
CDeviceTRC::WinFont CDeviceTRC::s_Font[256];

// The 32 standard styles, retail DAT_06409588. +0x00..+0x0B is the FontDesc SetStandardFont
// copies field by field (name, size, bold, italic, underline; its +0x0B byte is never written or
// read); name points at the block's own nameBuffer.
// Retail size 0x8c.
struct StandardFontStyle : CTextRenderContext::FontDesc
{
    char nameBuffer[0x80];      // +0x0C
};
// Types and helpers local to this file.
namespace
{
    StandardFontStyle g_StandardFonts[MAX_FONT_INDICES];

    // RVA 0xC5F20 (LAB_06325f20), a static initializer (table DAT_063ea574) that gives all 32
    // styles retail's built-in plain defaults in a repeating 4-style cycle starting at pattern 2.
    struct DefaultStandardFontsInit
    {
        DefaultStandardFontsInit()
        {
            static const char* const names[4] = {
                "Vibrocentric", "Vibrocentric", "Arial Unicode MS", "Arial Unicode MS"
            };
            static const unsigned long sizes[4] = { 16, 18, 22, 26 };
            for (int i = 0; i < MAX_FONT_INDICES; ++i)
            {
                const int pattern = (i + 2) % 4;
                StandardFontStyle& style = g_StandardFonts[i];
                // FUN_06326250 (inlined for the first three).
                style.name = style.nameBuffer;
                SafeStrcpy(style.nameBuffer, 0x80, names[pattern]);
                style.size = sizes[pattern];
                style.bold = 0;
                style.italic = 0;
                style.underline = 0;
            }
        }
    } g_DefaultStandardFontsInit;
} // namespace

// DAT_063ed608: eight three-dword rows whose third dword packs {bold, italic, underline} as
// bytes, indexed bold | italic<<1 | underline<<2.
struct RichFontCombination
{
    unsigned char bold;
    unsigned char italic;
    unsigned char underline;
};
// Helpers local to this file.
namespace
{
    const RichFontCombination g_FontCombinations[SUB_ENTRIES_PER_FONT] = {
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1},
    };

    // DAT_063ed668 (font scale) / DAT_063ed66c (image scale), DAT_0640a708 / DAT_0640a709.
    float g_RichTextFontScale = 1.0f;
} // namespace
namespace CmnText
{
    float g_RichTextImageScale = 1.0f; // declared in TextInternal.h (ImageNode reads it)
}
// Variables local to this file.
namespace
{
    bool g_RichTextInitialised = false;
    bool g_RichTextOsAboveNt4 = false;
} // namespace

// LAB_063277b0 -- mFont's element constructor. +0x3C and the TEXTMETRICA are not touched.
CDeviceTRC::WinFont::WinFont()
{
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_FontHandle = nullptr;
}

// FUN_063277d0 -- mFont's element destructor.
CDeviceTRC::WinFont::~WinFont()
{
    if (m_FontHandle != nullptr)
    {
        DeleteObject(m_FontHandle);
        m_FontHandle = nullptr;
    }
}

// FUN_063277f0 (thiscall on the WinFont) -- FontDesc to LOGFONTA. lfHeight is the UNSCALED
// size (+0x3C); the caller rescales it. No null guard on Desc.Name.
void CDeviceTRC::WinFont::BuildRichTextLogFont(CTextRenderContext::FontDesc const& desc)
{
    m_UnscaledSize = (int)desc.size;
    memset(&m_LogFont, 0, sizeof(m_LogFont));
    m_LogFont.lfHeight = m_UnscaledSize;
    m_LogFont.lfWidth = 0;
    m_LogFont.lfEscapement = 0;
    m_LogFont.lfOrientation = 0;
    m_LogFont.lfCharSet = 1;
    m_LogFont.lfOutPrecision = 4;
    m_LogFont.lfClipPrecision = 0;
    m_LogFont.lfQuality = 4;
    m_LogFont.lfPitchAndFamily = 0;
    m_LogFont.lfWeight = desc.bold != 0 ? 700 : 400;
    strncpy(m_LogFont.lfFaceName, desc.name, 0x1f);
    m_LogFont.lfFaceName[0x1f] = '\0';
    m_LogFont.lfItalic = desc.italic != 0 ? 1 : 0;
    m_LogFont.lfStrikeOut = 0;
    m_LogFont.lfUnderline = desc.underline != 0 ? 1 : 0;
}

// Helpers local to this file.
namespace
{
    // The delete sweep over all 256 entries that InitializeRichText and ShutdownRichText inline.
    void ReleaseAllRichTextFonts(CDeviceTRC::WinFont* fonts)
    {
        for (int index = 0; index < MAX_FONT_INDICES * SUB_ENTRIES_PER_FONT; ++index)
        {
            CDeviceTRC::WinFont& entry = fonts[index];
            if (entry.m_FontHandle != nullptr)
            {
                DeleteObject(entry.m_FontHandle);
                entry.m_FontHandle = nullptr;
            }
        }
    }

    // One style's eight bold/italic/underline fonts. Retail inlines this loop in both
    // DeviceTRC::static_set_font and ReinitializeRichTextFonts; only each combination row's flag
    // bytes survive (name and size come from Base). The scratch DC is not null-checked.
    void RebuildRichTextStyleFonts(CDeviceTRC::WinFont* styleFonts,
                                   CTextRenderContext::FontDesc const& base, float scale)
    {
        for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; ++sub)
        {
            CTextRenderContext::FontDesc desc = {};
            desc.name = base.name;
            desc.size = base.size;
            desc.bold = g_FontCombinations[sub].bold;
            desc.italic = g_FontCombinations[sub].italic;
            desc.underline = g_FontCombinations[sub].underline;

            CDeviceTRC::WinFont& entry = styleFonts[sub];
            entry.BuildRichTextLogFont(desc);

            if (entry.m_FontHandle != nullptr)
            {
                DeleteObject(entry.m_FontHandle);
                entry.m_FontHandle = nullptr;
            }

            entry.m_LogFont.lfHeight = (LONG)((double)entry.m_UnscaledSize * (double)scale);

            entry.m_FontHandle = CreateFontIndirectA(&entry.m_LogFont);
            if (entry.m_FontHandle != nullptr)
            {
                HDC tempDC = CreateCompatibleDC(nullptr);
                HGDIOBJ oldObj = SelectObject(tempDC, entry.m_FontHandle);
                GetTextMetricsA(tempDC, &entry.m_Metrics);
                SelectObject(tempDC, oldObj);
                DeleteDC(tempDC);
            }
            if (entry.m_FontHandle == nullptr)
            {
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                      "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0x48e,
                      "Failed to create font.\n");
            }
        }
    }
} // namespace

void __cdecl SetStandardFont(int styleIndex, CTextRenderContext::FontDesc const& desc)
{
    // .text:06326570. No bounds check: an index outside 0..31 writes past the table in retail
    // as well.
    StandardFontStyle& style = g_StandardFonts[styleIndex];
    SafeStrcpy(style.nameBuffer, 0x80, desc.name);
    style.name = style.nameBuffer;
    style.bold = desc.bold;
    style.italic = desc.italic;
    style.underline = desc.underline;
    style.size = desc.size;
}

bool __cdecl InitializeRichText(int screenHeight)
{
    // .text:06326340.
    if (g_RichTextInitialised)
    {
        ReleaseAllRichTextFonts(CDeviceTRC::s_Font);
        g_RichTextInitialised = false;
    }

    // 768.0f DAT_063a3db8, 600.0f DAT_063a3dbc. The exe passes its surface height
    // (DAT_00610854, at 005b1f64).
    g_RichTextFontScale = (float)((double)screenHeight / 768.0);
    g_RichTextImageScale = (float)((double)screenHeight / 600.0);

    // Doubled from the stored (float-rounded) scale.
    CDeviceTRC::s_DropShadowX = (int)((double)g_RichTextFontScale + (double)g_RichTextFontScale);
    CDeviceTRC::s_DropShadowY = CDeviceTRC::s_DropShadowX;

    // Fonts are not created here (see ReinitializeRichTextFonts). GetVersionExA is
    // version-shimmed on modern Windows; any answer above NT4 is retail's answer there too.
    OSVERSIONINFOA version;
    memset(&version, 0, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
#pragma warning(push)
#pragma warning(disable : 4996)
    if (GetVersionExA(&version) != 0)
    {
        g_RichTextOsAboveNt4 = version.dwMajorVersion > 4;
    }
    else
    {
        g_RichTextOsAboveNt4 = false;
    }
#pragma warning(pop)

    g_RichTextInitialised = true;
    return true;
}

void __cdecl ReinitializeRichTextFonts()
{
    // .text:06326410. Fonts are scaled by g_RichTextFontScale (DAT_063ed668).
    for (int styleIndex = 0; styleIndex < MAX_FONT_INDICES; ++styleIndex)
    {
        CDeviceTRC::WinFont* const styleFonts = &CDeviceTRC::s_Font[styleIndex * SUB_ENTRIES_PER_FONT];
        for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; ++sub)
        {
            if (styleFonts[sub].m_FontHandle != nullptr)
            {
                DeleteObject(styleFonts[sub].m_FontHandle);
                styleFonts[sub].m_FontHandle = nullptr;
            }
        }

        StandardFontStyle const& style = g_StandardFonts[styleIndex];
        CTextRenderContext::FontDesc base = {};
        base.name = style.name;
        base.size = style.size;
        RebuildRichTextStyleFonts(styleFonts, base, g_RichTextFontScale);
    }
}

void __cdecl ShutdownRichText()
{
    // .text:063265c0. The OS-version flag stays.
    ReleaseAllRichTextFonts(CDeviceTRC::s_Font);
    g_RichTextInitialised = false;
}

void __cdecl CDeviceTRC::StaticSetFont(int index, const FontDesc& desc, float scale)
{
    // .text:06327d50. No bounds check; the standard-style table is not touched.
    RebuildRichTextStyleFonts(&s_Font[index * SUB_ENTRIES_PER_FONT], desc, scale);
}

// Variables local to this file.
namespace
{
    std::string g_ImageRoot;
} // namespace

void __cdecl CDeviceTRC::SetImageRoot(const char* path)
{
    // .text:06327e60, root string DAT_0640956c. No null check of Path. An empty Path leaves
    // VC6's string with a null buffer, so the last-character test reads address -1 and faults;
    // that read is reproduced through a volatile pointer.
    g_ImageRoot = path;
    const uintptr_t buffer = g_ImageRoot.empty() ? 0 : (uintptr_t)g_ImageRoot.data();
    const volatile char* const last = reinterpret_cast<const volatile char*>((buffer + g_ImageRoot.size() - 1));
    if (*last != '\\')
    {
        g_ImageRoot += '\\';
    }
}

void __cdecl CDeviceTRC::SetDropShadowOffset(int x, int y)
{
    // RVA 0xC7FB0
    s_DropShadowX = x;
    s_DropShadowY = y;
}

void __cdecl CDeviceTRC::ReleaseFont(int index)
{
    // .text:06327fd0. No bounds check in retail.
    for (int sub = 0; sub < SUB_ENTRIES_PER_FONT; sub++)
    {
        WinFont* entry = &s_Font[index * SUB_ENTRIES_PER_FONT + sub];
        if (entry->m_FontHandle != nullptr)
        {
            DeleteObject(entry->m_FontHandle);
            entry->m_FontHandle = nullptr;
        }
    }
}

int CDeviceTRC::GetCellWidth() const
{
    // RVA 0xC8010 (DAT_064019c4). The attribute byte is the flat (Style<<3)|Sub index into
    // mFont; no bounds check. DAT_064019c4 is 0x18 past get_cell_height's DAT_064019ac, so this
    // is tmMaxCharWidth, not tmAveCharWidth.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.packed & 0xFF);
    return s_Font[combined].m_Metrics.tmMaxCharWidth;
}

int CDeviceTRC::GetCellHeight() const
{
    // RVA 0xC8020 (DAT_064019ac), as get_cell_width.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.packed & 0xFF);
    return s_Font[combined].m_Metrics.tmHeight;
}

void CDeviceTRC::GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const
{
    // .text:06328030. A null Text writes only Ascent/Descent -- Width/Height are left as they
    // were. No test of the DC.
    if (text == nullptr)
    {
        size.ascent = 0;
        size.descent = 0;
        return;
    }
    if (len == -1)
    {
        len = (int)wcslen(text);
    }

    HDC const dc = m_MHdc;
    const WinFont& entry = s_Font[(unsigned char)(m_CurrentAttrs.packed & 0xFF)];
    HGDIOBJ const oldFont = SelectObject(dc, entry.m_FontHandle);
    SIZE textSize;
    if (GetTextExtentPoint32W(m_MHdc, text, len, &textSize))
    {
        size.height = textSize.cy;
        size.width = textSize.cx;
    }
    else
    {
        size.width = 0;
        size.height = 0;
    }
    size.ascent = entry.m_Metrics.tmAscent;
    size.descent = entry.m_Metrics.tmDescent;
    SelectObject(dc, oldFont);
}

void CDeviceTRC::GetFontMetrics(int& ascent, int& descent) const
{
    // RVA 0xC80F0 (DAT_064019b0 / DAT_064019b4): the cached metrics of the current font, as
    // get_cell_width; MHdc is never touched.
    unsigned char const combined = (unsigned char)(m_CurrentAttrs.packed & 0xFF);
    ascent = s_Font[combined].m_Metrics.tmAscent;
    descent = s_Font[combined].m_Metrics.tmDescent;
}

void CDeviceTRC::GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int*, VisualSize&, int len) const
{
    // .text:06328120. The Widths and Size parameters are never touched. No test of the DC.
    if (text == nullptr || len == 0)
    {
        fitCount = 0;
        return;
    }

    // The font is selected before the wcslen.
    HDC const dc = m_MHdc;
    HGDIOBJ const oldFont = SelectObject(dc, s_Font[(unsigned char)(m_CurrentAttrs.packed & 0xFF)].m_FontHandle);
    if (len == -1)
    {
        len = (int)wcslen(text);
    }

    if (g_RichTextOsAboveNt4)
    {
        SIZE extent;
        if (GetTextExtentExPointW(m_MHdc, text, len, maxWidth, &fitCount, nullptr, &extent) == 0)
        {
            fitCount = 0;
        }
    }
    else
    {
        // NT4 and earlier: per-character GetCharWidthW. A character that would reach MaxWidth
        // exactly does not fit (>=).
        fitCount = 0;
        int totalWidth = 0;
        int remaining = len;
        const wchar_t* cur = text;
        while (remaining != 0)
        {
            int charWidth = 0;
            GetCharWidthW(m_MHdc, *cur, *cur, &charWidth);
            const int newTotal = totalWidth + charWidth;
            if (newTotal >= maxWidth)
            {
                break;
            }
            ++fitCount;
            ++cur;
            --remaining;
            totalWidth = newTotal;
        }
    }

    SelectObject(dc, oldFont);
}

void CDeviceTRC::ExecuteText(const wchar_t* text, bool draw, int len)
{
    // .text:06328240. No test of the DC. The text (with its 0x0A0A0A drop shadow) is drawn only
    // when bDraw is set; PosH advances by the measured width either way.
    if (text == nullptr)
    {
        return;
    }

    HDC const dc = m_MHdc;
    HGDIOBJ const oldFont = SelectObject(dc, s_Font[(unsigned char)(m_CurrentAttrs.packed & 0xFF)].m_FontHandle);
    if (len == -1)
    {
        len = (int)wcslen(text);
    }
    if (draw)
    {
        SetTextAlign(m_MHdc, 0);
        SetBkColor(m_MHdc, 0);
        SetBkMode(m_MHdc, TRANSPARENT);
        SetTextColor(m_MHdc, 0x0A0A0A);
        ExtTextOutW(m_MHdc, m_PosH + m_OriginH + s_DropShadowX, m_PosV + m_OriginV + s_DropShadowY,
                    ETO_CLIPPED, nullptr, text, len, nullptr);
        SetTextColor(m_MHdc, (m_CurrentAttrs.packed >> 8) & 0xFFFFFF);
        ExtTextOutW(m_MHdc, m_PosH + m_OriginH, m_PosV + m_OriginV, ETO_CLIPPED, nullptr, text, len, nullptr);
    }

    // Retail's SIZE is uninitialised stack and is added even when the call fails; the port
    // zeroes it (a failed measure advances by 0).
    SIZE textSize = {};
    GetTextExtentPoint32W(m_MHdc, text, len, &textSize);
    m_PosH += textSize.cx;

    SelectObject(dc, oldFont);
}

// DeviceTRC::BMPImage (RTTI .?AVBMPImage@DeviceTRC@@, vftable .rdata:063a4608, 0x18 bytes):
// the GDI bitmap behind every image DeviceTRC::create_image hands out. Scalar deleting
// destructor FUN_06327ad0.
class CDeviceTRC::CBMPImage : public CTextRenderContext::CTextImage  // retail: BMPImage
{
private:
    // Width (+0x04) / Height (+0x08) live in the Image base (ImageNode reads them there).
    HDC m_HdcSrc;       // +0x0C
    HBITMAP m_HBitmap;  // +0x10
    HGDIOBJ m_HOldBmp;  // +0x14

public:
    HDC GetHdcSrc() const { return m_HdcSrc; }

    // FUN_06327880, called only from create_image.
    explicit CBMPImage(const char* filename)
    {
        if (filename == nullptr)
        {
            m_Height = 0.0f;
            m_Width = 0.0f;
            m_HdcSrc = nullptr;
            m_HBitmap = nullptr;
            m_HOldBmp = nullptr;
            return;
        }

        // A UNC or drive-qualified name is used as given; anything else is appended to the
        // image root verbatim (set_image_root keeps its trailing '\\').
        std::string path;
        const char* loadPath = filename;
        const bool unc = filename[0] == '\\' && filename[1] == '\\';
        if (!unc && filename[1] != ':')
        {
            path.assign(g_ImageRoot, 0, std::string::npos);
            path.append(filename);
            loadPath = path.c_str();
        }

        m_Height = 0.0f;
        m_Width = 0.0f;
        m_HdcSrc = nullptr;
        m_HOldBmp = nullptr;
        m_HBitmap = (HBITMAP)LoadImageA(nullptr, loadPath, IMAGE_BITMAP, 0, 0,
                                      LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (m_HBitmap == nullptr)
        {
            // Retail formats through FUN_06306fe0.
            char buffer[0x2000];
            _snprintf(buffer, 0x2000, "Failed to load image from \"%s\"\n", loadPath);
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                  "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0x43e, buffer);
            return;
        }

        // GetObjectA's result is not checked: the DIBSECTION is zeroed first, so a failure
        // leaves Width / Height at 0.
        HDC screenDC = GetDC(nullptr);
        m_HdcSrc = CreateCompatibleDC(screenDC);
        if (m_HdcSrc != nullptr)
        {
            DIBSECTION dib;
            memset(&dib, 0, sizeof(dib));
            GetObjectA(m_HBitmap, sizeof(dib), &dib);
            m_Width = (float)dib.dsBm.bmWidth;
            m_Height = (float)dib.dsBm.bmHeight;
            m_HOldBmp = SelectObject(m_HdcSrc, m_HBitmap);
        }
        ReleaseDC(nullptr, screenDC);
    }

    // FUN_06327af0
    virtual ~CBMPImage() override
    {
        if (m_HdcSrc != nullptr)
        {
            SelectObject(m_HdcSrc, m_HOldBmp);
            DeleteDC(m_HdcSrc);
            m_HdcSrc = nullptr;
            m_HOldBmp = nullptr;
        }
        if (m_HBitmap != nullptr)
        {
            DeleteObject(m_HBitmap);
            m_HBitmap = nullptr;
        }
    }
};

void CDeviceTRC::ExecuteImage(const CTextImage* img, bool draw)
{
    // .text:06328370. Both axes are scaled by the one image scale (DAT_063ed66c). No null checks
    // on the image, its DC or this DC. Every image this context draws came from its own
    // create_image.
    const CBMPImage* const devImg = static_cast<const CBMPImage*>(img);
    if (draw)
    {
        StretchBlt(m_MHdc, m_OriginH + m_PosH, m_OriginV + m_PosV,
                   (int)((double)g_RichTextImageScale * devImg->m_Width),
                   (int)((double)g_RichTextImageScale * devImg->m_Height),
                   devImg->GetHdcSrc(), 0, 0,
                   (int)devImg->m_Width, (int)devImg->m_Height, SRCCOPY);
    }
    // The sum is formed before truncation.
    m_PosH = (int)((double)g_RichTextImageScale * devImg->m_Width + m_PosH);
}

void CDeviceTRC::SetClipRect(const RECT& newClip)
{
    // .text:063283f0. The rectangle is cached, DC or not.
    if (m_MHdc != nullptr)
    {
        if (newClip.bottom == newClip.top || newClip.left == newClip.right)
        {
            SelectClipRgn(m_MHdc, nullptr);
        }
        else
        {
            RECT offsetRc = newClip;
            OffsetRect(&offsetRc, m_OriginH, m_OriginV);
            HRGN const hrgn = CreateRectRgnIndirect(&offsetRc);
            if (hrgn != nullptr)
            {
                if (SelectClipRgn(m_MHdc, hrgn) == 0)
                {
                    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                          "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0x592,
                          "Failed to select clipping region into DC\n");
                }
                DeleteObject(hrgn);
            }
        }
    }
    m_ClipRect = newClip;
}

void CDeviceTRC::GetClipRect(RECT& outRect)
{
    // .text:063284d0. An error (-1) leaves the cache as it was.
    if (m_MHdc != nullptr)
    {
        HRGN const hrgn = CreateRectRgn(0, 0, 10, 10);
        const int result = GetClipRgn(m_MHdc, hrgn);
        if (result == 0)
        {
            m_ClipRect.left = 0;
            m_ClipRect.top = 0;
            m_ClipRect.right = 0;
            m_ClipRect.bottom = 0;
        }
        else if (result != -1)
        {
            RECT rgnBox;
            GetRgnBox(hrgn, &rgnBox);
            OffsetRect(&rgnBox, -m_OriginH, -m_OriginV);
            m_ClipRect = rgnBox;
        }
        DeleteObject(hrgn);
    }
    outRect = m_ClipRect;
}

CTextRenderContext::CTextImage* CDeviceTRC::CreateImage(const char* const filename)
{
    // .text:06328590. The object is returned whether or not the bitmap loaded.
    return new (std::nothrow) CBMPImage(filename);
}

void CDeviceTRC::DestroyImage(CTextImage* img)
{
    // .text:063285f0
    if (img != nullptr)
    {
        delete img;
    }
}

void CDeviceTRC::BindToDc(HDC inDC)
{
    // RVA 0x466b0
    m_MHdc = inDC;
}
