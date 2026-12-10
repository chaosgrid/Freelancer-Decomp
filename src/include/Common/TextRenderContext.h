// The text renderers: VisualSize, the text attributes, CTextRenderContext, the rich-text
// entry points and CDeviceTRC.
//
// Retail: Common.dll, classes TextRenderContext and DeviceTRC.

#pragma once

#include "Common/RichText.h"

#include <windows.h>
#include <list>

// ============================================================================
// VisualSize — output struct for text/image measurement.
// ============================================================================
struct VisualSize
{
    int Width;
    int Height;
    int Ascent;
    int Descent;
};

// The bit fields of TextRenderAttributes::Packed (the "data" / "mask" of an RDLX <TRA> node):
// bits 0-2 the bold / italic / underline switches (rdlx attributes "bold", "italic",
// "underline"), bits 3-7 the font style index ("font", 1-based in the file), bits 8-31 the
// colour ("color"). CDeviceTRC indexes its font cache with the low byte, (Style << 3) | styles.
enum TextAttr : unsigned int
{
    TEXT_ATTR_BOLD = 0x01,
    TEXT_ATTR_ITALIC = 0x02,
    TEXT_ATTR_UNDERLINE = 0x04,
    TEXT_ATTR_STYLE_MASK = 0x07,
    TEXT_ATTR_FONT_MASK = 0xf8,
    TEXT_ATTR_COLOR_MASK = 0xffffff00,
};

// ============================================================================
// TextRenderAttributes — opaque attribute bundle; only the first dword is ever copied.
// The members that hold one take 8 bytes in the original (the current and default attributes
// of CTextRenderContext, CTRANode's attributes, the rich edit cell, the text message button's
// m_CaptionAttrs); the second dword is never read or written. Here the struct is one dword and
// the other four bytes are separate members (m_Unused20, m_Unused28, CTRANode::m_Unused08,
// CUITextMsgButton::m_Field4c4). Declaring the struct as 8 bytes (copies would then move both
// dwords) changes the size and layout of the holders and the code of 38 functions in
// Common.dll and 59 in freelancer.exe, so it stays so.
// ============================================================================
struct TextRenderAttributes
{
    unsigned long Packed;   // packed attributes (font/style/color)
};

// LineParser32 and TextFile32 (INI infrastructure) are declared in INIReader.h and
// ported in TextFile.cpp.

// ============================================================================
// CTextRenderContext — base class for text rendering.
// ============================================================================
class COMMON_API CTextRenderContext  // retail: TextRenderContext
{
public:
    // CImageNode holds a pointer to one of these.
    class CTextImage;

    // The record PushState saves and GetState / SetState fill and apply. Unused04 is never
    // written or read.
    struct State
    {
        unsigned long Attributes;   // m_CurrentAttrs
        unsigned long Unused04;     // never written or read
        int PosV;                   // m_PosV
        int PosH;                   // m_PosH
        RECT ClipRect;              // GetClipRect / SetClipRect
    };

    // A font style as SetStandardFont takes it; CDeviceTRC::WinFont::BuildRichTextLogFont
    // turns it into a LOGFONTA.
    struct FontDesc
    {
        char const* Name;
        unsigned long Size;     // scaled by the RichText screen factor before use
        unsigned char Bold;
        unsigned char Italic;
        unsigned char Underline;
        unsigned char Unused0B; // alignment byte, never read
    };

    // The original exports nothing of CTextImage itself (no constructor or destructor), so it
    // is not COMMON_API: the only concrete image is CDeviceTRC's, created and destroyed inside
    // Common.dll through CreateImage / DestroyImage.
    class CTextImage  // retail: Image
    {
    public:
        virtual ~CTextImage() {}

        // CImageNode::GetVisualSize reads both through the base pointer; the
        // CDeviceTRC::CBMPImage constructor fills them.
        float Width;
        float Height;
    };

    virtual ~CTextRenderContext();

    CTextRenderContext();
    CTextRenderContext(const CTextRenderContext& other);
    CTextRenderContext& operator=(const CTextRenderContext& other);

