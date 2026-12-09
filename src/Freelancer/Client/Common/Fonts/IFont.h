// IFont and CFontImp: the font interface of freelancer.exe and its only implementation.
//
// An exe-local plain C++ interface, not a DACOM component. FontString holds the IFont* in
// FontIface. CFontImp is declared in src/Freelancer/Client/Common/Fonts/FontImp.h. Every slot
// that touches the face first re-derives the pixel height when the layout generation moved (the
// autoscale prelude, see CFontImp::RefreshScale); glyph metrics come from GDI on the font's own
// memory DC.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp (IFont, FontImp).

#pragma once

struct tagLOGFONTA;
struct HFONT__;

// Alignment of a text in its box: FontStringDrawOrigin::HorizontalAlign / VerticalAlign,
// CTextWin::m_HorizontalAlign and the justification of a text control. Any other value aligns
// at the start.
enum FontAlign : unsigned
{
    FONT_ALIGN_START = 0,  // left, or top
    FONT_ALIGN_CENTER = 1,
    FONT_ALIGN_END = 2,    // right, or bottom
};

class IFont
{
public:
    // The id string's text (CFontImp::m_ID, "%s,%d" written by CFontImp::Init). Caller not
    // identified.
    virtual char const* GetID() = 0;
    // The nickname (FindMenuFontImp matches it).
    virtual char const* GetName() = 0;
    // fixed_height.
    virtual float GetFixedHeight() = 0;
    // The autoscale prelude, then the realized HFONT. The glyph atlas rasterizer selects it
    // into its scratch DC (CFontStringChild::Rasterize).
    virtual HFONT__* GetHFont() = 0;
    // The autoscale prelude, then the LOGFONTA the face was built from. CFLIMEInputBox hands it
    // to IMEInputBox's constructor.
    virtual tagLOGFONTA const* GetLogFont() = 0;
    // The ratio-target autoscale prelude, then GetCharWidthW of one character as a float
    // (FontStringWordWrap). Named GetGlyphAdvance: Windows.h maps GetCharWidth to
    // GetCharWidthA/W.
    virtual float GetGlyphAdvance(wchar_t ch) = 0;
    // The autoscale prelude, then the realized TEXTMETRIC height or, with no HFONT,
    // GetInitLineHeight. CUIListBoxBase::Update divides the cursor offset by it to find the
    // hovered row.
    virtual int GetLineHeight() = 0;
    // The tmHeight CFontImp::Init snapshots.
    virtual int GetInitLineHeight() = 0;
    // Measure a string: outWH[0] = width, outWH[1] = height.
    virtual void MeasureString(int* outWH, wchar_t const* text, int len) = 0;
    // The ratio-target autoscale prelude, then the number of leading characters whose summed
    // GetCharWidthW stays within maxWidth (len == -1: wcslen).
    virtual int ProbeString(int maxWidth, wchar_t const* text, int len) = 0;
    // The ratio-target autoscale prelude, then GetCharWidthW for each of len characters
    // (len == -1: wcslen) into outWidths[i]; returns the sum. Callers: the NumberString face
    // build (NumberFace::Rebuild, CNumberStringChild::GetSize) with the glyph string's capacity
    // as len.
    virtual int GetCharWidths(wchar_t const* text, int len, int* outWidths) = 0;
};

static_assert(sizeof(void*) == 4, "IFont is 32-bit exe");
