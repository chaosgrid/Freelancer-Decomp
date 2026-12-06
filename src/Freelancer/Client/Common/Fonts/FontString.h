// FontString, the 0x34-byte text holder of the font code, embedded at WinControl+0x7c, and the
// wide-string buffer the caption builders share.
//
// It has no vtable and so no RTTI; comments call it "Font::String", but retail's
// `.?AUString@Font@@` is the abstract element its children derive from (CFontStringElement
// below). The children are `.?AUFontString@@` (0x2c) and `.?AUFontNumberString@@` (0x34). The
// measure provider is the IFont* at +0x1c (FontImp). This is not the RichTextPane RDL path.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include "IFont.h"
#include "FontAtlas.h"

#include <stddef.h>

// The two-word heap wide string the caption builders fill: text and capacity in wide chars
// (terminator included), the head retail's Font::String and the HUD_Status caption (+0x5d0)
// share, and the low-machine warning text of InitializeEngine (FUN_005b0220). The owner frees
// Text; the builders only grow it (FUN_004142a0 or the same code inline: realloc when there is
// a buffer, else malloc with a zero first char, then Capacity = need).
struct HUDWideText
{
    wchar_t* m_Text;          // +0x00
    unsigned m_Capacity;      // +0x04

    // FUN_004142a0 (thiscall, RET 4) -- grow to Need wide chars when Capacity is smaller: realloc
    // an existing buffer (Capacity = Need), else malloc Need * 2 bytes, Text[0] = 0, Capacity = Need.
    void Reserve(unsigned need);

    // FUN_00414280 (thiscall) -- a non-null, non-empty Text gets Text[0] = 0.
    void Clear();

    // FUN_00444e20 (thiscall) -- a non-null Text is freed and both words zeroed.
    void Free();

    // FUN_00413df0 (thiscall, RET 8) -- a null Source clears a non-empty Text; otherwise Len
    // (0xffffffff: wcslen) characters copied after growing the buffer to Len + 1, and [Len] = 0.
    void Assign(wchar_t const* source, unsigned len);
};

// Retail `.?AUString@Font@@` -- the abstract element both concrete strings derive from (RTTI:
// m_FontString's hierarchy DAT_005e7e94 = {m_FontString, Font::String}; FontNumberString's
// DAT_005e7ef8 = {FontNumberString, Font::NumberString, Font::String}). It has no data and no
// destructor slot: the last Release deletes the object non-virtually (FUN_00414870 ->
// FUN_00414c50, FUN_00414f80 -> FUN_004154f0). Every retail reader of a child slot calls these
// ten slots virtually; the slot's kind byte is read only by FUN_00414640's reuse test.
class CFontStringElement
{
public:
    // +0x00 AddRef (LAB_00414860 / LAB_00414f70)
    virtual int AddRef() = 0;
    // +0x04 Release (FUN_00414870 / FUN_00414f80)
    virtual int Release() = 0;
    // +0x08 the font (LAB_004148b0 / FUN_00414fb0)
    virtual void BindFont(IFont* font) = 0;
    // +0x0c (LAB_004148a0 / LAB_00415070)
    virtual IFont* GetFont() const = 0;
    // +0x10 (LAB_004313f0 / LAB_00415080)
    virtual wchar_t const* GetText() const = 0;
    // +0x14 (LAB_00414920 / LAB_0053e4a0)
    virtual void SetText(wchar_t const* text) = 0;
    // +0x18 RET 4, returns OutWH (LAB_00414a40 / LAB_00415090)
    virtual int* GetSize(int* outWH) = 0;
    // +0x1c the shadow colour, then slot 8 with 1 (LAB_00414830 / LAB_004154c0)
    virtual void SetColor(unsigned const* argb) = 0;
    // +0x20 the shadow flag (FUN_00414850 / FUN_004154e0)
    virtual void SetShadow(unsigned char value) = 0;
    // +0x24 RET 0xc (LAB_00412e50 / LAB_004137a0); DrawCtx / DrawArg are the left / right trim
    // of the string box.
    virtual void Paint(void* origin, float drawCtx, float drawArg) = 0;

protected:
    CFontStringElement() = default;
    ~CFontStringElement() = default;
};

// Retail size 0x8.
struct FontStringChildSlot
{
    CFontStringElement* child; // +0x00
    // +0x04 0 = m_FontString (0x2c), nonzero = NumberString (0x34). Written only when a slot is
    // appended (FUN_00414640, the copy FUN_00418f10) and read only by FUN_00414640's reuse
    // test; an in-range replacement leaves it as it was.
    unsigned char kind;
};

