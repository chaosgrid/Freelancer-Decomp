// The font string: measuring, laying out, caching and drawing one text string through the font
// atlas, plus the numeric-string variant and the layout generation counter.
//
// The classes are declared in font_string.h.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "Common/Fonts/font_string.h"
#include "bit_cast.h"
#include "msvcrt_numeric_format.h"

#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_imp.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Common/Graphics/screen_quad_state.h"
#include "Interface/win3d_engine_submit.h" // GetWin3DSceneCamera (DAT_0067dbf8)
#include "text_or_empty.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <map>
#include <new>
#include <vector>
#include <windows.h>

// ---------------------------------------------------------------------------
// Retail mirrors (Font.cpp BSS)
// ---------------------------------------------------------------------------

// DAT_006105b0 -- .data initial value 1 (every cached layout starts at 0, so the first use always
// rebuilds). Its only writer is the rendermgr bump at FUN_004180c0 (INC, wrapping 0 back to 1).
int g_FontLayoutGeneration = 1;

// DAT_0061669a — NumberString paint kill switch (XC 0).
unsigned char g_NumberStringPaintDisable = 0;

namespace
{

// Defined further down in this file's second anonymous block; CFontStringChild::Paint uses both.
unsigned NumberPackColor(unsigned char alpha, unsigned source);

// DAT_00616524 -- VC6 std::map<unsigned, NumberFace*>, key compared unsigned. Built by XC thunk
// LAB_00413610 and torn down by its atexit thunk LAB_00413640, which frees the tree nodes only
// -- a face still referenced at exit is not deleted.
std::map<unsigned, NumberFace*> g_NumberFaceMap;

wchar_t* AllocWideBytes(unsigned byteCount)
{
    return static_cast<wchar_t*>(std::malloc(byteCount));
}

wchar_t* ReallocWide(wchar_t* p, unsigned byteCount)
{
    return static_cast<wchar_t*>(std::realloc(p, byteCount));
}

void FreeWide(wchar_t* p)
{
    std::free(p);
}

// FUN_00418180 (cdecl: font, text, width, lines, &count, max lines) -- greedy word-wrap via
// IFont::GetGlyphAdvance (+0x14). Retail's lines are one array of 8-byte {wchar_t*, capacity}
// elements; the port passes the two halves as parallel arrays. Nothing is null-tested.
int FontStringWordWrap(IFont* font, wchar_t const* text, float maxWidth,
                       wchar_t** linePtrs, unsigned* lineCaps, int* outCount, int maxLines)
{
    // The length is signed.
    int remain = (int)wcslen(text);
    int lineCount = 0;
    if (remain <= 0)
    {
        *outCount = lineCount;
        return lineCount;
    }
    wchar_t const* cursor = text;
    wchar_t lineBuf[0x1000];

    // Every line is measured and consumed even past MaxLines; only the store is skipped.
    do
    {
        wchar_t* out = lineBuf;
        bool lineDone = false;
        bool firstChunk = true;
        float widthLeft = maxWidth;
        do
        {
            // One chunk up to a break. A NUL is uncounted; CR/LF and space/tab are counted and
            // break; any other character is counted while chunk + advance (unrounded x87 sum)
            // is not greater than the width left, else overflow.
            int taken = 0;
            float accum = 0.0f;
            int breakKind = -1; // 0 space/tab, 1 CR/LF, 2 NUL, 3 overflow
            bool hitBreak = false;
            do
            {
                wchar_t const ch = cursor[taken];
                float const adv = font->GetGlyphAdvance(ch);
                if (ch == L'\0')
                {
                    breakKind = 2;
                    break;
                }
                if (ch == L'\r' || ch == L'\n')
                {
                    breakKind = 1;
                    hitBreak = true;
                }
                else if (ch == L' ' || ch == L'\t')
                {
                    breakKind = 0;
                    hitBreak = true;
                }
                else if (!((double)accum + (double)adv <=
                           (double)widthLeft))
                {
                    breakKind = 3;
                    break;
                }
                ++taken;
                accum = (float)((double)adv + (double)accum);
            } while (!hitBreak);

            // An overflow chunk after the first is left for the next line.
            if (firstChunk || breakKind != 3)
            {
                for (int left = taken; left > 0; --left)
                {
                    wchar_t const ch = *cursor;
                    if (ch != L'\r' && ch != L'\n')
                    {
                        *out = ch;
                        ++out;
                    }
                    ++cursor;
                }
                widthLeft = (float)((double)widthLeft -
                                               (double)accum);
                remain = remain - taken;
                *out = L'\0';
            }
            if (breakKind != 0)
            {
                lineDone = true;
            }
            firstChunk = false;
        } while (!lineDone);

        // Signed compare.
        if (lineCount >= maxLines)
            continue;

        unsigned const len = (unsigned)wcslen(lineBuf);
        unsigned const need = len + 1;
        if (need > lineCaps[lineCount])
        {
            if (linePtrs[lineCount] != nullptr)
            {
                linePtrs[lineCount] = ReallocWide(linePtrs[lineCount], need * 2);
            }
            else
            {
                linePtrs[lineCount] = AllocWideBytes(need * 2);
                linePtrs[lineCount][0] = L'\0';
            }
            lineCaps[lineCount] = need;
        }
        wcsncpy(linePtrs[lineCount], lineBuf, len);
        linePtrs[lineCount][len] = L'\0';
        ++lineCount;
    } while (remain > 0);

    *outCount = lineCount;
    return lineCount;
}

// FUN_00418f10 (cdecl: Dest, Source) -- a child slot's copy constructor run in place; the null
// test is the placement new's own.
void ChildSlotCopyConstruct(FontStringChildSlot* dest, FontStringChildSlot const& source)
{
    if (dest == nullptr)
        return;
    dest->child = source.child;
    dest->kind = source.kind;
    if (dest->child != nullptr)
        dest->child->AddRef();
}

// FUN_00418610 (thiscall on the child vector at Font::String +0xc, RET 0xc: Where, Count,
// Value) -- VC6 vector<child slot>::insert(Where, Count, Value). Both callers pass Where =
// last, so only the append paths are kept. The grown capacity is size + max(Count, size),
// clamped at 0 when negative.
void ChildVectorInsertAtEnd(FontString* self, unsigned count, FontStringChildSlot const& value)
{
    FontStringChildSlot* const oldFirst = self->m_ChildBegin;
    FontStringChildSlot* const oldLast = self->m_ChildEnd;
    unsigned const room = (unsigned)(self->m_ChildCap - oldLast);
    if (room < count)
    {
        unsigned const size = (oldFirst != nullptr) ? (unsigned)(oldLast - oldFirst) : 0;
        unsigned grow = count;
        if (oldFirst != nullptr && grow < size)
            grow = size;
        int newCap = (int)(grow + size);
        if (newCap < 0)
            newCap = 0;
        FontStringChildSlot* const newBuf = static_cast<FontStringChildSlot*>(
            operator new[]((unsigned)newCap * sizeof(FontStringChildSlot)));
        FontStringChildSlot* out = newBuf;
        for (FontStringChildSlot* it = oldFirst; it != oldLast; ++it, ++out)
            ChildSlotCopyConstruct(out, *it);
        for (unsigned index = 0; index < count; ++index, ++out)
            ChildSlotCopyConstruct(out, value);
        for (FontStringChildSlot* it = oldFirst; it != oldLast; ++it)
        {
            if (it->child != nullptr)
                it->child->Release();
        }
        operator delete[](oldFirst);
        self->m_ChildCap = newBuf + newCap;
        self->m_ChildEnd = (oldFirst == nullptr) ? newBuf + count : newBuf + size + count;
        self->m_ChildBegin = newBuf;
        return;
    }
    for (unsigned index = 0; index < count; ++index)
        ChildSlotCopyConstruct(oldLast + index, value);
    self->m_ChildEnd = oldLast + count;
}

// The glyph grid back to the DAT_00616640 pool (textures kept).
void FreeGlyphList(CFontStringChild* child)
{
    if (child->m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(child->m_GlyphHead);
    }
}

void ReleaseChildSlot(FontStringChildSlot& slot)
{
    if (slot.child == nullptr)
    {
        return;
    }
    slot.child->Release();
    slot.child = nullptr;
}

// A child slot held by value on the stack: the argument FUN_00418610 copies from. Built as
// {child, kind} with the child AddRef'd when non-null; FUN_00414790 is its destructor (a
// non-null child's Release), which retail reaches through the EH unwind funclets
// Unwind@005b8826 (FUN_00414640) and Unwind@005b8899 (FUN_004155c0) and runs inline on the
// normal path. A local of this type gives both routes.
struct FontStringChildTemp
{
    FontStringChildTemp(CFontStringElement* inChild, unsigned char inKind)
    {
        slot.child = inChild;
        slot.kind = inKind;
        slot.pad[0] = 0;
        slot.pad[1] = 0;
        slot.pad[2] = 0;
        if (slot.child != nullptr)
            slot.child->AddRef();
    }

