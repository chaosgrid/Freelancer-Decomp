// FontString, the text holder of the font code, embedded in every CWinControl, and the
// wide-string buffer the caption builders share.
//
// FontString lays its text out into child elements derived from the abstract
// CFontStringElement: CFontStringChild for a line of text, CNumberStringChild for a formatted
// number. The measure provider is the IFont* in FontIface (CFontImp). This is not the
// RichTextPane RDL path.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include "IFont.h"
#include "FontAtlas.h"

#include <stddef.h>

// The two-word heap wide string the caption builders fill: text and capacity in wide chars
// (terminator included), the head FontString and the HUD_Status caption share, and the
// low-machine warning text of InitializeEngine. The owner frees Text; the builders only grow it
// (Reserve or the same code inline: realloc when there is a buffer, else malloc with a zero
// first char, then Capacity = need).
struct HUDWideText
{
    wchar_t* Text;
    unsigned Capacity;

    // Grow to need wide chars when Capacity is smaller: realloc
    // an existing buffer (Capacity = need), else malloc need * 2 bytes, Text[0] = 0, Capacity = need.
    void Reserve(unsigned need);

    // A non-null, non-empty Text gets Text[0] = 0.
    void Clear();

    // A non-null Text is freed and both words zeroed.
    void Free();

    // A null source clears a non-empty Text; otherwise len
    // (0xffffffff: wcslen) characters copied after growing the buffer to len + 1, and [len] = 0.
    void Assign(wchar_t const* source, unsigned len);
};

// The abstract element both concrete strings derive from. It has no data and no virtual
// destructor: the last Release deletes the object through its own class. Every reader of a
// child slot calls these ten functions virtually; the slot's kind byte is read only by
// FontString::EnsureChild's reuse test.
class CFontStringElement  // retail: Font::String
{
public:
    virtual int AddRef() = 0;
    virtual int Release() = 0;
    // The font.
    virtual void BindFont(IFont* font) = 0;
    virtual IFont* GetFont() const = 0;
    virtual wchar_t const* GetText() const = 0;
    virtual void SetText(wchar_t const* text) = 0;
    // Returns outWH.
    virtual int* GetSize(int* outWH) = 0;
    // The shadow colour, then SetShadow(1).
    virtual void SetColor(unsigned const* argb) = 0;
    // The shadow flag.
    virtual void SetShadow(unsigned char value) = 0;
    // drawCtx / drawArg are the left / right trim of the string box.
    virtual void Paint(void* origin, float drawCtx, float drawArg) = 0;

protected:
    CFontStringElement() = default;
    ~CFontStringElement() = default;
};

struct FontStringChildSlot
{
    CFontStringElement* Child;
    // 0 = CFontStringChild, nonzero = CNumberStringChild. Written only when a slot is appended
    // (FontString::EnsureChild, ChildSlotCopyConstruct) and read only by EnsureChild's reuse
    // test; an in-range replacement leaves it as it was.
    unsigned char Kind;
};

// One line of text, drawn from its own grid of atlas pages.
class CFontStringChild final : public CFontStringElement  // retail: FontString
{
public:
    CFontStringChild();
    // Reached only from Release.
    ~CFontStringChild();

    int AddRef() override;
    int Release() override;
    // Binds the IFont* into m_Font.
    void BindFont(IFont* font) override;
    IFont* GetFont() const override;
    // The NumberString face build reads the glyph string through it (NumberFaceBuildTable).
    wchar_t const* GetText() const override;
    void SetText(wchar_t const* text) override;
    // outWH[0] = width, outWH[1] = height (IFont::MeasureString); returns outWH.
    int* GetSize(int* outWH) override;
    // m_Color = *argb, then SetShadow(1).
    void SetColor(unsigned const* argb) override;
    void SetShadow(unsigned char value) override;
    // The atlas pages as screen quads. The second and third arguments are the left / right
    // trim of the string box.
    void Paint(void* origin, float drawCtx, float drawArg) override;