// Retail `.?AUFontString@@` — size 0x2c, vtable PTR_LAB_005c8cb8.
class CFontStringChild final : public CFontStringElement
{
public:
    CFontStringChild();
    // FUN_00414c50 -- reached only from Release.
    ~CFontStringChild();

    // +0x00 LAB_00414860 AddRef
    int AddRef() override;
    // +0x04 FUN_00414870 Release
    int Release() override;
    // +0x08 LAB_004148b0 — bind IFont* into +0x0c
    void BindFont(IFont* font) override;
    // +0x0c LAB_004148a0
    IFont* GetFont() const override;
    // +0x10 LAB_004313f0. The NumberString face build reads the glyph string through it
    // (FUN_00414070, LAB_00415090).
    wchar_t const* GetText() const override;
    // +0x14 LAB_00414920 SetText
    void SetText(wchar_t const* text) override;
    // +0x18 LAB_00414a40 GetSize → Out[0]=W Out[1]=H (IFont::MeasureString); returns OutWH.
    int* GetSize(int* outWH) override;
    // +0x1c LAB_00414830 — Color_ (+0x24) = *Argb, then a tail jump into slot 8 with 1.
    void SetColor(unsigned const* argb) override;
    // +0x20 FUN_00414850 — m_Shadow (+0x28) = Value.
    void SetShadow(unsigned char value) override;
    // +0x24 LAB_00412e50 (RET 0xc) — the atlas pages as screen quads. The second and third
    // arguments are the left / right trim of the string box.
    void Paint(void* origin, float drawCtx, float drawArg) override;

    // The text buffer as stored (the non-virtual read of m_Text).
    wchar_t* GetTextBuffer() const { return m_Text; }
    unsigned GetCapacity() const { return m_Capacity; }
    // FUN_00413df0 on the text and capacity. Defined in FontString.cpp.
    void AssignText(wchar_t const* source, unsigned len);

private:
    // Defined in FontString.cpp.
    void FreeGlyphList();

    wchar_t* m_Text;     // +0x04
    unsigned m_Capacity; // +0x08
    IFont* m_Font;       // +0x0c
    int m_RefCount;      // +0x10
    FontAtlasPage* m_GlyphHead; // +0x14 atlas page grid (FUN_004127d0)
    int m_CachedW;       // +0x18
    int m_CachedH;       // +0x1c
    int m_LayoutGen;     // +0x20  vs g_FontLayoutGeneration
    unsigned m_Color;    // +0x24  shadow colour, 0xff080808
    unsigned char m_Shadow; // +0x28 draw the shadow quad

public:
    unsigned char Rasterize(unsigned char skipSizeCheck);

    // Defined in FontString.cpp.
    FontAtlasPage* EnsurePages(unsigned char skipSizeCheck);
};

// Retail `.?AUFontNumberString@@` — size 0x34, ctor FUN_00414d10, one vtable of 13 slots at
// PTR_LAB_005c8ce8 (0x005c8d08 is slot 8 of it, not a second vtable). Retail derives it from the
// interface `.?AUNumberString@Font@@` (slots 10..12 below), itself a Font::String; the port folds
// that interface into this class, whose only user is FontString::SetNumberText. The text is a VC6
// vector<char> of glyph indices (0..16 into "-.0123456789MK%/" plus NUL), drawn one quad per
// glyph out of a per-font face atlas (NumberFace).
struct NumberFace;

class CNumberStringChild final : public CFontStringElement
{
public:
    CNumberStringChild();
    // FUN_004154f0 -- reached only from Release.
    ~CNumberStringChild();

    // +0x00 LAB_00414f70 — ++m_RefCount.
    int AddRef() override;
    // +0x04 FUN_00414f80 — --m_RefCount; at < 1 FUN_004154f0 + operator delete.
    int Release() override;
    // +0x08 FUN_00414fb0 — the face key; a change drops the face.
    void BindFont(IFont* font) override;
    // +0x0c LAB_00415070 — return Font_ (+0x14).
    IFont* GetFont() const override;
    // +0x10 LAB_00415080 — return DAT_005c8ce0 (the shared empty wide string).
    wchar_t const* GetText() const override;
    // +0x14 LAB_0053e4a0 — RET 4, the text slot does nothing on a NumberString.
    void SetText(wchar_t const* text) override;
    // +0x18 LAB_00415090 — {Width_ (sum of glyph advances), Height_ (face glyph height)}.
    int* GetSize(int* outWH) override;
    // +0x1c LAB_004154c0 — Color_ = *Argb, then a tail jump into slot 8 with 1.
    void SetColor(unsigned const* argb) override;
    // +0x20 FUN_004154e0 — m_Shadow = Value (the ctor calls it with 1).
    void SetShadow(unsigned char value) override;
    // +0x24 LAB_004137a0 (RET 0xc) — per-glyph quads into the screen-quad batcher.
    void Paint(void* origin, float drawCtx, float drawArg) override;
    // +0x28 LAB_00414f00 (RET 0xc) — _snprintf("%%.%df%c") then slot 12 with (double)Value.
    virtual void FormatFloat(float value, int decimals, char suffix);
    // +0x2c LAB_00414f50 (RET 8) — slot 12 with "%d%c" (DAT_005c8d28).
    virtual void FormatInt(int value, char suffix);
    // +0x30 LAB_00414db0 (cdecl) — _vsnprintf into 0x20 bytes, then the glyph vector rebuilt
    // through the DAT_00616538 map; m_LayoutGen = 0.
    virtual void Printf(char const* format, ...);

private:
    // Defined in FontString.cpp.
    void AppendGlyph(unsigned char glyph);