    ~FontStringChildTemp()
    {
        // FUN_00414790.
        ReleaseChildSlot(slot);
    }

    FontStringChildTemp(FontStringChildTemp const&) = delete;
    FontStringChildTemp& operator=(FontStringChildTemp const&) = delete;

    FontStringChildSlot slot;
};

} // namespace

// ---------------------------------------------------------------------------
// The {Text, Capacity} wide-string head (HUDWideText)
// ---------------------------------------------------------------------------

void HUDWideText::Reserve(unsigned need)
{
    // FUN_004142a0. Allocation results are stored unchecked.
    if (need <= m_Capacity)
        return;
    if (m_Text != nullptr)
    {
        m_Text = static_cast<wchar_t*>(realloc(m_Text, need * 2));
        m_Capacity = need;
        return;
    }
    m_Text = static_cast<wchar_t*>(malloc(need * 2));
    m_Text[0] = 0;
    m_Capacity = need;
}

void HUDWideText::Clear()
{
    // FUN_00414280.
    if (m_Text != nullptr && m_Text[0] != 0)
        m_Text[0] = 0;
}

void HUDWideText::Free()
{
    // FUN_00444e20.
    if (m_Text != nullptr)
    {
        free(m_Text);
        m_Text = nullptr;
        m_Capacity = 0;
    }
}

// ---------------------------------------------------------------------------
// CFontStringChild — `.?AUFontString@@` size 0x2c (PTR_LAB_005c8cb8)
// ---------------------------------------------------------------------------

CFontStringChild::CFontStringChild()
    : m_Text(nullptr)
    , m_Capacity(0)
    , m_Font(nullptr)
    , m_RefCount(1)
    , m_GlyphHead(nullptr)
    , m_CachedW(0)
    , m_CachedH(0)
    , m_LayoutGen(0)
    , m_Color(0xff080808)
    , m_Shadow(1) // FUN_00414850(1) from FUN_004147a0
{
    Pad29_[0] = 0;
    Pad29_[1] = 0;
    Pad29_[2] = 0;
}

CFontStringChild::~CFontStringChild()
{
    FreeGlyphList(this);
    FreeWide(m_Text);
    m_Text = nullptr;
    m_Capacity = 0;
}

int CFontStringChild::AddRef()
{
    // LAB_00414860
    ++m_RefCount;
    return m_RefCount;
}

int CFontStringChild::Release()
{
    // FUN_00414870 → FUN_00414c50 cleanup + operator_delete
    int const next = --m_RefCount;
    if (next < 1)
    {
        delete this;
        return next;
    }
    return next;
}

void CFontStringChild::BindFont(IFont* font)
{
    // LAB_004148b0
    if (m_Font == font)
    {
        return;
    }
    FreeGlyphList(this);
    m_LayoutGen = 0;
    m_Font = font;
}

IFont* CFontStringChild::GetFont() const
{
    // LAB_004148a0
    return m_Font;
}

wchar_t const* CFontStringChild::GetText() const
{
    // LAB_004313f0 (shared by ICF with the vtable at 0x005cacf8).
    return m_Text;
}

void CFontStringChild::SetText(wchar_t const* text)
{
    // LAB_00414920 (RET 4). A null on either side compares as DAT_005c8ce0 (L"").
    wchar_t const* incoming = text;
    if (m_Text == incoming)
    {
        return;
    }
    wchar_t const* left = TextOrEmpty(incoming);
    wchar_t const* right = TextOrEmpty(m_Text);
    if (wcscmp(left, right) == 0)
    {
        return;
    }

    FreeGlyphList(this);

    if (incoming == nullptr)
    {
        if (m_Text != nullptr && m_Text[0] != L'\0')
        {
            m_Text[0] = L'\0';
        }
        m_LayoutGen = 0;
        return;
    }

    // Allocation results are not tested.
    size_t const len = wcslen(incoming);
    unsigned const need = (unsigned)(len + 1);
    if (need > m_Capacity)
    {
        if (m_Text != nullptr)
        {
            m_Text = ReallocWide(m_Text, need * sizeof(wchar_t));
        }
        else
        {
            m_Text = AllocWideBytes(need * sizeof(wchar_t));
            m_Text[0] = L'\0';
        }
        m_Capacity = need;
    }
    wcsncpy(m_Text, incoming, len);
    m_Text[len] = L'\0';
    m_LayoutGen = 0;
}

int* CFontStringChild::GetSize(int* outWH)
{
    // LAB_00414a40 (RET 4; FUN_004127d0 reads the returned OutWH).
    // The generation is stamped before the font test, so a null font also just returns the
    // cached size.
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        if (m_Font != nullptr)
        {
            // The text pointer goes as it is (FontImp measures a null string as 0 x 0).
            int measure[2];
            m_Font->MeasureString(measure, m_Text, -1);
            // FUN_00413e80 inlined.
            if (measure[0] != m_CachedW || measure[1] != m_CachedH)
            {
                FreeGlyphList(this);
                m_CachedW = measure[0];
                m_CachedH = measure[1];
            }
        }
    }
    outWH[0] = m_CachedW;
    outWH[1] = m_CachedH;
    return outWH;
}

void CFontStringChild::SetColor(unsigned const* argb)
{
    // LAB_00414830: then a virtual tail jump into slot 8 with 1.
    m_Color = *argb;
    SetShadow(1);
}

void CFontStringChild::SetShadow(unsigned char value)
{
    // FUN_00414850.
    m_Shadow = value;
}