    // The text buffer as stored (the non-virtual read of m_Text).
    wchar_t* GetTextBuffer() const { return m_Text; }
    unsigned GetCapacity() const { return m_Capacity; }
    // AssignWideCount on the text and capacity. Defined in FontString.cpp.
    void AssignText(wchar_t const* source, unsigned len);

private:
    // Defined in FontString.cpp.
    void FreeGlyphList();

    wchar_t* m_Text;
    unsigned m_Capacity;
    IFont* m_Font;
    int m_RefCount;
    FontAtlasPage* m_GlyphHead; // atlas page grid (Rasterize)
    int m_CachedW;
    int m_CachedH;
    int m_LayoutGen;     // vs g_FontLayoutGeneration
    unsigned m_Color;    // shadow colour, 0xff080808
    unsigned char m_Shadow; // draw the shadow quad

public:
    unsigned char Rasterize(unsigned char skipSizeCheck);

    // Defined in FontString.cpp.
    FontAtlasPage* EnsurePages(unsigned char skipSizeCheck);
};

// A formatted number. The original derives it from an interface Font::NumberString
// (FormatFloat, FormatInt and Printf below), itself a CFontStringElement; here that interface
// is folded into this class, whose only user is FontString::SetNumberText. The text is a
// vector<char> of glyph indices (0..16 into "-.0123456789MK%/" plus NUL), drawn one quad per
// glyph out of a per-font face atlas (NumberFace).
struct NumberFace;

class CNumberStringChild final : public CFontStringElement  // retail: FontNumberString
{
public:
    CNumberStringChild();
    // Reached only from Release.
    ~CNumberStringChild();

    int AddRef() override;
    // --m_RefCount; below 1 the object is deleted.
    int Release() override;
    // The face key; a change drops the face.
    void BindFont(IFont* font) override;
    IFont* GetFont() const override;
    // The shared empty wide string.
    wchar_t const* GetText() const override;
    // The text slot does nothing on a NumberString.
    void SetText(wchar_t const* text) override;
    // {m_Width (sum of glyph advances), m_Height (face glyph height)}.
    int* GetSize(int* outWH) override;
    // m_Color = *argb, then SetShadow(1).
    void SetColor(unsigned const* argb) override;
    // The constructor calls it with 1.
    void SetShadow(unsigned char value) override;
    // Per-glyph quads into the screen-quad batcher.
    void Paint(void* origin, float drawCtx, float drawArg) override;
    // _snprintf("%%.%df%c") then Printf with (double)value.
    virtual void FormatFloat(float value, int decimals, char suffix);
    // Printf with "%d%c".
    virtual void FormatInt(int value, char suffix);
    // _vsnprintf into 0x20 bytes, then the glyph vector rebuilt through the byte -> glyph map;
    // m_LayoutGen = 0.
    virtual void Printf(char const* format, ...);

private:
    // Defined in FontString.cpp.
    void AppendGlyph(unsigned char glyph);

    // The original's glyph vector also holds an allocator byte that nothing reads; it is left
    // out.
    unsigned char* m_GlyphFirst;  // vector<char> begin
    unsigned char* m_GlyphLast;   // end
    unsigned char* m_GlyphEnd;    // capacity end
    IFont* m_Font;                // the face key
    int m_RefCount;
    unsigned m_Color;             // shadow colour, 0xff080808
    unsigned char m_Shadow;      // draw the shadow quad
    int m_LayoutGen;              // vs g_FontLayoutGeneration (GetSize cache)
    int m_Width;                  // sum of advances
    int m_Height;                 // face glyph height
    NumberFace* m_FaceCache;     // from NumberFaceGetOrCreate
};

// One glyph's texture rect in the face atlas (NumberFaceBuildTable).
struct NumberGlyphUV
{
    float u0; // previous glyph's U1 (0 for the first)
    float v0; // always 0
    float u1; // running advance sum / page width
    float v1; // page used height / page height
};

// A refcounted face keyed by the NumberString's font (NumberFaceGetOrCreate).
struct NumberFace
{
    CFontStringChild* Glyph;   // CFontStringChild holding "-.0123456789MK%/" (NumberFaceCreateGlyph)
    int LayoutGen;            // zeroed by NumberFaceGetOrCreate (new face) and NumberFaceResetAll
    int Advance[17];          // IFont::GetCharWidths widths, one per glyph index
    NumberGlyphUV UV[17];
    IFont* FontKey;
    int RefCount;

