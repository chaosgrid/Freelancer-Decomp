// The font string: measuring, laying out, caching and drawing one text string through the font
// atlas, plus the numeric-string variant and the layout generation counter.
//
// The classes are declared in FontString.h.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#include "FontString.h"
#include "Port/BitCast.h"
#include "Port/MsvcrtNumericFormat.h"

#include "FontAtlas.h"
#include "FontImp.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Win3D.h"
#include "Port/TextOrEmpty.h"
#include "Space/Cameras/SpaceCamera.h"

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
// Globals
// ---------------------------------------------------------------------------

// Starts at 1 (every cached layout starts at 0, so the first use always rebuilds). Its only
// writer is FontDeviceReset, which bumps it and wraps 0 back to 1.
int g_FontLayoutGeneration = 1;

// NumberString paint kill switch; nothing sets it.
unsigned char g_NumberStringPaintDisable = 0;

// Types and helpers local to this file.
namespace
{

// Defined further down in this file's second anonymous block; CFontStringChild::Paint uses both.
unsigned NumberPackColor(unsigned char alpha, unsigned source);

// The number faces by font, key compared unsigned. At exit only the tree nodes are freed -- a
// face still referenced then is not deleted.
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

// Greedy word-wrap via IFont::GetGlyphAdvance. The lines come as two parallel arrays, text and
// capacity. Nothing is null-tested.
// Retail: 0x00418180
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

    // Every line is measured and consumed even past maxLines; only the store is skipped.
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

// A child slot's copy constructor run in place; the null test is the placement new's own.
// Retail: 0x00418f10
void ChildSlotCopyConstruct(FontStringChildSlot* dest, FontStringChildSlot const& source)
{
    if (dest == nullptr)
        return;
    dest->Child = source.Child;
    dest->Kind = source.Kind;
    if (dest->Child != nullptr)
        dest->Child->AddRef();
}

} // namespace

// Retail: 0x00418610
void FontString::InsertChildrenAtEnd(unsigned count, FontStringChildSlot const& value)
{
    FontStringChildSlot* const oldFirst = m_ChildBegin;
    FontStringChildSlot* const oldLast = m_ChildEnd;
    unsigned const room = (unsigned)(m_ChildCap - oldLast);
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
            if (it->Child != nullptr)
                it->Child->Release();
        }
        operator delete[](oldFirst);
        m_ChildCap = newBuf + newCap;
        m_ChildEnd = (oldFirst == nullptr) ? newBuf + count : newBuf + size + count;
        m_ChildBegin = newBuf;
        return;
    }
    for (unsigned index = 0; index < count; ++index)
        ChildSlotCopyConstruct(oldLast + index, value);
    m_ChildEnd = oldLast + count;
}

// The glyph grid back to the free-page pool (textures kept).
void CFontStringChild::FreeGlyphList()
{
    if (m_GlyphHead != nullptr)
    {
        FontAtlasFreePages(m_GlyphHead);
    }
}

namespace
{

void ReleaseChildSlot(FontStringChildSlot& slot)
{
    if (slot.Child == nullptr)
    {
        return;
    }
    slot.Child->Release();
    slot.Child = nullptr;
}

// A child slot held by value on the stack: the argument InsertChildrenAtEnd copies from. Built
// as {child, kind} with the child AddRef'd when non-null; the destructor releases a non-null
// child on both the normal and the unwind path (EnsureChild, Rebuild).
struct FontStringChildTemp
{
    FontStringChildTemp(CFontStringElement* inChild, unsigned char inKind)
    {
        Slot.Child = inChild;
        Slot.Kind = inKind;
        if (Slot.Child != nullptr)
            Slot.Child->AddRef();
    }

    // Retail: 0x00414790
    ~FontStringChildTemp()
    {
        ReleaseChildSlot(Slot);
    }

    FontStringChildTemp(FontStringChildTemp const&) = delete;
    FontStringChildTemp& operator=(FontStringChildTemp const&) = delete;

    FontStringChildSlot Slot;
};

} // namespace

// ---------------------------------------------------------------------------
// The {Text, Capacity} wide-string head (HUDWideText)
// ---------------------------------------------------------------------------

// Retail: 0x004142a0
void HUDWideText::Reserve(unsigned need)
{
    // Allocation results are stored unchecked.
    if (need <= Capacity)
        return;
    if (Text != nullptr)
    {
        Text = static_cast<wchar_t*>(realloc(Text, need * 2));
        Capacity = need;
        return;
    }
    Text = static_cast<wchar_t*>(malloc(need * 2));
    Text[0] = 0;
    Capacity = need;
}

// Retail: 0x00414280
void HUDWideText::Clear()
{
    if (Text != nullptr && Text[0] != 0)
        Text[0] = 0;
}