void CFontStringChild::Paint(void* origin, float drawCtx, float drawArg)
{
    // LAB_00412e50 (RET 0xc; no Ghidra function there). The second and third arguments are the
    // left and right trim of the string box (list_box.cpp passes its overflow as the third).
    float const trimLeft = drawCtx;
    float const trimRight = drawArg;
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);

    // FUN_005792b0(8) "TEXT".
    if (GetGameOption(GAME_OPT_TEXT) == 0)
        return;
    if (m_Text == nullptr || m_Text[0] == L'\0')
        return;

    // The shadow offset -- 2 above an 800-wide surface (DAT_00610850, signed), else 1.
    float const scale =
        (float)((int)g_RenderSurfaceWidth > 0x320 ? 2 : 1);
    float originX = (float)std::floor((double)org->m_X);
    float const originY = (float)std::floor((double)org->m_Y);
    int size[2];
    GetSize(size);

    int clipLeft = 0;
    int clipRight = (int)g_RenderSurfaceWidth - 1;
    int const trimLeftInt = (int)std::floor((double)trimLeft);
    int const trimRightInt = (int)std::floor((double)trimRight);
    if (trimRightInt > 0 || trimLeftInt > 0)
    {
        // The width is read unsigned.
        double const shifted = (double)originX - (double)trimLeftInt;
        clipRight = (int)((double)(unsigned)size[0] +
                                     shifted - (double)trimRightInt);
        if (clipRight < 0)
            clipRight = 0;
        if (clipRight > (int)g_RenderSurfaceWidth - 1)
            clipRight = (int)g_RenderSurfaceWidth - 1;
        // With a positive left trim the window starts at the old x and the string moves left
        // by the trim.
        if (trimLeftInt > 0)
        {
            clipLeft = (int)originX;
            originX = (float)shifted;
            if (clipLeft < 0)
                clipLeft = 0;
        }
    }

    // FUN_00402d30(DAT_00616670).
    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    FontAtlasPage* row = EnsurePages(1);
    if (row == nullptr)
        return;

    float const clipLeftF = (float)clipLeft;
    float const clipRightF = (float)clipRight;
    for (; row != nullptr; row = row->nextY)
    {
        for (FontAtlasPage* col = row; col != nullptr; col = col->nextX)
        {
            // DAT_005c75e0 = 0.5; the offsets are read unsigned.
            float const x0 = (float)(
                (double)(unsigned)col->srcX + originX - 0.5);
            float const y0 = (float)(
                (double)(unsigned)col->srcY + originY - 0.5);
            // Divided by the signed page size.
            float u0 = 0.0f;
            float v0 = 0.0f;
            float u1 = (float)((double)col->usedW /
                                          (double)(int)col->pageW);
            float v1 = (float)((double)col->usedH /
                                          (double)(int)col->pageH);
            // FUN_00402e30(frame, 2, 0) for every page, before any clipping. Retail writes only
            // the frame's texture dword; the four rect dwords are stack contents. The records
            // carry their own UVs, so the port passes zeros there.
            unsigned long frame[5] = {
                (unsigned long)reinterpret_cast<uintptr_t>(col->texture), 0ul, 0ul,
                0ul, 0ul};
            ScreenQuadBeginBatchFrame(frame, 2, false);
            // The shadow quad is offset from the unclipped corners.
            float clipX0 = x0;
            float clipY0 = y0;
            float x1 = (float)((double)col->usedW + x0);
            float y1 = (float)((double)col->usedH + y0);
            float shadowX0 = (float)((double)x0 + scale);
            float shadowY0 = (float)((double)y0 + scale);
            float shadowX1 = (float)((double)x1 + scale);
            float shadowY1 = (float)((double)y1 + scale);
            // FUN_00404670. A page clipped away on x goes on to the next one.
            if (ScreenQuadClip1D(&clipX0, &x1, &u0, &u1, clipLeftF, clipRightF,
                                 (float)((double)x1 - x0 + 1.0)) == 0)
                continue;
            // A page clipped away on y ends the whole paint.
            if (ScreenQuadClip1D(&clipY0, &y1, &v0, &v1, 0.0f,
                                 (float)((int)g_RenderSurfaceHeight - 1),
                                 (float)((double)y1 - clipY0 + 1.0)) == 0)
                return;

            // The shadow quad first, with its own UVs; colour = the tint's alpha (DAT_00616677)
            // over this string's colour.
            if (m_Shadow != 0)
            {
                float shadowU0 = 0.0f;
                float shadowV0 = 0.0f;
                float shadowU1 = (float)(
                    (double)col->usedW /
                    (double)(int)col->pageW);
                float shadowV1 = (float)(
                    (double)col->usedH /
                    (double)(int)col->pageH);
                if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, clipLeftF,
                                     clipRightF,
                                     (float)((double)shadowX1 -
                                                        shadowX0 + 1.0)) != 0 &&
                    ScreenQuadClip1D(&shadowY0, &shadowY1, &shadowV0, &shadowV1, 0.0f,
                                     (float)((int)g_RenderSurfaceHeight - 1),
                                     (float)((double)shadowY1 -
                                                        shadowY0 + 1.0)) != 0)
                {
                    unsigned const color = NumberPackColor(
                        (unsigned char)(FontAtlasDrawColor() >> 24), m_Color);
                    ScreenQuadRecord record;
                    record.x0 = shadowX0;
                    record.y0 = shadowY0;
                    record.x1 = shadowX1;
                    record.y1 = shadowY1;
                    record.depthA = 1.0f;
                    record.depthB = 1.0f;
                    record.u0 = shadowU0;
                    record.v0 = shadowV0;
                    record.u1 = shadowU1;
                    record.v1 = shadowV1;
                    record.colorBits = color;
                    ScreenQuadAppendRecord(record);
                }
            }

            // The page quad in the tint DAT_00616674.
            unsigned const tint = FontAtlasDrawColor();
            unsigned const color = NumberPackColor((unsigned char)(tint >> 24), tint);
            ScreenQuadRecord record;
            record.x0 = clipX0;
            record.y0 = clipY0;
            record.x1 = x1;
            record.y1 = y1;
            record.depthA = 1.0f;
            record.depthB = 1.0f;
            record.u0 = u0;
            record.v0 = v0;
            record.u1 = u1;
            record.v1 = v1;
            record.colorBits = color;
            ScreenQuadAppendRecord(record);
        }
    }
}

// ---------------------------------------------------------------------------
// Font::String host
// ---------------------------------------------------------------------------

void FontString::Construct()
{
    // FUN_004144b0
    m_Text = nullptr;
    m_Capacity = 0;
    m_MaxLines = 0x7fff;
    m_ChildAlloc = (unsigned char)(reinterpret_cast<uintptr_t>(this) >> 24);
    Pad0D[0] = 0;
    Pad0D[1] = 0;
    Pad0D[2] = 0;
    m_ChildBegin = nullptr;
    m_ChildEnd = nullptr;
    m_ChildCap = nullptr;
    m_FontIface = nullptr;
    m_ExtentW = 0;
    m_ExtentH = 0;
    m_LayoutGen = 0;
    m_ScaleKey = 0x7fff;
    m_MultiLine = 0;
    Pad31[0] = 0;
    Pad31[1] = 0;
    Pad31[2] = 0;
}

void FontString::ClearContents()
{
    // FUN_004144f0 — does NOT free the child vector buffer or clear m_ExtentW/H.
    if (m_Text != nullptr)
    {
        FreeWide(m_Text);
        m_Text = nullptr;
        m_Capacity = 0;
    }
    if (m_ChildBegin != nullptr)
    {
        FontStringChildSlot* it = m_ChildBegin;
        FontStringChildSlot* end = m_ChildEnd;
        while (it != end)
        {
            if (it->child != nullptr)
            {
                ReleaseChildSlot(*it);
            }
            ++it;
        }
        m_ChildEnd = m_ChildBegin;
    }
    m_LayoutGen = 0;
}

// FUN_00445dc0 (vector<child slot>::_Destroy; thiscall on the vector, RET 8). The slots
// themselves are not cleared.
void FontStringChildSlotsDestroy(FontStringChildSlot* first, FontStringChildSlot* last)
{
    FontStringChildSlot* it = first;
    for (; it != last; ++it)
    {
        if (it->child == nullptr)
            continue;
        it->child->Release();
    }
}

// FUN_00445d70 (the child vector's destructor; ECX = Font::String + 0xc).
void FontString::ChildVectorDestroy()
{
    FontStringChildSlotsDestroy(m_ChildBegin, m_ChildEnd);
    operator delete[](m_ChildBegin);
    m_ChildBegin = nullptr;
    m_ChildEnd = nullptr;
    m_ChildCap = nullptr;
}

// FUN_00444e50 (Font::String::~String): FUN_004144f0, then FUN_00445d70 and FUN_00444e20
// inlined.
void FontString::Destroy()
{
    ClearContents();
    ChildVectorDestroy();
    if (m_Text != nullptr)
    {
        FreeWide(m_Text);
        m_Text = nullptr;
        m_Capacity = 0;
    }
}

