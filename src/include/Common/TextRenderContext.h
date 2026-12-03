// The text renderers: VisualSize, the text attributes, CTextRenderContext, the rich-text
// entry points and CDeviceTRC.
//
// Retail: Common.dll, classes TextRenderContext and DeviceTRC.

#pragma once

#include "Common/RichText.h"

#include <windows.h> // RECT, HDC, HFONT
#include <list>

// ============================================================================
// VisualSize — output struct for text/image measurement. Size 0x10.
// ============================================================================
struct VisualSize
{
    int width;      // +0x00
    int height;     // +0x04
    int ascent;     // +0x08
    int descent;    // +0x0C
};
static_assert(sizeof(VisualSize) == 0x10, "VisualSize must be 0x10");

// The bit fields of TextRenderAttributes::Packed (the "data" / "mask" of an RDLX <TRA> node):
// bits 0-2 the bold / italic / underline switches (rdlx attributes "bold", "italic",
// "underline"), bits 3-7 the font style index ("font", 1-based in the file), bits 8-31 the
// colour ("color"). DeviceTRC indexes its font cache with the low byte, (Style << 3) | styles.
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
// TextRenderAttributes — opaque attribute bundle. Retail copies only first dword.
// The members that hold one occupy 8 bytes in retail (TextRenderContext +0x1c / +0x24, TRANode
// +0x04, the rich edit cell, the text message button's CaptionAttrs); the second dword is never
// read or written. The port declares the struct as one dword and keeps the other four bytes as
// separate members (m_Unused20, Unused28, TRANode::Unused08, UiTextMsgButton::Field4c4). Declaring
// the struct as 8 bytes (copies would then move both dwords) changes the size and layout of the
// holders and the code of 38 functions in Common.dll and 59 in freelancer.exe, so it stays so.
// ============================================================================
struct TextRenderAttributes
{
    unsigned long packed;   // +0x00  packed attributes (font/style/color)
};

// LineParser32 and TextFile32 (INI infrastructure) are declared in INIReader.h and
// ported in TextFile.cpp.

// ============================================================================
// TextRenderContext — base class for text rendering. Has vtable. Size 0x3C.
// Layout from ctor @ RVA 0xc7380.
// ============================================================================
class COMMON_API CTextRenderContext  // retail: TextRenderContext
{
public:
    // ImageNode holds a pointer to one of these (PBVImage@TextRenderContext@@). Nothing about
    // the class itself is exported, so the port declares only the name. Retail mangles it
    // as a class (VImage@TextRenderContext@@ in ?destroy_image@DeviceTRC@@UAEXPAVImage@...).
    class CTextImage;

    // Nested types. Retail's State is 0x20 bytes: get_state (.text:06327410) writes +0x00/+0x08/
    // +0x0C and tail-calls get_clip_rect(&+0x10); set_state (.text:06327440) reads the same and
    // tail-calls set_clip_rect(+0x10). push_state builds the same record on its stack. The copy
    // helper FUN_0632d510 copies every dword except +0x04, which nothing ever writes or reads.
    struct State
    {
        unsigned long attributes;   // +0x00  m_CurrentAttrs (TRC+0x1C)
        unsigned long unused04;     // +0x04  never written or read by retail
        int posV;                   // +0x08  TRC+0x2C
        int posH;                   // +0x0C  TRC+0x30
        RECT clipRect;              // +0x10  get_clip_rect / set_clip_rect
    };

    // Layout recovered from SetStandardFont (Common.dll 0xc6570): +0x00 is a char*, +0x04 a
    // dword, and +0x08..+0x0A three flag bytes. FUN_063277f0, which turns a style into a
    // LOGFONTA, reads exactly these.
    struct FontDesc
    {
        char const* name;       // +0x00
        unsigned long size;     // +0x04 — scaled by the RichText screen factor before use
        unsigned char bold;    // +0x08
        unsigned char italic;  // +0x09
        unsigned char underline; // +0x0A
        unsigned char unused0B; // alignment byte, never read
        // 0x0C bytes: DeviceTRC::static_set_font builds one in a 0x0C-byte stack frame for
        // the LOGFONT builder FUN_063277f0.
    };

    // Retail exports nothing of Image itself (no ctor, dtor or vftable), so it is not
    // COMMON_API: the only concrete image is DeviceTRC's, created and destroyed inside
    // Common.dll through create_image / destroy_image.
    class CTextImage  // retail: Image
    {
    public:
        virtual ~CTextImage() {}