// Retail: 0x00444e20
void HUDWideText::Free()
{
    if (Text != nullptr)
    {
        free(Text);
        Text = nullptr;
        Capacity = 0;
    }
}

// ---------------------------------------------------------------------------
// CFontStringChild
// ---------------------------------------------------------------------------

// Retail: 0x004147a0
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
    , m_Shadow(1)
{
}

// Retail: 0x00414c50
CFontStringChild::~CFontStringChild()
{
    FreeGlyphList();
    FreeWide(m_Text);
    m_Text = nullptr;
    m_Capacity = 0;
}

// Retail: 0x00414860
int CFontStringChild::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x00414870
int CFontStringChild::Release()
{
    int const next = --m_RefCount;
    if (next < 1)
    {
        delete this;
        return next;
    }
    return next;
}

// Retail: 0x004148b0
void CFontStringChild::BindFont(IFont* font)
{
    if (m_Font == font)
    {
        return;
    }
    FreeGlyphList();
    m_LayoutGen = 0;
    m_Font = font;
}

// Retail: 0x004148a0
IFont* CFontStringChild::GetFont() const
{
    return m_Font;
}

// Retail: 0x004313f0
wchar_t const* CFontStringChild::GetText() const
{
    return m_Text;
}

// Retail: 0x00414920
void CFontStringChild::SetText(wchar_t const* text)
{
    // A null on either side compares as L"".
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

    FreeGlyphList();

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

// Retail: 0x00414a40
int* CFontStringChild::GetSize(int* outWH)
{
    // The generation is stamped before the font test, so a null font also just returns the
    // cached size.
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        if (m_Font != nullptr)
        {
            // The text pointer goes as it is (CFontImp measures a null string as 0 x 0).
            int measure[2];
            m_Font->MeasureString(measure, m_Text, -1);
            if (measure[0] != m_CachedW || measure[1] != m_CachedH)
            {
                FreeGlyphList();
                m_CachedW = measure[0];
                m_CachedH = measure[1];
            }
        }
    }
    outWH[0] = m_CachedW;
    outWH[1] = m_CachedH;
    return outWH;
}

// Retail: 0x00414830
void CFontStringChild::SetColor(unsigned const* argb)
{
    m_Color = *argb;
    SetShadow(1);
}

// Retail: 0x00414850
void CFontStringChild::SetShadow(unsigned char value)
{
    m_Shadow = value;
}

// Retail: 0x00412e50
void CFontStringChild::Paint(void* origin, float drawCtx, float drawArg)
{
    // The second and third arguments are the left and right trim of the string box
    // (UIListBoxBase.cpp passes its overflow as the third).
    float const trimLeft = drawCtx;
    float const trimRight = drawArg;
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);

    if (GetGameOption(GAME_OPT_TEXT) == 0)
        return;
    if (m_Text == nullptr || m_Text[0] == L'\0')
        return;

    // The shadow offset -- 2 above an 800-wide surface (signed), else 1.
    float const scale =
        (float)((int)g_RenderSurfaceWidth > 0x320 ? 2 : 1);
    float originX = (float)std::floor((double)org->x);
    float const originY = (float)std::floor((double)org->y);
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

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    FontAtlasPage* row = EnsurePages(1);
    if (row == nullptr)
        return;

    float const clipLeftF = (float)clipLeft;
    float const clipRightF = (float)clipRight;
    for (; row != nullptr; row = row->NextY)
    {
        for (FontAtlasPage* col = row; col != nullptr; col = col->NextX)
        {
            // The offsets are read unsigned.
            float const x0 = (float)(
                (double)(unsigned)col->SrcX + originX - 0.5);
            float const y0 = (float)(
                (double)(unsigned)col->SrcY + originY - 0.5);
            // Divided by the signed page size.
            float u0 = 0.0f;
            float v0 = 0.0f;
            float u1 = (float)((double)col->UsedW /
                                          (double)(int)col->PageW);
            float v1 = (float)((double)col->UsedH /
                                          (double)(int)col->PageH);
            // A batch frame for every page, before any clipping. Only the texture is set: the
            // records carry their own UVs, so the four rect words are zero (the original leaves
            // them unset).
            unsigned long frame[5] = {
                (unsigned long)reinterpret_cast<uintptr_t>(col->Texture), 0ul, 0ul,
                0ul, 0ul};
            ScreenQuadBeginBatchFrame(frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);
            // The shadow quad is offset from the unclipped corners.
            float clipX0 = x0;
            float clipY0 = y0;
            float x1 = (float)((double)col->UsedW + x0);
            float y1 = (float)((double)col->UsedH + y0);
            float shadowX0 = (float)((double)x0 + scale);
            float shadowY0 = (float)((double)y0 + scale);
            float shadowX1 = (float)((double)x1 + scale);
            float shadowY1 = (float)((double)y1 + scale);
            // A page clipped away on x goes on to the next one.
            if (ScreenQuadClip1D(&clipX0, &x1, &u0, &u1, clipLeftF, clipRightF,
                                 (float)((double)x1 - x0 + 1.0)) == 0)
                continue;
            // A page clipped away on y ends the whole paint.
            if (ScreenQuadClip1D(&clipY0, &y1, &v0, &v1, 0.0f,
                                 (float)((int)g_RenderSurfaceHeight - 1),
                                 (float)((double)y1 - clipY0 + 1.0)) == 0)
                return;

            // The shadow quad first, with its own UVs; colour = the tint's alpha over this
            // string's colour.
            if (m_Shadow != 0)
            {
                float shadowU0 = 0.0f;
                float shadowV0 = 0.0f;
                float shadowU1 = (float)(
                    (double)col->UsedW /
                    (double)(int)col->PageW);
                float shadowV1 = (float)(
                    (double)col->UsedH /
                    (double)(int)col->PageH);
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
                    record.z = 1.0f;
                    record.rhw = 1.0f;
                    record.u0 = shadowU0;
                    record.v0 = shadowV0;
                    record.u1 = shadowU1;
                    record.v1 = shadowV1;
                    record.ColorBits = color;
                    ScreenQuadAppendRecord(record);
                }
            }

            // The page quad in the tint.
            unsigned const tint = FontAtlasDrawColor();
            unsigned const color = NumberPackColor((unsigned char)(tint >> 24), tint);
            ScreenQuadRecord record;
            record.x0 = clipX0;
            record.y0 = clipY0;
            record.x1 = x1;
            record.y1 = y1;
            record.z = 1.0f;
            record.rhw = 1.0f;
            record.u0 = u0;
            record.v0 = v0;
            record.u1 = u1;
            record.v1 = v1;
            record.ColorBits = color;
            ScreenQuadAppendRecord(record);
        }
    }
}