void FontString::SetFont(IFont* font)
{
    // FUN_004ea670 (thiscall, RET 4). The size is re-read each pass; no null test on the child,
    // no look at the kind byte.
    if (m_FontIface == font)
        return;
    m_FontIface = font;
    for (unsigned index = 0;
         m_ChildBegin != nullptr &&
         index < static_cast<unsigned>(m_ChildEnd - m_ChildBegin);
         ++index)
    {
        m_ChildBegin[index].child->BindFont(m_FontIface);
    }
    m_LayoutGen = 0;
}

void FontString::SetText(wchar_t const* text)
{
    // FUN_00415860
    if (this->m_Text == text)
    {
        return;
    }
    wchar_t const* left = TextOrEmpty(text);
    wchar_t const* right = TextOrEmpty(this->m_Text);
    if (wcscmp(left, right) == 0)
    {
        return;
    }

    // A non-empty old text is freed, then the child vector is erased whole (inlined
    // erase(begin, end)). No null test on begin -- an empty vector's begin == end.
    if (this->m_Text != nullptr && this->m_Text[0] != L'\0')
    {
        FreeWide(this->m_Text);
        this->m_Text = nullptr;
        m_Capacity = 0;
        FontStringChildSlot* it = m_ChildBegin;
        FontStringChildSlot* end = m_ChildEnd;
        while (it != end)
        {
            if (it->child != nullptr)
            {
                ReleaseChildSlot(*it);
            }
            ++it;
        }
        m_ChildEnd = m_ChildBegin;
        m_LayoutGen = 0;
    }

    if (text != nullptr)
    {
        size_t const len = wcslen(text);
        unsigned const need = static_cast<unsigned>(len + 1);
        if (need > m_Capacity)
        {
            // Neither allocation result is null-tested.
            if (this->m_Text == nullptr)
            {
                this->m_Text = AllocWideBytes(need * sizeof(wchar_t));
                this->m_Text[0] = L'\0';
            }
            else
            {
                this->m_Text = ReallocWide(this->m_Text, need * sizeof(wchar_t));
            }
            m_Capacity = need;
        }
        wcsncpy(this->m_Text, text, len);
        this->m_Text[len] = L'\0';
        m_LayoutGen = 0;
        return;
    }

    if (this->m_Text != nullptr && this->m_Text[0] != L'\0')
    {
        this->m_Text[0] = L'\0';
    }
    m_LayoutGen = 0;
}

void FontString::SetScale(float worldSize, float viewDepth)
{
    // FUN_004145d0. DAT_0067dc70 and DAT_0067dc9c are not font globals: they are the m_XScale
    // (+0x78) and ZNear (+0xa4) of the Win3D scene camera DAT_0067dbf8, read straight out of it.
    // Retail compares against double 0.001; no float lies in [0.001, 0.001f), so the float
    // compare is the same test.
    CSpaceCamera const* const cam = GetWin3DSceneCamera();
    float depth = std::fabs(viewDepth);
    if (depth < 0.001f)
    {
        depth = 1.0f;
    }
    double const term =
        ((double)cam->m_XScale / (double)cam->m_ZNear) *
        ((double)cam->m_ZNear / (double)depth) *
        (double)worldSize +
        0.5;
    int const key = (int)std::floor(term);
    if (key != m_ScaleKey)
    {
        m_ScaleKey = key;
        m_LayoutGen = 0;
    }
}

// FUN_00414640 (thiscall, RET 8: Index, Kind) -- the child at Index of the requested kind,
// created when missing. Returns the element; its callers go through its virtual slots.
CFontStringElement* FontString::EnsureChild(unsigned index, unsigned char kind)
{
    CFontStringElement* result = nullptr;
    bool reuse = false;

    if (m_ChildBegin != nullptr && index < (unsigned)(m_ChildEnd - m_ChildBegin))
    {
        FontStringChildSlot& slot = m_ChildBegin[index];
        if (slot.kind == kind)
        {
            result = slot.child;
            reuse = result != nullptr;
        }
        else
        {
            // No null test.
            slot.child->Release();
            slot.child = nullptr;
        }
    }

    if (!reuse)
    {
        // FUN_00414d10 (0x34) / FUN_004147a0 (0x2c).
        if (kind != 0)
            result = new CNumberStringChild();
        else
            result = new CFontStringChild();
        result->BindFont(m_FontIface);
    }

    // The size is re-read. The kind byte of a replaced child of the other kind stays as it was.
    if (m_ChildBegin != nullptr && index < (unsigned)(m_ChildEnd - m_ChildBegin))
    {
        m_ChildBegin[index].child = result;
        return result;
    }

    // Otherwise one slot is appended at the END whatever Index is; after the temporary and the
    // final Release (no null test) the vector keeps the single reference the constructor gave.
    {
        FontStringChildTemp temp(result, kind);
        ChildVectorInsertAtEnd(this, 1, temp.slot);
    }
    result->Release();
    return result;
}

CNumberStringChild* FontStringEnsureNumberChild(FontString* self, unsigned index)
{
    // FUN_00414640 with kind 1 (from FUN_004159a0), whose result gets vt+0x30 -- a slot
    // only a NumberString has. The element is a NumberString whenever FUN_004159a0 reaches this:
    // a stale kind byte 1 over a m_FontString needs the m_FontString children of a non-empty text
    // (FUN_004155c0 builds none for an empty one) to outlive that text, and every path that
    // empties it (FUN_00415860, FUN_004159a0, FUN_004144f0) releases the children first.
    return static_cast<CNumberStringChild*>(self->EnsureChild(index, 1));
}

void FontString::Rebuild()
{
    // FUN_004155c0 (thiscall). Without text or font the extents are left as they are.
    m_LayoutGen = g_FontLayoutGeneration;

    wchar_t const* text = this->m_Text;
    if (text == nullptr || text[0] == L'\0' || m_FontIface == nullptr)
    {
        return;
    }

    int lineCount = 0;

    if (m_MultiLine != 0)
    {
        // 0x400 {line, capacity} elements (FUN_00415850 through the EH vector constructor);
        // MaxLines capped unsigned; the width is the ScaleKey read unsigned.
        unsigned maxLines = (unsigned)this->m_MaxLines;
        if (maxLines >= 0x400)
        {
            maxLines = 0x400;
        }
        wchar_t* linePtrs[0x400];
        unsigned lineCaps[0x400];
        for (int i = 0; i < 0x400; ++i)
        {
            linePtrs[i] = nullptr;
            lineCaps[i] = 0;
        }
        float const wrapWidth =
            (float)(double)(unsigned)m_ScaleKey;
        FontStringWordWrap(m_FontIface, text, wrapWidth, linePtrs, lineCaps, &lineCount,
                           (int)maxLines);

        // Trailing spaces cut, never below one character.
        for (int i = 0; i < lineCount; ++i)
        {
            CFontStringElement* const child =
                EnsureChild((unsigned)i, 0);
            wchar_t* const line = linePtrs[i];
            size_t len = wcslen(line);
            while (len > 1 && line[len - 1] == L' ')
            {
                --len;
                line[len] = L'\0';
            }
            child->SetText(line);
        }

        // FUN_00444e20 on all 0x400.
        for (int i = 0; i < 0x400; ++i)
        {
            if (linePtrs[i] != nullptr)
            {
                FreeWide(linePtrs[i]);
                linePtrs[i] = nullptr;
                lineCaps[i] = 0;
            }
        }
    }
    else
    {
        // IFont slot 9: anything that fits gives one line with the whole text.
        if (m_FontIface->ProbeString(m_ScaleKey, text, -1) > 0)
        {
            lineCount = 1;
            EnsureChild(0, 0)->SetText(this->m_Text);
        }
    }

    // The child vector resized to the line count. The {0, 0} value is a stack temporary
    // (unwind Unwind@005b8899 -> FUN_00414790).
    {
        FontStringChildTemp emptySlot(nullptr, 0);
        unsigned const wanted = (unsigned)lineCount;
        unsigned const used = (m_ChildBegin == nullptr)
                                  ? 0
                                  : (unsigned)(m_ChildEnd - m_ChildBegin);
        if (used < wanted)
        {
            ChildVectorInsertAtEnd(this, wanted - used, emptySlot.slot);
        }
        else if (m_ChildBegin != nullptr && wanted < used)
        {
            // FUN_00418f70(0) on each surplus slot.
            for (unsigned i = wanted; i < used; ++i)
            {
                ReleaseChildSlot(m_ChildBegin[i]);
            }
            m_ChildEnd = m_ChildBegin + wanted;
        }
    }

    // The extents: max width (unsigned compare), summed heights; no test of the child.
    m_ExtentW = 0;
    m_ExtentH = 0;
    for (unsigned i = 0; m_ChildBegin != nullptr &&
                         i < (unsigned)(m_ChildEnd - m_ChildBegin);
         ++i)
    {
        int size[2] = {0, 0};
        m_ChildBegin[i].child->GetSize(size);
        if ((unsigned)m_ExtentW < (unsigned)size[0])
        {
            m_ExtentW = size[0];
        }
        m_ExtentH += size[1];
    }
}