    unsigned char m_Alloc04;    // +0x04 the vector's allocator byte (ctor copies a stack byte)
    unsigned char* m_GlyphFirst;  // +0x08 vector<char> begin
    unsigned char* m_GlyphLast;   // +0x0c end
    unsigned char* m_GlyphEnd;    // +0x10 capacity end
    IFont* m_Font;                // +0x14 the face key
    int m_RefCount;               // +0x18
    unsigned m_Color;             // +0x1c shadow colour, ctor 0xff080808
    unsigned char m_Shadow;      // +0x20 draw the shadow quad (FUN_004154e0)
    int m_LayoutGen;              // +0x24 vs g_FontLayoutGeneration (GetSize cache)
    int m_Width;                  // +0x28 sum of advances
    int m_Height;                 // +0x2c face glyph height
    NumberFace* m_FaceCache;     // +0x30 FUN_00413710 face*
};

// One glyph's texture rect in the face atlas (FUN_00414070).
// Retail size 0x10.
struct NumberGlyphUV
{
    float u0; // +0x00 previous glyph's U1 (0 for the first)
    float v0; // +0x04 always 0
    float u1; // +0x08 running advance sum / page width
    float v1; // +0x0c page used height / page height
};

// FUN_00413710 — refcounted 0x164 face keyed by the NumberString's font (+0x14).
// Retail size 0x164.
struct NumberFace
{
    CFontStringChild* m_Glyph;   // +0x00 m_FontString holding "-.0123456789MK%/" (FUN_00417620)
    int m_LayoutGen;            // +0x04 zeroed by FUN_00413710 (new face) and FUN_00415050 (clear)
    int m_Advance[17];          // +0x08 IFont slot 10 widths, one per glyph index
    NumberGlyphUV m_UV[17];    // +0x4c
    IFont* m_FontKey;           // +0x15c
    int m_RefCount;             // +0x160

    // Defined in FontString.cpp.
    void Rebuild();
};

NumberFace* NumberFaceGetOrCreate(IFont* fontKey);
void NumberFaceRelease(NumberFace* face);
// The walk over DAT_00616524 inlined in FUN_004180c0: for every face, FUN_00415050 (release
// +0, zero +4). Faces and nodes stay.
void NumberFaceResetAll();

struct FontString;

// Font::String owns its text buffer and its child slots, so it is a RAII holder: retail
// constructs it with FUN_004144b0 and tears it down with FUN_00444e50 on both the normal and the
// unwind path of every frame and object that holds one (e.g. the hover records' Unwind@ funclets
// around FUN_005a0530 / FUN_0055bde0, TextWin's member dtor). The retail class has no copy:
// every copy site is a hand-written member walk (UIFastTable FUN_00590b40).
// Retail size 0x34.
struct FontString
{
    // FUN_004144b0
    FontString() { Construct(); }
    // FUN_00444e50
    ~FontString() { Destroy(); }
    FontString(FontString const&) = delete;
    FontString& operator=(FontString const&) = delete;

private:
    wchar_t* m_Text;              // +0x00
    unsigned m_Capacity;          // +0x04
    int m_MaxLines;                // +0x08  sentinel 0x7fff
    unsigned char m_ChildAlloc;   // +0x0c the child vector's allocator byte (ctor: this >> 24)
    FontStringChildSlot* m_ChildBegin; // +0x10
    FontStringChildSlot* m_ChildEnd;   // +0x14
    FontStringChildSlot* m_ChildCap;   // +0x18
    IFont* m_FontIface;           // +0x1c
    int m_ExtentW;                // +0x20
    int m_ExtentH;                // +0x24
    int m_LayoutGen;              // +0x28
    int m_ScaleKey;               // +0x2c
    unsigned char m_MultiLine;   // +0x30

