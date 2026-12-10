// The rich-text basics: TextJustify, Rect and ViewRect with their helpers, the mission-log
// data header, LayoutRichText and LexCompare.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Common/Exports.h"

#include <windows.h> // RECT
#include <cstddef>

// Forward declarations
class CTextRenderContext;
class CDeviceTRC;

// A global enum, as in the original. Enumerator names are the port's. Values from the RDLX
// "JUST" tag handler: the "loc" attribute maps 'C'/'c' to 1, 'R'/'r' to 2, anything else to 0.
enum TextJustify
{
    TEXT_JUSTIFY_LEFT = 0,
    TEXT_JUSTIFY_CENTER = 1,
    TEXT_JUSTIFY_RIGHT = 2,
    TEXT_JUSTIFY_PATH = 3   // the name is a guess
};

// CClipNode's constructor takes a Win32 RECT.
struct tagRECT;
class RenderDisplayList;

// ============================================================================
// Rect — plain struct, 4 ints: left, top, width, height.
// ============================================================================
struct COMMON_API Rect
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    Rect& operator=(Rect const&) = default;

    int Left;
    int Top;
    int RectWidth;
    int RectHeight;

    Rect();
    Rect(int inLeft, int inTop, int inWidth, int inHeight);

    void Clear();  // retail: clear
    void Init(int inLeft, int inTop, int inWidth, int inHeight);  // retail: init
    void InitFromLtrb(int inLeft, int inTop, int inRight, int inBottom);  // retail: init_from_ltrb

    int Rightmost() const;  // retail: rightmost
    int Bottommost() const;  // retail: bottommost
    int Area() const;  // retail: area
    bool Null() const;  // retail: null
    bool Nonnull() const;  // retail: nonnull

    int Leftmost() const;  // retail: leftmost
    int Topmost() const;  // retail: topmost
    int Width() const;  // retail: width
    int Height() const;  // retail: height

    void GetCenter(int* outX, int* outY) const;  // retail: get_center
    bool PointIsInside(int x, int y) const;  // retail: point_is_inside
};

// Fields all equal, or both rects "null" (Width == 0 or Height == 0).
COMMON_API bool operator==(Rect const& a, Rect const& b);

// As in the original, not !(a == b): its "non-empty" check tests Width > 0 && Height > 0
// (signed), where operator== tests != 0 (see Rect.cpp).
COMMON_API bool operator!=(Rect const& a, Rect const& b);

// ============================================================================
// ViewRect -- the same rectangle as edges instead of extents.
// ============================================================================
struct ViewRect
{
    int Left;
    int Top;
    int Right;      // inclusive: Left + Width - 1
    int Bottom;     // inclusive: Top + Height - 1
};

// Extents <-> inclusive edges; both are pure arithmetic.
COMMON_API ViewRect __cdecl RectToViewRect(Rect const& in);  // retail: Rect_to_ViewRect
COMMON_API Rect __cdecl ViewRectToRect(ViewRect const& in);  // retail: ViewRect_to_Rect
COMMON_API tagRECT __cdecl RectToRECT(Rect const& in);  // retail: Rect_to_RECT
COMMON_API Rect __cdecl RECTToRect(tagRECT const& in);  // retail: RECT_to_Rect
COMMON_API Rect __cdecl RectIntersect(Rect const& a, Rect const& b);  // retail: rect_intersect
COMMON_API Rect __cdecl RectUnion(Rect const& a, Rect const& b);  // retail: rect_union

// The mission-log blob PackMissionLogData writes: this 8-byte header, then Count flattened
// FmtStrs (ExtractMissionLogData reads one; Freelancer.exe's StoryStarLoadHistory reads Count
// and walks the records from +8). The original's name for the struct is not known.
struct MissionLogDataHeader
{
    int Type;   // +0x00 -- PackMissionLogData's Type (0 no record, 1 one FmtStr)
    int Count;  // +0x04 -- the number of FmtStrs that follow
};
static_assert(offsetof(MissionLogDataHeader, Count) == 0x04, "FMissionLogDataHeader::Count offset");
static_assert(sizeof(MissionLogDataHeader) == 0x08, "FMissionLogDataHeader size");

struct FmtStr;
COMMON_API void __cdecl AppendMissionLogData(FmtStr const* fmt, unsigned char*& buffer, int& offset, int maxSize);
COMMON_API void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining);
COMMON_API int __cdecl PackMissionLogData(int type, FmtStr const* fmt, unsigned char* buffer, int maxSize);

class CTextRenderContext;
class RenderDisplayList;
// The RDLX layout / line-breaking pass: walks rdl's node list (a deque of list frames, as in
// the original), measuring, splitting, wrapping, justifying and positioning each line into
// outRdl, with a single-line "truncate with an ellipsis" mode gated by singleLine. The edge-case
// trim when the ellipsis itself does not fit and the meaning of the return value are judgment
// calls (see RenderDisplayList.cpp).
COMMON_API bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap);
// retail: lex_compare
COMMON_API int __cdecl LexCompare(RenderDisplayList const& a, RenderDisplayList const& b, bool caseSensitive);