// ---------------------------------------------------------------------------
// FontString
// ---------------------------------------------------------------------------

// Retail: 0x004144b0
void FontString::Construct()
{
    m_Text = nullptr;
    m_Capacity = 0;
    m_MaxLines = 0x7fff;
    m_ChildAlloc = (unsigned char)(reinterpret_cast<uintptr_t>(this) >> 24);
    m_ChildBegin = nullptr;
    m_ChildEnd = nullptr;
    m_ChildCap = nullptr;
    FontIface = nullptr;
    m_ExtentW = 0;
    m_ExtentH = 0;
    m_LayoutGen = 0;
    m_ScaleKey = 0x7fff;
    m_MultiLine = 0;
}

// Retail: 0x004144f0
void FontString::ClearContents()
{
    // Does NOT free the child vector buffer or clear m_ExtentW/H.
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
            if (it->Child != nullptr)
            {
                ReleaseChildSlot(*it);
            }
            ++it;
        }
        m_ChildEnd = m_ChildBegin;
    }
    m_LayoutGen = 0;
}

// vector<child slot>::_Destroy. The slots themselves are not cleared.
// Retail: 0x00445dc0
void FontStringChildSlotsDestroy(FontStringChildSlot* first, FontStringChildSlot* last)
{
    FontStringChildSlot* it = first;
    for (; it != last; ++it)
    {
        if (it->Child == nullptr)
            continue;
        it->Child->Release();
    }
}

// Retail: 0x00445d70
void FontString::ChildVectorDestroy()
{
    FontStringChildSlotsDestroy(m_ChildBegin, m_ChildEnd);
    operator delete[](m_ChildBegin);
    m_ChildBegin = nullptr;
    m_ChildEnd = nullptr;
    m_ChildCap = nullptr;
}

// ClearContents, then ChildVectorDestroy and the text buffer freed.
// Retail: 0x00444e50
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

// Retail: 0x004ea670
void FontString::SetFont(IFont* font)
{
    // The size is re-read each pass; no null test on the child, no look at the kind byte.
    if (FontIface == font)
        return;
    FontIface = font;
    for (unsigned index = 0;
         m_ChildBegin != nullptr &&
         index < static_cast<unsigned>(m_ChildEnd - m_ChildBegin);
         ++index)
    {
        m_ChildBegin[index].Child->BindFont(FontIface);
    }
    m_LayoutGen = 0;
}