    // Attribute management
    const TextRenderAttributes& GetCurrentAttributes();  // retail: get_current_attributes
    const TextRenderAttributes& GetDefaultAttributes();  // retail: get_default_attributes
    void SetCurrentAttributes(const TextRenderAttributes& attrs);  // retail: set_current_attributes
    void SetDefaultAttributes(const TextRenderAttributes& attrs);  // retail: set_default_attributes
    void PushDefaultAttributes();  // retail: push_default_attributes
    void PopDefaultAttributes();  // retail: pop_default_attributes
    void ClearDefaultAttributes();  // retail: clear_default_attributes

    // Position/origin
    void SetPos(int h, int v);  // retail: set_pos
    void SetOrigin(int h, int v);  // retail: set_origin
    // Non-const in the original.
    int GetPosH();  // retail: get_pos_h
    int GetPosV();  // retail: get_pos_v
    int GetOriginH();  // retail: get_origin_h
    int GetOriginV();  // retail: get_origin_v
    void SetPosH(int h);  // retail: set_pos_h
    void SetPosV(int v);  // retail: set_pos_v
    void SetOriginH(int h);  // retail: set_origin_h
    void SetOriginV(int v);  // retail: set_origin_v

    // State stack
    void PushState();  // retail: push_state
    void PopState();  // retail: pop_state
    void ResetToDefault();  // retail: reset_to_default

    // Virtual device interface. The original exports none of these for the base class, so they
    // are pure here; CDeviceTRC implements them.
    virtual int GetCellWidth() const = 0;
    virtual int GetCellHeight() const = 0;
    virtual void GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const = 0;
    virtual void GetFontMetrics(int& ascent, int& descent) const = 0;
    virtual void GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int* widths, VisualSize& size, int len) const = 0;
    virtual void ExecuteText(const wchar_t* text, bool draw, int len) = 0;
    // CImageNode::Execute passes its image and its own bool through.
    virtual void ExecuteImage(const CTextImage* img, bool draw) = 0;
    virtual void SetClipRect(const RECT& clipRect) = 0;
    virtual void GetClipRect(RECT& outRect) = 0;
    virtual CTextImage* CreateImage(const char* const filename) = 0;
    virtual void DestroyImage(CTextImage* img) = 0;

private:
    // State save/restore. Private in the original; besides the class only LayoutRichText calls them,
    // so it is a friend.
    friend COMMON_API bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl,
                                                  int maxWidth, RenderDisplayList& outRdl,
                                                  int originH, int originV, bool singleLine,
                                                  int* outHeight, bool wordWrap);
    void GetState(State& outState);  // retail: get_state
    void SetState(const State& inState);  // retail: set_state

    // Two stacks at the front: PushState / PushDefaultAttributes insert at the front and
    // PopState / PopDefaultAttributes / GetDefaultAttributes use the front node.
    // LayoutRichText and RenderDisplayList::GetDimensions push onto m_StateStack directly.
    std::list<State> m_StateStack;
    std::list<TextRenderAttributes> m_AttrStack;

protected:
    TextRenderAttributes m_CurrentAttrs; // current attributes

private:
    unsigned long m_Unused20;     // never written or read by the original
    TextRenderAttributes m_DefaultAttrs; // default attributes
    unsigned long m_Unused28;     // never written or read by the original

protected:
    int m_PosV;
    int m_PosH;
    int m_OriginV;
    int m_OriginH;
};

// ============================================================================
// RichText global entry points.
// ============================================================================

// Frees every cached font, sets both screen scale factors from the screen height
// (ScaleX = H/768, ScaleY = H/600 — the two reference heights, 1024x768 and 800x600), derives
// the drop-shadow offset as (int)(2 * ScaleX), and records whether the OS major version is
// above 4. Always returns true. The exe passes its surface height.
COMMON_API bool __cdecl InitializeRichText(int screenHeight);

// Rebuilds all 32 styles x 8 bold/italic/underline combinations of cached GDI fonts.
COMMON_API void __cdecl ReinitializeRichTextFonts();

// Registers one of the 32 standard styles. The face name is copied into the registry's own
// 0x80-byte buffer.
COMMON_API void __cdecl SetStandardFont(int styleIndex, CTextRenderContext::FontDesc const& desc);