        // ImageNode::GetVisualSize reads both through the base pointer;
        // DeviceTRC::BMPImage's ctor (FUN_06327880) fills them.
        float m_Width;    // +0x04
        float m_Height;   // +0x08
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
    // Non-const in retail (QAE).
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

    // Virtual device interface. TextRenderContext's vftable (.rdata:063a3de8) holds the dtor
    // and then eleven _purecall slots (0x06391fb0), and retail exports none of these for the
    // base class, so they are pure here. DeviceTRC (.rdata:063a3e1c) fills them in this order.
    virtual int GetCellWidth() const = 0;                                          // +0x04
    virtual int GetCellHeight() const = 0;                                         // +0x08
    virtual void GetTextVisualSize(const wchar_t* text, VisualSize& size, int len) const = 0; // +0x0C
    virtual void GetFontMetrics(int& ascent, int& descent) const = 0;              // +0x10
    virtual void GetTextFit(const wchar_t* text, int maxWidth, int& fitCount,
                              int* widths, VisualSize& size, int len) const = 0;     // +0x14
    virtual void ExecuteText(const wchar_t* text, bool draw, int len) = 0;         // +0x18
    // ImageNode::Execute (0x06329620) passes its image and its own bool through.
    virtual void ExecuteImage(const CTextImage* img, bool draw) = 0;                    // +0x1C
    virtual void SetClipRect(const RECT& clipRect) = 0;                            // +0x20
    virtual void GetClipRect(RECT& outRect) = 0;                                   // +0x24
    virtual CTextImage* CreateImage(const char* const filename) = 0;                     // +0x28
    virtual void DestroyImage(CTextImage* img) = 0;                                      // +0x2C

private:
    // State save/restore. Private in retail; besides the class only LayoutRichText calls them,
    // so it is a friend.
    friend COMMON_API bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl,
                                                  int maxWidth, RenderDisplayList& outRdl,
                                                  int originH, int originV, bool singleLine,
                                                  int* outHeight, bool wordWrap);
    void GetState(State& outState);  // retail: get_state
    void SetState(const State& inState);  // retail: set_state

public:
    // Retail holds two VC6 std::lists (allocator byte, head, size): the STATE stack at +0x04
    // (head +0x08 with 0x28-byte nodes = links + a 0x20-byte State, size +0x0C) and the
    // ATTRIBUTE stack at +0x10 (head +0x14 with 0x10-byte nodes, size +0x18). Both are stacks
    // at the FRONT: push_state / push_default_attributes insert before head->_Next and
    // pop_state / pop_default_attributes / get_default_attributes use the front node.
    // LayoutRichText and RenderDisplayList::get_dimensions push onto m_StateStack directly
    // (FUN_0632c0d0 = push_front). In the Debug CRT a std::list is 12 bytes, which keeps every
    // later field at its retail offset.
    std::list<State> m_StateStack;                // +0x04
    std::list<TextRenderAttributes> m_AttrStack;  // +0x10
    TextRenderAttributes m_CurrentAttrs; // +0x1C  current attributes
    unsigned long m_Unused20;     // +0x20  never written or read by any TRC function in retail
    TextRenderAttributes m_DefaultAttrs; // +0x24  default attributes
    unsigned long m_Unused28;     // +0x28  never written or read in retail
    int m_PosV;                   // +0x2C  get_pos_v (0xc7580) / set_pos_v (0xc7590)
    int m_PosH;                   // +0x30  get_pos_h (0xc75a0) / set_pos_h (0xc75b0)
    int m_OriginV;                 // +0x34  get_origin_v (0xc75c0) / set_origin_v (0xc75d0)
    int m_OriginH;                 // +0x38  get_origin_h (0xc75e0) / set_origin_h (0xc75f0)
};

// ============================================================================
// RichText global entry points — Common.dll 0xc6340 / 0xc6410 / 0xc6570 / 0xc65c0.
// E:\FL\Scratch\Source\Common\RichDisplayList.cpp.
// ============================================================================

// 0xc6340. Frees every cached font, sets both screen scale factors from the screen HEIGHT
// (ScaleX = H/768, ScaleY = H/600 — the two reference heights, 1024x768 and 800x600), derives
// the drop-shadow offset as ftol(2 * ScaleX), and records whether the OS major version is
// above 4. Always returns true. The exe passes DAT_00610854, its surface height (005b1f64).
COMMON_API bool __cdecl InitializeRichText(int screenHeight);