    // Defined in FontString.cpp.
    void Rebuild();
};

NumberFace* NumberFaceGetOrCreate(IFont* fontKey);
void NumberFaceRelease(NumberFace* face);
// For every face in the face map: the glyph string released and LayoutGen zeroed. Faces and
// nodes stay.
void NumberFaceResetAll();

struct FontString;

// FontString owns its text buffer and its child slots, so it is a RAII holder: Construct and
// Destroy run on both the normal and the unwind path of every frame and object that holds one.
// It has no copy: every copy site is a hand-written member walk (CopyFrom).
struct FontString
{
    FontString() { Construct(); }
    ~FontString() { Destroy(); }
    FontString(FontString const&) = delete;
    FontString& operator=(FontString const&) = delete;

private:
    wchar_t* m_Text;
    unsigned m_Capacity;
    int m_MaxLines;                // sentinel 0x7fff
    // The original's child vector also holds an allocator byte that nothing reads; it is left
    // out.
    FontStringChildSlot* m_ChildBegin;
    FontStringChildSlot* m_ChildEnd;
    FontStringChildSlot* m_ChildCap;
public:
    IFont* FontIface;
private:
    int m_ExtentW;
    int m_ExtentH;
    int m_LayoutGen;
    int m_ScaleKey;
    unsigned char m_MultiLine;

    // The draw origin lays the children out and draws them (wrap key, layout rebuild, child walk).
    friend struct FontStringDrawOrigin;

    // vector<child slot>::insert(where, count, value). Both callers pass where = end, so only
    // the append paths are kept. The grown capacity is size + max(count, size), clamped at 0
    // when negative.
    void InsertChildrenAtEnd(unsigned count, FontStringChildSlot const& value);

public:
    wchar_t* GetText() const { return m_Text; }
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

    // The FontString copy CUIFastTable inlines, into a string that holds nothing: the text and
    // child buffers are set without freeing what was there. Defined in UIFastTable.cpp.
    void CopyFrom(FontString const* other);

    void Construct();

    // FontString's destructor: ClearContents, the child vector's destructor, the text buffer
    // freed. It leaves the string empty, so running it again is a no-op.
    void Destroy();
    void ClearContents();

    // The child vector's destructor: children released, buffer freed, zeroed.
    void ChildVectorDestroy();
    void SetText(wchar_t const* text);
    void SetScale(float worldSize, float viewDepth);
    void SetFont(IFont* font);
    int* GetExtent(int* outWH);

    // The child (line) count after a stale layout is rebuilt; 0 without children.
    // Caller: NN_News RefreshRows, which moves a one-line headline down.
    int ChildCount();

    // Find-or-create child at index (kind 0 = CFontStringChild).
    CFontStringElement* EnsureChild(unsigned index, unsigned char kind);

    void Rebuild();

    // When the wide text is non-empty it is freed and every child released (the ClearContents
    // body, gated); then the NumberString child at 0 (EnsureChild(0, 1)) gets format through
    // Printf (so it is a printf format), and m_ExtentW / m_ExtentH are rebuilt as max width /
    // summed height over the children's GetSize. Sole caller: CNNTextControl::SetNumberText.
    void SetNumberText(char const* format);
};

// Release on every non-null child in [first, last); the slots stay as they are.
void FontStringChildSlotsDestroy(FontStringChildSlot* first, FontStringChildSlot* last);

// The box a FontString is drawn into: position, size and alignment. DrawChildren belongs to the
// origin, not to FontString.
struct FontStringDrawOrigin
{
    float x;
    float y;
    float Scale; // box width: truncated into m_ScaleKey; DrawChildAligned aligns x in it
    float Height; // box height; DrawChildAligned aligns y in it
    unsigned HorizontalAlign; // FontAlign
    unsigned VerticalAlign; // FontAlign

    void DrawChildren(FontString* self, float drawCtx, float drawArg);

    // Defined in FontString.cpp.
    void DrawChildAligned(CFontStringElement* child, float drawCtx, float drawArg) const;
};

extern int g_FontLayoutGeneration;