// Frees every cached font and clears the initialised flag.
COMMON_API void __cdecl ShutdownRichText();

// ============================================================================
// CDeviceTRC — concrete CTextRenderContext using Win32 GDI: adds the DC and the cached clip
// rectangle.
// ============================================================================
class COMMON_API CDeviceTRC : public CTextRenderContext  // retail: DeviceTRC
{
public:
    CDeviceTRC();
    CDeviceTRC(HDC inDC);
    CDeviceTRC(const CDeviceTRC& other);
    virtual ~CDeviceTRC();

    CDeviceTRC& operator=(const CDeviceTRC& other);

    // One cached GDI font: an entry of s_Font. s_Font is 32 styles x 8 bold/italic/underline
    // combinations, row-major, so a font index is (Style << 3) | Combo. Each entry keeps its
    // HFONT, the LOGFONTA it was created from and its TEXTMETRICA. Nothing of WinFont is
    // exported.
    class WinFont
    {
    public:
        // The constructor zeroes LogFont and FontHandle and leaves UnscaledSize and Metrics;
        // the destructor deletes FontHandle if set. They are s_Font's element constructor and
        // destructor.
        WinFont();
        ~WinFont();

        // FontDesc to LOGFONTA. lfHeight is the unscaled size (UnscaledSize); the caller
        // rescales it. No null guard on desc.Name. Defined in TextRenderContext.cpp.
        void BuildRichTextLogFont(CTextRenderContext::FontDesc const& desc);

        LOGFONTA LogFont;
        int UnscaledSize;           // BuildRichTextLogFont stashes the unscaled size here (signed)
        HFONT FontHandle;
        TEXTMETRICA Metrics;
    };

    // Static methods
    // Rebuilds the eight fonts of one style from desc, scaled by scale.
    // retail: static_set_font
    static void __cdecl StaticSetFont(int index, const FontDesc& desc, float scale);
    static void __cdecl SetImageRoot(const char* path);  // retail: set_image_root
    static void __cdecl SetDropShadowOffset(int x, int y);  // retail: set_drop_shadow_offset
    static void __cdecl ReleaseFont(int index);  // retail: release_font

    // Overrides
    virtual int GetCellWidth() const override;  // retail: get_cell_width
    virtual int GetCellHeight() const override;  // retail: get_cell_height
    // retail: get_text_visual_size
    virtual void GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const override;
    // retail: get_font_metrics
    virtual void GetFontMetrics(int& ascent, int& descent) const override;
    // retail: get_text_fit
    virtual void GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int* widths, VisualSize& size, int len) const override;
    // retail: execute_text
    virtual void ExecuteText(const wchar_t* text, bool draw, int len) override;
    virtual void ExecuteImage(const CTextImage* img, bool draw) override;  // retail: execute_image
    virtual void SetClipRect(const RECT& newClip) override;  // retail: set_clip_rect
    virtual void GetClipRect(RECT& outRect) override;  // retail: get_clip_rect
    // The pointer parameter itself is const in the original.
    virtual CTextImage* CreateImage(const char* const filename) override;  // retail: create_image
    virtual void DestroyImage(CTextImage* img) override;  // retail: destroy_image

    void BindToDc(HDC inDC);  // retail: bind_to_dc

private:
    // The RichText entry points write the shadow offsets and free / rebuild s_Font.
    friend COMMON_API bool __cdecl InitializeRichText(int screenHeight);
    friend COMMON_API void __cdecl ReinitializeRichTextFonts();
    friend COMMON_API void __cdecl ShutdownRichText();

    // The concrete image CreateImage returns; nothing of it is exported, so it is defined in
    // TextRenderContext.cpp.
    class CBMPImage;

    // Private static data, exported.
    static int s_DropShadowX;  // retail: mDropShadowX
    static int s_DropShadowY;  // retail: mDropShadowY
    static WinFont s_Font[256];  // retail: mFont

    HDC m_MHdc;
    // The cached clip rectangle in context coordinates. SetClipRect stores its argument here;
    // GetClipRect refreshes it from the DC's clip region (zeroed when the DC has none) and
    // returns it. Both constructors zero it (the original's CDeviceTRC(HDC) leaves it unset).
    RECT m_ClipRect;
};