int* FontString::GetExtent(int* outWH)
{
    // FUN_00414570 (thiscall, RET 4). No null test of OutWH.
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        Rebuild();
    }
    outWH[0] = m_ExtentW;
    outWH[1] = m_ExtentH;
    return outWH;
}

int FontString::ChildCount()
{
    // FUN_004145a0 (thiscall).
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        Rebuild();
    }
    if (m_ChildBegin == nullptr)
    {
        return 0;
    }
    return (int)(m_ChildEnd - m_ChildBegin);
}

// FUN_004142f0 (thiscall ECX = the draw origin, RET 0xc): the child's size, the box alignment,
// then the child's vt+0x24 with a local origin.
void FontStringDrawOrigin::DrawChildAligned(CFontStringElement* child, float drawCtx,
                                             float drawArg) const
{
    int size[2] = {0, 0};
    child->GetSize(size);

    FontStringDrawOrigin local;
    // Centring reads the width unsigned, right alignment signed.
    unsigned const hMode = m_HAlign;
    if (hMode == 1)
    {
        double const span =
            (double)m_Scale - (double)(unsigned)size[0];
        local.m_X = (float)(span * 0.5 + (double)m_X);
    }
    else if (hMode == 2)
    {
        local.m_X = (float)((double)m_Scale +
                                     (double)m_X -
                                     (double)size[0]);
    }
    else
    {
        local.m_X = m_X;
    }
    unsigned const vMode = m_VAlign;
    if (vMode == 1)
    {
        double const span =
            (double)m_Height - (double)(unsigned)size[1];
        local.m_Y = (float)(span * 0.5 + (double)m_Y);
    }
    else if (vMode == 2)
    {
        local.m_Y = (float)((double)m_Height +
                                     (double)m_Y -
                                     (double)size[1]);
    }
    else
    {
        local.m_Y = m_Y;
    }
    // The local origin is {x, y} followed on the stack by the integer {w, h} pair, whose bits go
    // unconverted into the float Scale / Height fields; the child paints read only x and y.
    BitCopy(local.m_Scale, size[0]);
    BitCopy(local.m_Height, size[1]);
    local.m_HAlign = 0;
    local.m_VAlign = 0;

    child->Paint(&local, drawCtx, drawArg);
}

void FontStringDrawOrigin::DrawChildren(FontString* self, float drawCtx, float drawArg)
{
    // FUN_004143c0 — thiscall ECX = Origin, args (Font::String*, DrawCtx, DrawArg), RET 0xc.
    if (self == nullptr)
    {
        return;
    }
    float const savedX = m_X;
    float const savedY = m_Y;

    // ftol(width) (truncation) is the wrap key.
    int const scaleKey = (int)m_Scale;
    if (scaleKey != self->m_ScaleKey)
    {
        self->m_ScaleKey = scaleKey;
        self->m_LayoutGen = 0;
    }
    if (self->m_LayoutGen != g_FontLayoutGeneration)
    {
        self->Rebuild();
    }

    // The count is taken once; each pass re-checks the vector bounds and a null child.
    int count = 0;
    if (self->m_ChildBegin != nullptr)
    {
        count = (int)(self->m_ChildEnd - self->m_ChildBegin);
    }
    for (int i = 0; i < count; ++i)
    {
        if (self->m_ChildBegin == nullptr ||
            (unsigned)i >= (unsigned)(self->m_ChildEnd - self->m_ChildBegin))
        {
            continue;
        }
        CFontStringElement* const child = self->m_ChildBegin[i].child;
        if (child == nullptr)
        {
            continue;
        }
        // Line I sits at y + h * I, the product read unsigned.
        int size[2] = {0, 0};
        child->GetSize(size);
        unsigned const lineOffset = (unsigned)(size[1] * i);
        m_X = savedX;
        m_Y = (float)((double)lineOffset + (double)savedY);
        DrawChildAligned(child, drawCtx, drawArg);
    }
}

void FontStringSetNumberText(FontString* self, char const* format)
{
    // FUN_004159a0 (thiscall, RET 8; the first argument is never read).
    // Only a non-empty wide text is dropped (with the children).
    if (self->m_Text != nullptr && self->m_Text[0] != L'\0')
    {
        FreeWide(self->m_Text);
        self->m_Text = nullptr;
        self->m_Capacity = 0;
        for (FontStringChildSlot* it = self->m_ChildBegin; it != self->m_ChildEnd; ++it)
        {
            if (it->child != nullptr)
            {
                ReleaseChildSlot(*it);
            }
        }
        self->m_ChildEnd = self->m_ChildBegin;
        self->m_LayoutGen = 0;
    }
    CNumberStringChild* const child = FontStringEnsureNumberChild(self, 0);
    child->Printf(format);
    // Widest width (unsigned) and summed height; the children are not null-checked.
    self->m_ExtentW = 0;
    self->m_ExtentH = 0;
    for (unsigned index = 0;
         self->m_ChildBegin != nullptr &&
         index < (unsigned)(self->m_ChildEnd - self->m_ChildBegin);
         ++index)
    {
        int size[2] = {0, 0};
        self->m_ChildBegin[index].child->GetSize(size);
        if ((unsigned)size[0] > (unsigned)self->m_ExtentW)
        {
            self->m_ExtentW = size[0];
        }
        self->m_ExtentH += size[1];
    }
}

// ---------------------------------------------------------------------------
// NumberString — `.?AUFontNumberString@@` size 0x34 (PTR_LAB_005c8ce8)
// ---------------------------------------------------------------------------