// 0xc6410. Rebuilds all 32 styles x 8 bold/italic/underline combinations of cached GDI fonts.
COMMON_API void __cdecl ReinitializeRichTextFonts();

// 0xc6570. Registers one of the 32 standard styles. The face name is copied into the
// registry's own 0x80-byte buffer.
COMMON_API void __cdecl SetStandardFont(int styleIndex, CTextRenderContext::FontDesc const& desc);

// 0xc65c0. Frees every cached font and clears the initialised flag.
COMMON_API void __cdecl ShutdownRichText();

static_assert(sizeof(CTextRenderContext) == 0x3C, "CTextRenderContext must be 0x3C");

// ============================================================================
// DeviceTRC — concrete TextRenderContext using Win32 GDI. Size 0x50.
// Inherits TextRenderContext, adds HDC and font state at +0x3C..+0x4C.
// ============================================================================
class COMMON_API CDeviceTRC : public CTextRenderContext  // retail: DeviceTRC
{
public:
    CDeviceTRC();
    CDeviceTRC(HDC inDC);
    CDeviceTRC(const CDeviceTRC& other);
    virtual ~CDeviceTRC();

    CDeviceTRC& operator=(const CDeviceTRC& other);

    // One cached GDI font: an entry of mFont. 0x7C bytes; mFont is 32 styles x 8
    // bold/italic/underline combinations, row-major, so a font index is (Style << 3) | Combo.
    // The HFONT sits at +0x40 (DAT_064019a8 = mFont + 0x40), the LOGFONTA it was created from
    // at +0x00 and its TEXTMETRICA at +0x44. Nothing of WinFont is exported.
    class WinFont
    {
    public:
        // LAB_063277b0: zeroes m_LogFont and m_FontHandle, leaves m_UnscaledSize and Metrics. The dtor
        // FUN_063277d0 deletes m_FontHandle if set. They are mFont's element ctor/dtor.
        WinFont();
        ~WinFont();

        // FUN_063277f0 (thiscall on the WinFont) -- FontDesc to LOGFONTA. lfHeight is the UNSCALED
        // size (+0x3C); the caller rescales it. No null guard on Desc.Name. Defined in
        // TextRenderContext.cpp.
        void BuildRichTextLogFont(CTextRenderContext::FontDesc const& desc);

        LOGFONTA m_LogFont;           // +0x00
        int m_UnscaledSize;           // +0x3C  FUN_063277f0 stashes the unscaled size here; FILD (signed)
        HFONT m_FontHandle;           // +0x40
        TEXTMETRICA m_Metrics;        // +0x44
    };

    // Static methods
    // .text:06327d50: rebuilds the eight fonts of one style from Desc, scaled by Scale.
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
    // The pointer parameter itself is const in retail (QBD).
    virtual CTextImage* CreateImage(const char* const filename) override;  // retail: create_image
    virtual void DestroyImage(CTextImage* img) override;  // retail: destroy_image

    void BindToDc(HDC inDC);  // retail: bind_to_dc

private:
    // The RichText entry points write the shadow offsets and free / rebuild mFont.
    friend COMMON_API bool __cdecl InitializeRichText(int screenHeight);
    friend COMMON_API void __cdecl ReinitializeRichTextFonts();
    friend COMMON_API void __cdecl ShutdownRichText();

    // The concrete image create_image returns (RTTI .?AVBMPImage@DeviceTRC@@, vftable
    // .rdata:063a4608); nothing of it is exported, so it is defined in TextRenderContext.cpp.
    class CBMPImage;

    // Private static data, exported: mDropShadowX (.data:063ed670), mDropShadowY
    // (.data:063ed674), mFont (.data:06401968).
    static int s_DropShadowX;  // retail: mDropShadowX
    static int s_DropShadowY;  // retail: mDropShadowY
    static WinFont s_Font[256];  // retail: mFont

    HDC m_MHdc;                   // +0x3C
    // +0x40..+0x4C: the cached clip rectangle in context coordinates. set_clip_rect stores
    // its argument here; get_clip_rect refreshes it from the DC's clip region (zeroed when
    // the DC has none) and returns it. DeviceTRC() zeroes it, DeviceTRC(HDC) leaves it.
    RECT m_ClipRect;
};
static_assert(sizeof(CDeviceTRC) == 0x50, "CDeviceTRC must be 0x50");