    // The draw origin lays the children out and draws them (wrap key, layout rebuild, child walk).
    friend struct FontStringDrawOrigin;

    // FUN_00418610 (thiscall on the child vector at Font::String +0xc, RET 0xc: Where, Count,
    // Value) -- VC6 vector<child slot>::insert(Where, Count, Value). Both callers pass Where =
    // last, so only the append paths are kept. The grown capacity is size + max(Count, size),
    // clamped at 0 when negative.
    void InsertChildrenAtEnd(unsigned count, FontStringChildSlot const& value);

public:
    wchar_t* GetText() const { return m_Text; }
    IFont* GetFontIface() const { return m_FontIface; }
    void SetFontIface(IFont* fontIface) { m_FontIface = fontIface; }
    void SetMaxLines(int maxLines) { m_MaxLines = maxLines; }
    // The child slots exist and are not empty (no layout rebuild).
    bool HasChildSlots() const { return m_ChildBegin != nullptr && (m_ChildEnd - m_ChildBegin) != 0; }
    // The layout is rebuilt before the next measure or draw.
    void InvalidateLayout() { m_LayoutGen = 0; }

    // Multi-line layout on; a change drops the layout.
    void EnableMultiLine()
    {
        if (m_MultiLine != 1)
        {
            m_MultiLine = 1;
            m_LayoutGen = 0;
        }
    }

    // The child slot buffer freed and the three pointers zeroed; the children are not released.
    void FreeChildBuffer()
    {
        operator delete[](m_ChildBegin);
        m_ChildBegin = nullptr;
        m_ChildEnd = nullptr;
        m_ChildCap = nullptr;
    }

    // The Font::String copy FUN_00590b40 inlines, into a string that holds nothing: the text and
    // child buffers are set without freeing what was there. Defined in UIFastTable.cpp.
    void CopyFrom(FontString const* other);

    void Construct();

    // FUN_00444e50 -- Font::String's destructor (~FontString): FUN_004144f0, the child vector's
    // destructor, the text buffer freed. It leaves the string empty, so running it again is a no-op.
    void Destroy();
    void ClearContents();

    // FUN_00445d70 -- the child vector's destructor: children released, buffer freed, zeroed.
    void ChildVectorDestroy();
    void SetText(wchar_t const* text);
    void SetScale(float worldSize, float viewDepth);
    // FUN_004ea670
    void SetFont(IFont* font);
    // FUN_00414570
    int* GetExtent(int* outWH);

    // FUN_004145a0 -- the child (line) count after a stale layout is rebuilt; 0 without children.
    // Caller: NN_News RefreshRows, which moves a one-line headline down.
    int ChildCount();

    // FUN_00414640 — find-or-create child at Index (Kind 0 = m_FontString).
    CFontStringElement* EnsureChild(unsigned index, unsigned char kind);

    // FUN_004155c0 (thiscall; the retail function starts with a stack probe).
    void Rebuild();

    // FUN_004159a0 (thiscall, RET 8; the first argument is always 0 and never read) — when
    // the wide text is non-empty it is freed and every child released (the FUN_004144f0 body,
    // gated); then the NumberString child at 0 (FUN_00414640(0, 1)) gets Format through slot
    // 12 (so it is a printf format), and m_ExtentW / m_ExtentH are rebuilt as max width /
    // summed height over the children's slot 6. Sole caller: TextControl FUN_0058a580.
    void SetNumberText(char const* format);
};

// FUN_00445dc0 -- Release on every non-null child in [First, Last); the slots stay as they are.
void FontStringChildSlotsDestroy(FontStringChildSlot* first, FontStringChildSlot* last);

// FUN_004143c0 thiscall: ECX = draw origin (not Font::String).
struct FontStringDrawOrigin
{
    float m_X;     // +0x00
    float m_Y;     // +0x04
    float m_Scale; // +0x08 box width: ftol -> m_ScaleKey; FUN_004142f0 aligns X in it
    float m_Height; // +0x0c box height; FUN_004142f0 aligns Y in it
    unsigned m_HAlign; // +0x10 FontAlign (FUN_004142f0)
    unsigned m_VAlign; // +0x14 FontAlign

    void DrawChildren(FontString* self, float drawCtx, float drawArg);

    // Defined in FontString.cpp.
    void DrawChildAligned(CFontStringElement* child, float drawCtx, float drawArg) const;
};

extern int g_FontLayoutGeneration;