namespace
{

// DAT_00616638 / DAT_0061663c -- {text, capacity} built by XC thunk LAB_00413540 from
// u"-.0123456789MK%/" (005c8c90): capacity = wcslen + 1 = 17, freed by its atexit thunk
// LAB_004135e0. Nothing else writes it, so between the two it is this constant pair.
wchar_t const g_NumberGlyphText[] = L"-.0123456789MK%/";
unsigned const NUMBER_GLYPH_TEXT_CAPACITY = 17;

// DAT_00616538[0x100] / DAT_00616699 -- the byte -> glyph index map Printf builds on first use:
// zeroed, then map["-.0123456789MK%/"[i]] = i for i < 0x11 (DAT_005c8bb8, the NUL included, so
// map[0] = 16). Any other byte maps to 0, the '-' glyph.
unsigned char g_NumberGlyphMap[0x100];
unsigned char g_NumberGlyphMapBuilt = 0;
char const g_NumberGlyphChars[] = "-.0123456789MK%/";

// FUN_00413df0 (thiscall on a {wchar_t*, capacity} pair, RET 8): a null source clears a
// non-empty string; otherwise Len (-1: wcslen) characters are copied after growing the buffer
// to Len + 1 (realloc, or malloc with the first character zeroed), and [Len] = 0.
void AssignWideCount(wchar_t*& text, unsigned& capacity, wchar_t const* source, unsigned len)
{
    if (source == nullptr)
    {
        if (text != nullptr && text[0] != L'\0')
        {
            text[0] = L'\0';
        }
        return;
    }
    if (len == 0xffffffff)
    {
        len = (unsigned)wcslen(source);
    }
    unsigned const need = len + 1;
    if (need > capacity)
    {
        if (text != nullptr)
        {
            text = ReallocWide(text, need * 2);
        }
        else
        {
            text = AllocWideBytes(need * 2);
            text[0] = L'\0';
        }
        capacity = need;
    }
    wcsncpy(text, source, len);
    text[len] = L'\0';
}

} // namespace

// FUN_004152e0 (thiscall on a m_FontString, RET 4): a stale grid goes back to the pool, an empty
// one is rasterised (FUN_004127d0 with the argument). The generation is not stamped here.
FontAtlasPage* CFontStringChild::EnsurePages(unsigned char skipSizeCheck)
{
    if (m_LayoutGen != g_FontLayoutGeneration && m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(m_GlyphHead);
    }
    if (m_GlyphHead == nullptr)
    {
        Rasterize(skipSizeCheck);
    }
    return m_GlyphHead;
}

namespace
{

// The glyph m_FontString of a face, as three retail sites build it inline (FUN_00413710,
// LAB_00415090, FUN_00414070): FUN_00417620, the face key, FUN_00413df0 with DAT_00616638 /
// DAT_0061663c (so 17 characters, capacity 18), then FUN_004152e0's body; a grid that is
// still empty releases the m_FontString again.
void NumberFaceCreateGlyph(NumberFace* face)
{
    CFontStringChild* const glyph = new CFontStringChild();
    face->m_Glyph = glyph;
    glyph->BindFont(face->m_FontKey);
    AssignWideCount(glyph->m_Text, glyph->m_Capacity, g_NumberGlyphText, NUMBER_GLYPH_TEXT_CAPACITY);
    if (glyph->EnsurePages(0) == nullptr)
    {
        glyph->Release();
        face->m_Glyph = nullptr;
    }
}

// The advance / texture table of a face from its glyph m_FontString and its first page, as
// FUN_00414070 and LAB_00415090 both compute it: IFont slot 10 over the glyph text with the
// text's capacity (18) as the count, straight into face+8. Retail lets the widths past the 17th
// run on into Uv[0..], which the loop then overwrites field by field; the port collects them
// in a buffer of the capacity and keeps the first 17, which leaves the face bytes identical.
void NumberFaceBuildTable(NumberFace* face, CFontStringChild* glyph, FontAtlasPage* page)
{
    IFont* const font = glyph->GetFont();
    wchar_t const* const text = glyph->GetText();
    std::vector<int> widths(glyph->m_Capacity > 17 ? glyph->m_Capacity : 17, 0);
    font->GetCharWidths(text, (int)glyph->m_Capacity, widths.data());
    for (unsigned index = 0; index < 17 && index < glyph->m_Capacity; ++index)
    {
        face->m_Advance[index] = widths[index];
    }

    // usedH read unsigned, pageH signed; stays on the FPU stack for the loop.
    double const vRatio = (double)page->usedH /
                          (double)(int)page->pageH;
    float previous = 0.0f; // DAT_005c7474
    float sum = 0.0f;
    for (unsigned index = 0; index < 17; ++index)
    {
        sum = (float)((double)face->m_Advance[index] +
                                 (double)sum);
        face->m_UV[index].v0 = 0.0f;
        float const u1 =
            (float)((double)sum / (double)page->pageW);
        face->m_UV[index].u0 = previous;
        face->m_UV[index].u1 = u1;
        face->m_UV[index].v1 = (float)vRatio;
        previous = u1;
    }
}

} // namespace

// FUN_00414070 (thiscall on the face) -- rebuild the advance / texture table when the face's
// generation is stale.
void NumberFace::Rebuild()
{
    if (m_LayoutGen == g_FontLayoutGeneration)
    {
        return;
    }
    if (this->m_Glyph == nullptr)
    {
        NumberFaceCreateGlyph(this);
    }
    CFontStringChild* const glyph = this->m_Glyph;
    if (glyph == nullptr)
    {
        return;
    }
    // The generation is stamped before the pages are looked at.
    m_LayoutGen = g_FontLayoutGeneration;
    FontAtlasPage* const page = glyph->EnsurePages(0);
    if (page == nullptr)
    {
        return;
    }
    NumberFaceBuildTable(this, glyph, page);
}

namespace
{

// FUN_00418890(Last, 1, &Glyph) -- VC6 vector<char>::insert at the end: with no spare
// capacity a new buffer of size + max(1, size) (1 for an empty vector), the old bytes copied,
// the old buffer freed; else in place.
void NumberGlyphAppend(CNumberStringChild* self, unsigned char glyph)
{
    unsigned const spare = (unsigned)(self->m_GlyphEnd - self->m_GlyphLast);
    if (spare < 1)
    {
        unsigned const size = self->m_GlyphFirst == nullptr
                                  ? 0
                                  : (unsigned)(self->m_GlyphLast - self->m_GlyphFirst);
        unsigned grow = 1;
        if (self->m_GlyphFirst != nullptr && size > 1)
        {
            grow = size;
        }
        unsigned const newCapacity = size + grow;
        unsigned char* const newFirst = static_cast<unsigned char*>(::operator new(newCapacity));
        unsigned char* out = newFirst;
        for (unsigned char* in = self->m_GlyphFirst; in != self->m_GlyphLast; ++in)
        {
            *out = *in;
            ++out;
        }
        *out = glyph;
        ::operator delete(self->m_GlyphFirst);
        self->m_GlyphFirst = newFirst;
        self->m_GlyphLast = newFirst + size + 1;
        self->m_GlyphEnd = newFirst + newCapacity;
        return;
    }
    *self->m_GlyphLast = glyph;
    ++self->m_GlyphLast;
}

// ARGB assembled the way LAB_004137a0 does it: alpha given, then bytes 0, 1, 2 of Source from
// high to low -- the red and blue bytes of a D3DCOLOR trade places.
unsigned NumberPackColor(unsigned char alpha, unsigned source)
{
    unsigned const b0 = source & 0xff;
    unsigned const b1 = (source >> 8) & 0xff;
    unsigned const b2 = (source >> 16) & 0xff;
    return ((unsigned)alpha << 24) | (b0 << 16) | (b1 << 8) | b2;
}

} // namespace

void HUDWideText::Assign(wchar_t const* source, unsigned len)
{
    // FUN_00413df0 on a free-standing {Text, Capacity} head (PageCharacterSelectSingle's
    // ShowDetails).
    AssignWideCount(m_Text, m_Capacity, source, len);
}

CNumberStringChild::CNumberStringChild()
    : m_Alloc04(0)
    , m_GlyphFirst(nullptr)
    , m_GlyphLast(nullptr)
    , m_GlyphEnd(nullptr)
    , m_Font(nullptr)
    , m_RefCount(1)
    , m_Color(0xff080808)
    , m_Shadow(0)
    , m_LayoutGen(0)
    , m_Width(0)
    , m_Height(0)
    , m_FaceCache(nullptr)
{
    // FUN_00414d10: +4 is a stack byte in retail (the vector allocator); then FUN_004154e0(1)
    // through the vtable.
    Pad05_[0] = 0;
    Pad05_[1] = 0;
    Pad05_[2] = 0;
    Pad21_[0] = 0;
    Pad21_[1] = 0;
    Pad21_[2] = 0;
    SetShadow(1);
}