// Retail: 0x00415860
void FontString::SetText(wchar_t const* text)
{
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

    // A non-empty old text is freed, then the child vector is erased whole
    // (erase(begin, end)). No null test on begin -- an empty vector's begin == end.
    if (this->m_Text != nullptr && this->m_Text[0] != L'\0')
    {
        FreeWide(this->m_Text);
        this->m_Text = nullptr;
        m_Capacity = 0;
        FontStringChildSlot* it = m_ChildBegin;
        FontStringChildSlot* end = m_ChildEnd;
        while (it != end)
        {
            if (it->Child != nullptr)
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

// Retail: 0x004145d0
void FontString::SetScale(float worldSize, float viewDepth)
{
    // XScale and ZNear come from the Win3D scene camera. The original compares against double
    // 0.001; no float lies in [0.001, 0.001f), so the float compare is the same test.
    CSpaceCamera const* const cam = Win3DGetCamera();
    float depth = std::fabs(viewDepth);
    if (depth < 0.001f)
    {
        depth = 1.0f;
    }
    double const term =
        ((double)cam->XScale / (double)cam->ZNear) *
        ((double)cam->ZNear / (double)depth) *
        (double)worldSize +
        0.5;
    int const key = (int)std::floor(term);
    if (key != m_ScaleKey)
    {
        m_ScaleKey = key;
        m_LayoutGen = 0;
    }
}

// The child at index of the requested kind, created when missing. Returns the element; its
// callers go through its virtual functions.
// Retail: 0x00414640
CFontStringElement* FontString::EnsureChild(unsigned index, unsigned char kind)
{
    CFontStringElement* result = nullptr;
    bool reuse = false;

    if (m_ChildBegin != nullptr && index < (unsigned)(m_ChildEnd - m_ChildBegin))
    {
        FontStringChildSlot& slot = m_ChildBegin[index];
        if (slot.Kind == kind)
        {
            result = slot.Child;
            reuse = result != nullptr;
        }
        else
        {
            // No null test.
            slot.Child->Release();
            slot.Child = nullptr;
        }
    }

    if (!reuse)
    {
        if (kind != 0)
            result = new CNumberStringChild();
        else
            result = new CFontStringChild();
        result->BindFont(FontIface);
    }

    // The size is re-read. The kind byte of a replaced child of the other kind stays as it was.
    if (m_ChildBegin != nullptr && index < (unsigned)(m_ChildEnd - m_ChildBegin))
    {
        m_ChildBegin[index].Child = result;
        return result;
    }

    // Otherwise one slot is appended at the END whatever index is; after the temporary and the
    // final Release (no null test) the vector keeps the single reference the constructor gave.
    {
        FontStringChildTemp temp(result, kind);
        InsertChildrenAtEnd(1, temp.Slot);
    }
    result->Release();
    return result;
}

// Retail: 0x004155c0
void FontString::Rebuild()
{
    // Without text or font the extents are left as they are.
    m_LayoutGen = g_FontLayoutGeneration;

    wchar_t const* text = this->m_Text;
    if (text == nullptr || text[0] == L'\0' || FontIface == nullptr)
    {
        return;
    }

    int lineCount = 0;

    if (m_MultiLine != 0)
    {
        // 0x400 {line, capacity} elements; m_MaxLines capped unsigned; the width is m_ScaleKey
        // read unsigned.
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
        FontStringWordWrap(FontIface, text, wrapWidth, linePtrs, lineCaps, &lineCount,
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

        // All 0x400 lines freed.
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
        // IFont::ProbeString: anything that fits gives one line with the whole text.
        if (FontIface->ProbeString(m_ScaleKey, text, -1) > 0)
        {
            lineCount = 1;
            EnsureChild(0, 0)->SetText(this->m_Text);
        }
    }

    // The child vector resized to the line count. The {0, 0} value is a stack temporary.
    {
        FontStringChildTemp emptySlot(nullptr, 0);
        unsigned const wanted = (unsigned)lineCount;
        unsigned const used = (m_ChildBegin == nullptr)
                                  ? 0
                                  : (unsigned)(m_ChildEnd - m_ChildBegin);
        if (used < wanted)
        {
            InsertChildrenAtEnd(wanted - used, emptySlot.Slot);
        }
        else if (m_ChildBegin != nullptr && wanted < used)
        {
            // Each surplus slot released.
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
        m_ChildBegin[i].Child->GetSize(size);
        if ((unsigned)m_ExtentW < (unsigned)size[0])
        {
            m_ExtentW = size[0];
        }
        m_ExtentH += size[1];
    }
}

// Retail: 0x00414570
int* FontString::GetExtent(int* outWH)
{
    // No null test of outWH.
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        Rebuild();
    }
    outWH[0] = m_ExtentW;
    outWH[1] = m_ExtentH;
    return outWH;
}

// Retail: 0x004145a0
int FontString::ChildCount()
{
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

// The child's size, the box alignment, then the child's Paint with a local origin.
// Retail: 0x004142f0
void FontStringDrawOrigin::DrawChildAligned(CFontStringElement* child, float drawCtx,
                                             float drawArg) const
{
    int size[2] = {0, 0};
    child->GetSize(size);

    FontStringDrawOrigin local;
    // Centring reads the width unsigned, right alignment signed.
    unsigned const horizontalMode = HorizontalAlign;
    if (horizontalMode == FONT_ALIGN_CENTER)
    {
        double const span =
            (double)Scale - (double)(unsigned)size[0];
        local.x = (float)(span * 0.5 + (double)x);
    }
    else if (horizontalMode == FONT_ALIGN_END)
    {
        local.x = (float)((double)Scale +
                                     (double)x -
                                     (double)size[0]);
    }
    else
    {
        local.x = x;
    }
    unsigned const verticalMode = VerticalAlign;
    if (verticalMode == FONT_ALIGN_CENTER)
    {
        double const span =
            (double)Height - (double)(unsigned)size[1];
        local.y = (float)(span * 0.5 + (double)y);
    }
    else if (verticalMode == FONT_ALIGN_END)
    {
        local.y = (float)((double)Height +
                                     (double)y -
                                     (double)size[1]);
    }
    else
    {
        local.y = y;
    }
    // The local origin's Scale / Height take the bits of the integer {w, h} pair unconverted;
    // the child paints read only x and y.
    BitCopy(local.Scale, size[0]);
    BitCopy(local.Height, size[1]);
    local.HorizontalAlign = FONT_ALIGN_START;
    local.VerticalAlign = FONT_ALIGN_START;

    child->Paint(&local, drawCtx, drawArg);
}

// Retail: 0x004143c0
void FontStringDrawOrigin::DrawChildren(FontString* self, float drawCtx, float drawArg)
{
    if (self == nullptr)
    {
        return;
    }
    float const savedX = x;
    float const savedY = y;

    // The truncated width is the wrap key.
    int const scaleKey = (int)Scale;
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
        CFontStringElement* const child = self->m_ChildBegin[i].Child;
        if (child == nullptr)
        {
            continue;
        }
        // Line i sits at y + h * i, the product read unsigned.
        int size[2] = {0, 0};
        child->GetSize(size);
        unsigned const lineOffset = (unsigned)(size[1] * i);
        x = savedX;
        y = (float)((double)lineOffset + (double)savedY);
        DrawChildAligned(child, drawCtx, drawArg);
    }
}

// Retail: 0x004159a0
void FontString::SetNumberText(char const* format)
{
    // Only a non-empty wide text is dropped (with the children).
    if (m_Text != nullptr && m_Text[0] != L'\0')
    {
        FreeWide(m_Text);
        m_Text = nullptr;
        m_Capacity = 0;
        for (FontStringChildSlot* it = m_ChildBegin; it != m_ChildEnd; ++it)
        {
            if (it->Child != nullptr)
            {
                ReleaseChildSlot(*it);
            }
        }
        m_ChildEnd = m_ChildBegin;
        m_LayoutGen = 0;
    }
    // EnsureChild with kind 1, whose result gets Printf -- a function only a NumberString has.
    // The element is a NumberString whenever this is reached: a stale kind byte 1 over a
    // CFontStringChild needs the CFontStringChild children of a non-empty text (Rebuild builds
    // none for an empty one) to outlive that text, and every path that empties it (SetText,
    // SetNumberText, ClearContents) releases the children first.
    CNumberStringChild* const child = static_cast<CNumberStringChild*>(EnsureChild(0, 1));
    child->Printf(format);
    // Widest width (unsigned) and summed height; the children are not null-checked.
    m_ExtentW = 0;
    m_ExtentH = 0;
    for (unsigned index = 0;
         m_ChildBegin != nullptr &&
         index < (unsigned)(m_ChildEnd - m_ChildBegin);
         ++index)
    {
        int size[2] = {0, 0};
        m_ChildBegin[index].Child->GetSize(size);
        if ((unsigned)size[0] > (unsigned)m_ExtentW)
        {
            m_ExtentW = size[0];
        }
        m_ExtentH += size[1];
    }
}

// ---------------------------------------------------------------------------
// CNumberStringChild
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{

// The glyph text and its capacity (wcslen + 1 = 17). The original builds the pair at startup
// and nothing else writes it, so here it is a constant.
wchar_t const g_NumberGlyphText[] = L"-.0123456789MK%/";
unsigned const NUMBER_GLYPH_TEXT_CAPACITY = 17;

// The byte -> glyph index map Printf builds on first use: zeroed, then
// map["-.0123456789MK%/"[i]] = i for i < 0x11 (the NUL included, so map[0] = 16). Any other byte
// maps to 0, the '-' glyph.
unsigned char g_NumberGlyphMap[0x100];
unsigned char g_NumberGlyphMapBuilt = 0;
char const g_NumberGlyphChars[] = "-.0123456789MK%/";

// A null source clears a non-empty string; otherwise len (-1: wcslen) characters are copied
// after growing the buffer to len + 1 (realloc, or malloc with the first character zeroed), and
// [len] = 0.
// Retail: 0x00413df0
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

// A stale grid goes back to the pool, an empty one is rasterised (Rasterize with the argument).
// The generation is not stamped here.
// Retail: 0x004152e0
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

// Helpers local to this file.
namespace
{

// The glyph CFontStringChild of a face: a new CFontStringChild, the face key, AssignText with
// the glyph text (so 17 characters, capacity 18), then EnsurePages; a grid that is still empty
// releases the CFontStringChild again.
void NumberFaceCreateGlyph(NumberFace* face)
{
    CFontStringChild* const glyph = new CFontStringChild();
    face->Glyph = glyph;
    glyph->BindFont(face->FontKey);
    glyph->AssignText(g_NumberGlyphText, NUMBER_GLYPH_TEXT_CAPACITY);
    if (glyph->EnsurePages(0) == nullptr)
    {
        glyph->Release();
        face->Glyph = nullptr;
    }
}

// The advance / texture table of a face from its glyph CFontStringChild and its first page:
// IFont::GetCharWidths over the glyph text with the text's capacity (18) as the count. The
// original writes the widths straight into Advance and lets those past the 17th run on into UV,
// which the loop then overwrites field by field; here they go into a buffer of the capacity and
// the first 17 are kept, which leaves the face identical.
void NumberFaceBuildTable(NumberFace* face, CFontStringChild* glyph, FontAtlasPage* page)
{
    IFont* const font = glyph->GetFont();
    wchar_t const* const text = glyph->GetText();
    std::vector<int> widths(glyph->GetCapacity() > 17 ? glyph->GetCapacity() : 17, 0);
    font->GetCharWidths(text, (int)glyph->GetCapacity(), widths.data());
    for (unsigned index = 0; index < 17 && index < glyph->GetCapacity(); ++index)
    {
        face->Advance[index] = widths[index];
    }

    // UsedH read unsigned, PageH signed; kept in double for the loop.
    double const vRatio = (double)page->UsedH /
                          (double)(int)page->PageH;
    float previous = 0.0f;
    float sum = 0.0f;
    for (unsigned index = 0; index < 17; ++index)
    {
        sum = (float)((double)face->Advance[index] +
                                 (double)sum);
        face->UV[index].v0 = 0.0f;
        float const u1 =
            (float)((double)sum / (double)page->PageW);
        face->UV[index].u0 = previous;
        face->UV[index].u1 = u1;
        face->UV[index].v1 = (float)vRatio;
        previous = u1;
    }
}

} // namespace

// Rebuild the advance / texture table when the face's generation is stale.
// Retail: 0x00414070
void NumberFace::Rebuild()
{
    if (LayoutGen == g_FontLayoutGeneration)
    {
        return;
    }
    if (this->Glyph == nullptr)
    {
        NumberFaceCreateGlyph(this);
    }
    CFontStringChild* const currentGlyph = this->Glyph;
    if (currentGlyph == nullptr)
    {
        return;
    }
    // The generation is stamped before the pages are looked at.
    LayoutGen = g_FontLayoutGeneration;
    FontAtlasPage* const page = currentGlyph->EnsurePages(0);
    if (page == nullptr)
    {
        return;
    }
    NumberFaceBuildTable(this, currentGlyph, page);
}

// vector<char>::insert at the end: with no spare capacity a new buffer of size + max(1, size)
// (1 for an empty vector), the old bytes copied, the old buffer freed; else in place.
// Retail: 0x00418890
void CNumberStringChild::AppendGlyph(unsigned char glyph)
{
    unsigned const spare = (unsigned)(m_GlyphEnd - m_GlyphLast);
    if (spare < 1)
    {
        unsigned const size = m_GlyphFirst == nullptr
                                  ? 0
                                  : (unsigned)(m_GlyphLast - m_GlyphFirst);
        unsigned grow = 1;
        if (m_GlyphFirst != nullptr && size > 1)
        {
            grow = size;
        }
        unsigned const newCapacity = size + grow;
        unsigned char* const newFirst = static_cast<unsigned char*>(::operator new(newCapacity));
        unsigned char* out = newFirst;
        for (unsigned char* in = m_GlyphFirst; in != m_GlyphLast; ++in)
        {
            *out = *in;
            ++out;
        }
        *out = glyph;
        ::operator delete(m_GlyphFirst);
        m_GlyphFirst = newFirst;
        m_GlyphLast = newFirst + size + 1;
        m_GlyphEnd = newFirst + newCapacity;
        return;
    }
    *m_GlyphLast = glyph;
    ++m_GlyphLast;
}

// Helpers local to this file.
namespace
{

// ARGB assembled for the paint quads: alpha given, then bytes 0, 1, 2 of source from high to
// low -- the red and blue bytes of a D3DCOLOR trade places.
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
    // AssignWideCount on a free-standing {Text, Capacity} head (CPageCharacterSelectSingle's
    // ShowDetails, and CNNEditControl's copies of the text before each change).
    AssignWideCount(Text, Capacity, source, len);
}

void CFontStringChild::AssignText(wchar_t const* source, unsigned len)
{
    AssignWideCount(m_Text, m_Capacity, source, len);
}

// Retail: 0x00414d10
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
    // The original leaves the allocator byte as it finds it on the stack; here it starts at
    // zero. Then SetShadow(1), called virtually.
    SetShadow(1);
}

// Retail: 0x004154f0
CNumberStringChild::~CNumberStringChild()
{
    // The face first, then the glyph vector.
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

// Retail: 0x00414f70
int CNumberStringChild::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x00414f80
int CNumberStringChild::Release()
{
    int const remaining = --m_RefCount;
    if (remaining < 1)
    {
        delete this;
    }
    return remaining;
}

// Retail: 0x00414fb0
void CNumberStringChild::BindFont(IFont* font)
{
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
    // m_LayoutGen is zeroed on every change, face or not.
    m_LayoutGen = 0;
}

// Retail: 0x00415070
IFont* CNumberStringChild::GetFont() const
{
    return m_Font;
}

// Retail: 0x00415080
wchar_t const* CNumberStringChild::GetText() const
{
    return L"";
}

// Retail: 0x0053e4a0
void CNumberStringChild::SetText(wchar_t const* text)
{
    (void)text;
}

// Retail: 0x00415090
int* CNumberStringChild::GetSize(int* outWH)
{
    if (m_LayoutGen != g_FontLayoutGeneration)
    {
        m_LayoutGen = g_FontLayoutGeneration;
        m_Width = 0;
        m_Height = 0;
        if (m_FaceCache == nullptr)
        {
            m_FaceCache = NumberFaceGetOrCreate(m_Font);
        }
        NumberFace* const face = m_FaceCache;
        if (face != nullptr)
        {
            if (face->Glyph == nullptr)
            {
                NumberFaceCreateGlyph(face);
            }
            CFontStringChild* const glyph = face->Glyph;
            if (glyph != nullptr)
            {
                int glyphSize[2] = {0, 0};
                glyph->GetSize(glyphSize);
                m_Height = glyphSize[1];
                // A face gone stale meanwhile gets its table rebuilt first (the steps of
                // NumberFace::Rebuild).
                for (unsigned char* it = m_GlyphFirst; it != m_GlyphLast; ++it)
                {
                    unsigned const index = *it;
                    if (face->LayoutGen != g_FontLayoutGeneration)
                    {
                        if (face->Glyph == nullptr)
                        {
                            NumberFaceCreateGlyph(face);
                        }
                        CFontStringChild* const current = face->Glyph;
                        if (current != nullptr)
                        {
                            face->LayoutGen = g_FontLayoutGeneration;
                            FontAtlasPage* const page = current->EnsurePages(0);
                            if (page != nullptr)
                            {
                                NumberFaceBuildTable(face, current, page);
                            }
                        }
                    }
                    m_Width += face->Advance[index];
                }
            }
        }
    }
    outWH[0] = m_Width;
    outWH[1] = m_Height;
    return outWH;
}

// Retail: 0x004154c0
void CNumberStringChild::SetColor(unsigned const* argb)
{
    m_Color = *argb;
    SetShadow(1);
}

// Retail: 0x004154e0
void CNumberStringChild::SetShadow(unsigned char value)
{
    m_Shadow = value;
}

// Retail: 0x00414f00
void CNumberStringChild::FormatFloat(float value, int decimals, char suffix)
{
    char format[0xc];
    _snprintf(format, 10, "%%.%df%c", decimals, (int)suffix);
    Printf(format, (double)value);
}

// Retail: 0x00414f50
void CNumberStringChild::FormatInt(int value, char suffix)
{
    // The suffix is sign-extended.
    Printf("%d%c", value, (int)suffix);
}

// Retail: 0x00414db0
void CNumberStringChild::Printf(char const* format, ...)
{
    // _vsnprintf into a 0x20-byte local, with one more byte kept for a NUL. The original has no
    // such byte: when the output does not fit it gets -1 and an unterminated buffer, reserves
    // new(0) with the end one before the start, and reads past the buffer -- memory corruption
    // that no caller reaches (their formats are a number and a suffix).
    char buffer[0x21];
    va_list args;
    va_start(args, format);
    int const count = MsvcrtNumericVsnprintf(buffer, 0x20, format, args);
    va_end(args);
    buffer[0x20] = '\0';

    // reserve(count); the old bytes are copied one by one.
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

    // The original indexes the map with the byte sign-extended, so a byte >= 0x80 would read
    // the 0x80 bytes before the map; here it is zero-extended. vsnprintf of the callers' formats
    // only yields ASCII.
    for (char const* it = buffer; *it != '\0'; ++it)
    {
        AppendGlyph(g_NumberGlyphMap[(unsigned char)(*it)]);
    }

    m_LayoutGen = 0;
}

// Retail: 0x004137a0
void CNumberStringChild::Paint(void* origin, float drawCtx, float drawArg)
{
    // Only the origin is read; the two trailing arguments are not.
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
    if (face->Glyph == nullptr)
    {
        NumberFaceCreateGlyph(face);
    }
    CFontStringChild* const glyph = face->Glyph;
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

    ScreenQuadSetMaterialKey(FontAtlasMaterialKey());
    // The shadow offset / pixel scale -- 2 above an 800-wide surface (signed), else 1.
    int const scaleInt = (int)g_RenderSurfaceWidth > 0x320 ? 2 : 1;
    float const scale = (float)scaleInt;
    // The half-pixel offset is a double.
    FontStringDrawOrigin const* const org = static_cast<FontStringDrawOrigin const*>(origin);
    float const x0 = (float)(std::floor((double)org->x) - 0.5);
    float const y0 = (float)(std::floor((double)org->y) - 0.5);
    // The records below carry their own UVs, so the frame's four rect words are zero (the
    // original leaves them unset).
    unsigned long frame[5] = {(unsigned long)reinterpret_cast<uintptr_t>(page->Texture),
                              0ul, 0ul, 0ul, 0ul};
    ScreenQuadBeginBatchFrame(frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true);
    if (face->LayoutGen != g_FontLayoutGeneration)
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
    float clipV0 = face->UV[0].v0;
    float clipU1 = 1.0f;
    float clipV1 = face->UV[0].v1;
    int const screenW = (int)g_RenderSurfaceWidth;
    int const screenH = (int)g_RenderSurfaceHeight;
    // y first.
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
        // NumberFace::Rebuild on a stale face, before and after the advance read.
        if (face->LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const advance = (float)face->Advance[index];
        if (face->LayoutGen != g_FontLayoutGeneration)
        {
            face->Rebuild();
        }
        float const glyphX0 = penX;
        penX = (float)((double)advance + penX);
        NumberGlyphUV const& uv = face->UV[index];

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
                record.z = 1.0f;
                record.rhw = 1.0f;
                record.u0 = shadowU0;
                record.v0 = clipV0;
                record.u1 = shadowU1;
                record.v1 = clipV1;
                record.ColorBits = color;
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
        record.z = 1.0f;
        record.rhw = 1.0f;
        record.u0 = uv.u0;
        record.v0 = clipV0;
        record.u1 = uv.u1;
        record.v1 = clipV1;
        record.ColorBits = color;
        ScreenQuadAppendRecord(record);
    }
}

// Retail: 0x00413710
NumberFace* NumberFaceGetOrCreate(IFont* fontKey)
{
    if (fontKey == nullptr)
    {
        return nullptr;
    }
    // Insert (key, null) or land on the existing node.
    NumberFace*& slot =
        g_NumberFaceMap
            .insert(std::map<unsigned, NumberFace*>::value_type(
                (unsigned)reinterpret_cast<uintptr_t>(fontKey), nullptr))
            .first->second;
    if (slot != nullptr)
    {
        ++slot->RefCount;
        return slot;
    }
    // Only Glyph, LayoutGen, FontKey and RefCount are written. A failed allocation stores null
    // into the node.
    NumberFace* face = new (std::nothrow) NumberFace;
    if (face != nullptr)
    {
        face->Glyph = nullptr;
        face->LayoutGen = 0;
        face->FontKey = fontKey;
        face->RefCount = 1;
    }
    slot = face;
    return face;
}

void NumberFaceRelease(NumberFace* face)
{
    // The sequence CNumberStringChild::BindFont and its destructor share. The node is looked up
    // before the count drops. Callers test the face first.
    std::map<unsigned, NumberFace*>::iterator found =
        g_NumberFaceMap.find((unsigned)reinterpret_cast<uintptr_t>(face->FontKey));
    int const remaining = --face->RefCount;
    if (remaining <= 0)
    {
        if (face->Glyph != nullptr)
        {
            face->Glyph->Release();
            face->Glyph = nullptr;
        }
        face->LayoutGen = 0;
        delete face;
    }
    if (found != g_NumberFaceMap.end() && remaining <= 0)
    {
        g_NumberFaceMap.erase(found);
    }
}

void NumberFaceResetAll()
{
    std::map<unsigned, NumberFace*>::iterator it = g_NumberFaceMap.begin();
    for (; it != g_NumberFaceMap.end(); ++it)
    {
        NumberFace* const face = it->second;
        if (face == nullptr)
        {
            continue;
        }
        if (face->Glyph != nullptr)
        {
            face->Glyph->Release();
            face->Glyph = nullptr;
        }
        face->LayoutGen = 0;
    }
}