CNumberStringChild::~CNumberStringChild()
{
    // FUN_004154f0: the face first, then the glyph vector.
    if (m_FaceCache != nullptr)
    {
        NumberFaceRelease(m_FaceCache);
        m_FaceCache = nullptr;
    }
    ::operator delete(m_GlyphFirst);
    m_GlyphFirst = nullptr;
    m_GlyphLast = nullptr;
    m_GlyphEnd = nullptr;
}

int CNumberStringChild::AddRef()
{
    // LAB_00414f70
    ++m_RefCount;
    return m_RefCount;
}

int CNumberStringChild::Release()
{
    // FUN_00414f80.
    int const remaining = --m_RefCount;
    if (remaining < 1)
    {
        delete this;
    }
    return remaining;
}

void CNumberStringChild::BindFont(IFont* font)
{
    // FUN_00414fb0 (RET 4).
    if (m_Font == font)
    {
        return;
    }
    m_Font = font;
    if (m_FaceCache != nullptr)
    {
        NumberFaceRelease(m_FaceCache);
        m_FaceCache = nullptr;
    }
    // Retail zeroes +0x24 on every change, face or not.
    m_LayoutGen = 0;
}

IFont* CNumberStringChild::GetFont() const
{
    // LAB_00415070.
    return m_Font;
}

wchar_t const* CNumberStringChild::GetText() const
{
    // LAB_00415080: DAT_005c8ce0, the shared empty wide string.
    return L"";
}

void CNumberStringChild::SetText(wchar_t const* text)
{
    // LAB_0053e4a0 (an ICF-folded empty body shared with 20 other slots).
    (void)text;
}

int* CNumberStringChild::GetSize(int* outWH)
{
    // LAB_00415090 (RET 4).
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        m_Width = 0;
        m_Height = 0;
        // FUN_00413710.
        if (m_FaceCache == nullptr)
        {
            m_FaceCache = NumberFaceGetOrCreate(m_Font);
        }
        NumberFace* const face = m_FaceCache;
        if (face != nullptr)
        {
            if (face->m_Glyph == nullptr)
            {
                NumberFaceCreateGlyph(face);
            }
            CFontStringChild* const glyph = face->m_Glyph;
            if (glyph != nullptr)
            {
                int glyphSize[2] = {0, 0};
                glyph->GetSize(glyphSize);
                m_Height = glyphSize[1];
                // A face gone stale meanwhile gets its table rebuilt first (FUN_00414070's
                // steps inlined).
                for (unsigned char* it = m_GlyphFirst; it != m_GlyphLast; ++it)
                {
                    unsigned const index = *it;
                    if (face->m_LayoutGen != g_FontLayoutGeneration)
                    {
                        if (face->m_Glyph == nullptr)
                        {
                            NumberFaceCreateGlyph(face);
                        }
                        CFontStringChild* const current = face->m_Glyph;
                        if (current != nullptr)
                        {
                            face->m_LayoutGen = g_FontLayoutGeneration;
                            FontAtlasPage* const page = current->EnsurePages(0);
                            if (page != nullptr)
                            {
                                NumberFaceBuildTable(face, current, page);
                            }
                        }
                    }
                    m_Width += face->m_Advance[index];
                }
            }
        }
    }
    outWH[0] = m_Width;
    outWH[1] = m_Height;
    return outWH;
}

void CNumberStringChild::SetColor(unsigned const* argb)
{
    // LAB_004154c0: then a virtual tail jump into slot 8 with 1.
    m_Color = *argb;
    SetShadow(1);
}

void CNumberStringChild::SetShadow(unsigned char value)
{
    // FUN_004154e0.
    m_Shadow = value;
}

void CNumberStringChild::FormatFloat(float value, int decimals, char suffix)
{
    // LAB_00414f00 (RET 0xc).
    char format[0xc];
    _snprintf(format, 10, "%%.%df%c", decimals, (int)suffix);
    Printf(format, (double)value);
}

void CNumberStringChild::FormatInt(int value, char suffix)
{
    // LAB_00414f50 (RET 8): "%d%c" is DAT_005c8d28; the suffix is sign-extended.
    Printf("%d%c", value, (int)suffix);
}

void CNumberStringChild::Printf(char const* format, ...)
{
    // LAB_00414db0 (cdecl through vt+0x30). _vsnprintf into a 0x20-byte local.
    // Deviation: the port keeps one more byte and a NUL there. When the output does not fit,
    // retail gets -1 and an unterminated buffer, reserves new(0) with End = First - 1, and reads
    // the stack past the buffer -- heap and stack corruption that no retail caller reaches
    // (their formats are a number and a suffix).
    char buffer[0x21];
    va_list args;
    va_start(args, format);
    int const count = MsvcrtNumericVsnprintf(buffer, 0x20, format, args);
    va_end(args);
    buffer[0x20] = '\0';

    // reserve(Count) (FUN_0044ce60 copies the old bytes one by one).
    unsigned const capacity =
        m_GlyphFirst == nullptr ? 0 : (unsigned)(m_GlyphEnd - m_GlyphFirst);
    if (count >= 0 && capacity < (unsigned)count)
    {
        unsigned char* const newFirst =
            static_cast<unsigned char*>(::operator new((size_t)count));
        unsigned char* out = newFirst;
        for (unsigned char* in = m_GlyphFirst; in != m_GlyphLast; ++in)
        {
            *out = *in;
            ++out;
        }
        unsigned const size =
            m_GlyphFirst == nullptr ? 0 : (unsigned)(m_GlyphLast - m_GlyphFirst);
        ::operator delete(m_GlyphFirst);
        m_GlyphEnd = newFirst + count;
        m_GlyphLast = newFirst + size;
        m_GlyphFirst = newFirst;
    }

    if (m_GlyphFirst != nullptr)
    {
        m_GlyphLast = m_GlyphFirst;
    }

    if (g_NumberGlyphMapBuilt == 0)
    {
        g_NumberGlyphMapBuilt = 1;
        std::memset(g_NumberGlyphMap, 0, sizeof(g_NumberGlyphMap));
        for (unsigned index = 0; index < 0x11; ++index)
        {
            g_NumberGlyphMap[(unsigned char)g_NumberGlyphChars[index]] =
                (unsigned char)index;
        }
    }

    // Retail indexes the map with the byte sign-extended, so a byte >= 0x80 would read the 0x80
    // bytes before DAT_00616538; vsnprintf of the callers' formats only yields ASCII.
    for (char const* it = buffer; *it != '\0'; ++it)
    {
        NumberGlyphAppend(this, g_NumberGlyphMap[(unsigned char)(*it)]);
    }

    m_LayoutGen = 0;
}

void CNumberStringChild::Paint(void* origin, float drawCtx, float drawArg)
{
    // LAB_004137a0 (RET 0xc) -- only the origin is read; the two trailing arguments are not.
    (void)drawCtx;
    (void)drawArg;
    if (g_NumberStringPaintDisable != 0)
    {
        return;
    }
    if (m_GlyphFirst == nullptr || m_GlyphLast == m_GlyphFirst)
    {
        return;
    }
    if (m_FaceCache == nullptr)
    {
        m_FaceCache = NumberFaceGetOrCreate(m_Font);
    }
    NumberFace* const face = m_FaceCache;
    if (face == nullptr)
    {
        return;
    }
    if (face->m_Glyph == nullptr)
    {
        NumberFaceCreateGlyph(face);
    }
    CFontStringChild* const glyph = face->m_Glyph;
    if (glyph == nullptr)
    {
        return;
    }
    // No release of the glyph on failure here.
    FontAtlasPage* const page = glyph->EnsurePages(0);
    if (page == nullptr)
    {
        return;
    }

    // FUN_00402d30(DAT_00616670).
    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    // The shadow offset / pixel scale -- 2 above an 800-wide surface (signed), else 1.
    int const scaleInt = (int)g_RenderSurfaceWidth > 0x320 ? 2 : 1;
    float const scale = (float)scaleInt;
    // DAT_005c75e8 (double 0.5).
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);
    float const x0 = (float)(std::floor((double)org->m_X) - 0.5);
    float const y0 = (float)(std::floor((double)org->m_Y) - 0.5);
    // FUN_00402e30(frame, 2, 1). Retail leaves the frame's four rect dwords unwritten (stack
    // contents); the records below carry their own UVs, so the port passes zeros there.
    unsigned long frame[5] = {(unsigned long)reinterpret_cast<uintptr_t>(page->texture),
                              0ul, 0ul, 0ul, 0ul};
    ScreenQuadBeginBatchFrame(frame, 2, true);
    if (face->m_LayoutGen != g_FontLayoutGeneration)
    {
        face->Rebuild();
    }
    int size[2] = {0, 0};
    GetSize(size);

    // The string box, w and h read unsigned, with the UV rect {0, glyph 0's V0, 1, glyph 0's V1}.
    float const x1 = (float)(
        (double)(unsigned)size[0] + x0 + scale);
    float const y1 = (float)(
        (double)(unsigned)size[1] + y0 + scale);
    float clipX0 = x0;
    float clipY0 = y0;
    float clipX1 = x1;
    float clipY1 = y1;
    float clipU0 = 0.0f;
    float clipV0 = face->m_UV[0].v0;
    float clipU1 = 1.0f;
    float clipV1 = face->m_UV[0].v1;
    int const screenW = (int)g_RenderSurfaceWidth;
    int const screenH = (int)g_RenderSurfaceHeight;
    // FUN_00404670, y first.
    if (ScreenQuadClip1D(&clipY0, &clipY1, &clipV0, &clipV1, 0.0f,
                         (float)(screenH - 1),
                         (float)((double)y1 - y0 + 1.0)) == 0)
    {
        return;
    }
    if (ScreenQuadClip1D(&clipX0, &clipX1, &clipU0, &clipU1, 0.0f,
                         (float)(screenW - 1),
                         (float)((double)x1 - x0 + 1.0)) == 0)
    {
        return;
    }

    // The pen starts at the unclipped X0.
    float penX = x0;
    for (unsigned char* it = m_GlyphFirst; it != m_GlyphLast; ++it)
    {
        unsigned const index = *it;
        // FUN_00414070 on a stale face, before and after the advance read.
        if (face->m_LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const advance = (float)face->m_Advance[index];
        if (face->m_LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const glyphX0 = penX;
        penX = (float)((double)advance + penX);
        NumberGlyphUV const& uv = face->m_UV[index];

        // A glyph starting left of the clipped box is skipped (ordered less only).
        if (glyphX0 < clipX0)
        {
            continue;
        }
        // One ending at or past the clipped right edge ends the string; unordered keeps drawing.
        if (penX >= clipX1)
        {
            return;
        }

        // The shadow quad: y from the clipped box top + scale down to the clipped box bottom,
        // clipped on x again; colour = the tint's alpha over this string's colour.
        if (m_Shadow != 0)
        {
            float shadowX0 = (float)((double)glyphX0 + scale);
            float const shadowY0 = (float)((double)clipY0 + scale);
            float shadowX1 = (float)((double)penX + scale);
            float shadowU0 = uv.u0;
            float shadowU1 = uv.u1;
            if (ScreenQuadClip1D(&shadowX0, &shadowX1, &shadowU0, &shadowU1, 0.0f,
                                 (float)(screenW - 1),
                                 (float)((double)shadowX1 - shadowX0 + 1.0)) != 0)
            {
                unsigned const tint = FontAtlasDrawColor();
                unsigned const color =
                    NumberPackColor((unsigned char)(tint >> 24), m_Color);
                ScreenQuadRecord record;
                record.x0 = shadowX0;
                record.y0 = shadowY0;
                record.x1 = shadowX1;
                record.y1 = clipY1;
                record.depthA = 1.0f;
                record.depthB = 1.0f;
                record.u0 = shadowU0;
                record.v0 = clipV0;
                record.u1 = shadowU1;
                record.v1 = clipV1;
                record.colorBits = color;
                ScreenQuadAppendRecord(record);
            }
        }

        // The glyph quad down to the clipped bottom - scale, skipped when that is above the top
        // (unordered too).
        float const glyphY1 = (float)((double)clipY1 - scale);
        if (!(glyphY1 >= clipY0))
        {
            continue;
        }
        unsigned const tint = FontAtlasDrawColor();
        unsigned const color = NumberPackColor((unsigned char)(tint >> 24), tint);
        ScreenQuadRecord record;
        record.x0 = glyphX0;
        record.y0 = clipY0;
        record.x1 = penX;
        record.y1 = glyphY1;
        record.depthA = 1.0f;
        record.depthB = 1.0f;
        record.u0 = uv.u0;
        record.v0 = clipV0;
        record.u1 = uv.u1;
        record.v1 = clipV1;
        record.colorBits = color;
        ScreenQuadAppendRecord(record);
    }
}

NumberFace* NumberFaceGetOrCreate(IFont* fontKey)
{
    // FUN_00413710 (retail takes the key by pointer).
    if (fontKey == nullptr)
    {
        return nullptr;
    }
    // FUN_0046d6d0: insert (key, null) or land on the existing node.
    NumberFace*& slot =
        g_NumberFaceMap
            .insert(std::map<unsigned, NumberFace*>::value_type(
                (unsigned)reinterpret_cast<uintptr_t>(fontKey), nullptr))
            .first->second;
    if (slot != nullptr)
    {
        ++slot->m_RefCount;
        return slot;
    }
    // operator new(0x164); only +0, +4, +0x15c and +0x160 are written. A failed allocation
    // stores null into the node.
    NumberFace* face = new (std::nothrow) NumberFace;
    if (face != nullptr)
    {
        face->m_Glyph = nullptr;
        face->m_LayoutGen = 0;
        face->m_FontKey = fontKey;
        face->m_RefCount = 1;
    }
    slot = face;
    return face;
}

void NumberFaceRelease(NumberFace* face)
{
    // The sequence FUN_00414fb0 and the NumberString dtor both inline (find FUN_00432240,
    // erase FUN_0046c8c0). The node is looked up before the count drops. Callers test the face
    // first.
    std::map<unsigned, NumberFace*>::iterator found =
        g_NumberFaceMap.find((unsigned)reinterpret_cast<uintptr_t>(face->m_FontKey));
    int const remaining = --face->m_RefCount;
    if (remaining <= 0)
    {
        // FUN_00415050.
        if (face->m_Glyph != nullptr)
        {
            face->m_Glyph->Release();
            face->m_Glyph = nullptr;
        }
        face->m_LayoutGen = 0;
        delete face;
    }
    if (found != g_NumberFaceMap.end() && remaining <= 0)
    {
        g_NumberFaceMap.erase(found);
    }
}

void NumberFaceResetAll()
{
    // Inlined in FUN_004180c0: FUN_00415050 on every non-null face.
    std::map<unsigned, NumberFace*>::iterator it = g_NumberFaceMap.begin();
    for (; it != g_NumberFaceMap.end(); ++it)
    {
        NumberFace* const face = it->second;
        if (face == nullptr)
        {
            continue;
        }
        if (face->m_Glyph != nullptr)
        {
            face->m_Glyph->Release();
            face->m_Glyph = nullptr;
        }
        face->m_LayoutGen = 0;
    }
}
