// Text and rich display lists of Common.dll: FmtStr, Rect, the TextRenderContext and DeviceTRC
// renderers, the RDL node classes, RenderDisplayList, StyleCollection and the binary and XML RDL
// readers and writers.
//
// FmtStr is the formatted string (with its nav-marker and style runs) that the game uses for every
// localized text. See Common\RichDisplayList.cpp in retail.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "common_exports.h"
#include "math3d.h" // Vector (FmtStr::NavMarker::Position)

// Common.dll TEXT / RDL / geometry cluster.

#include <windows.h>
#include <cstddef>
#include <list>
#include <map>
#include <string>

// Forward declarations
class CTextRenderContext;
class CDeviceTRC;

// Retail's global enum TextJustify. Enumerator names are the port's. Values from the RDLX
// "JUST" tag handler (FUN_0632b020): the "loc" attribute maps 'C'/'c' to 1, 'R'/'r' to 2,
// anything else to 0. (Freelancer.exe 0x0045ef96 builds a JustifyNode with value 1.)
enum TextJustify
{
    TEXT_JUSTIFY_LEFT = 0,
    TEXT_JUSTIFY_CENTER = 1,
    TEXT_JUSTIFY_RIGHT = 2,
    TEXT_JUSTIFY_PATH = 3   // unconfirmed guess
};

// ??0ClipNode@@QAE@ABUtagRECT@@@Z takes a Win32 RECT. Declared rather than included so the
// header stays free of windows.h.
struct tagRECT;
class RenderDisplayList;

// ============================================================================
// Rect — plain struct, 4 ints: left, top, width, height. Size 0x10.
// ============================================================================
struct COMMON_API Rect
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    Rect& operator=(Rect const&) = default;

    int m_Left;       // +0x00
    int m_Top;        // +0x04
    int m_Width;      // +0x08
    int m_Height;     // +0x0C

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
static_assert(sizeof(Rect) == 0x10, "Rect must be 0x10");

// RVA 0xBE320. Fields all equal, or both rects "null" (Width == 0 or Height == 0).
COMMON_API bool operator==(Rect const& a, Rect const& b);

// RVA 0xBE390. Retail quirk kept: not !(A==B) -- its "non-empty" check tests Width > 0 &&
// Height > 0 (signed), where operator== tests != 0 (see common_rect.cpp).
COMMON_API bool operator!=(Rect const& a, Rect const& b);

// ============================================================================
// ViewRect -- the same rectangle as edges instead of extents. 4 ints, size 0x10.
// Retail manglings say struct for both (?Rect_to_ViewRect@@YA?AUViewRect@@ABURect@@@Z).
// ============================================================================
struct ViewRect
{
    int left;       // +0x00
    int top;        // +0x04
    int right;      // +0x08  inclusive: Left + Width - 1
    int bottom;     // +0x0C  inclusive: Top + Height - 1
};
static_assert(sizeof(ViewRect) == 0x10, "ViewRect must be 0x10");

// 0631e5f0 / 0631e620. Extents <-> inclusive edges; both are pure arithmetic.
COMMON_API ViewRect __cdecl RectToViewRect(Rect const& in);  // retail: Rect_to_ViewRect
COMMON_API Rect __cdecl ViewRectToRect(ViewRect const& in);  // retail: ViewRect_to_Rect
COMMON_API tagRECT __cdecl RectToRECT(Rect const& in);  // retail: Rect_to_RECT
COMMON_API Rect __cdecl RECTToRect(tagRECT const& in);  // retail: RECT_to_Rect
COMMON_API Rect __cdecl RectIntersect(Rect const& a, Rect const& b);  // retail: rect_intersect
COMMON_API Rect __cdecl RectUnion(Rect const& a, Rect const& b);  // retail: rect_union

// The mission-log blob PackMissionLogData writes: this 8-byte header, then Count flattened
// FmtStrs (ExtractMissionLogData reads one; Freelancer.exe's StoryStarLoadHistory,
// FUN_004ba430, reads Count and walks the records from +8). Retail struct name not recovered.
struct MissionLogDataHeader
{
    int type;   // +0x00 -- PackMissionLogData's Type (0 no record, 1 one FmtStr)
    int count;  // +0x04 -- the number of FmtStrs that follow
};
static_assert(offsetof(MissionLogDataHeader, count) == 0x04, "FMissionLogDataHeader::Count offset");
static_assert(sizeof(MissionLogDataHeader) == 0x08, "FMissionLogDataHeader size");

struct FmtStr;
COMMON_API void __cdecl AppendMissionLogData(FmtStr const* fmt, unsigned char*& buffer, int& offset, int maxSize);
COMMON_API void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining);
COMMON_API int __cdecl PackMissionLogData(int type, FmtStr const* fmt, unsigned char* buffer, int maxSize);

class CTextRenderContext;
class RenderDisplayList;
// 0x06326600 -- the RDLX layout / line-breaking pass: walks Rdl's node list (a deque of list
// frames, as retail), measuring, splitting, wrapping, justifying and positioning each line into
// OutRdl, with a single-line "truncate with an ellipsis" mode gated by bSingleLine. The edge-case
// trim when the ellipsis itself does not fit and the meaning of the return value are judgment
// calls (see common_renderdisplaylist.cpp).
COMMON_API bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap);
// retail: lex_compare
COMMON_API int __cdecl LexCompare(RenderDisplayList const& a, RenderDisplayList const& b, bool caseSensitive);

// ============================================================================
// FmtStr — formatted string with embedded values (linked-list of Val nodes).
// Each node is 0xC: {next*, data_or_subtree, type_tag(ushort)+flags(uchar)}.
//
// Size 0x18, not 0x04. Retail's ??0FmtStr@@QAE@IPBUVal@0@@Z (0630e2d0) zeroes the head, the
// mad-lib id at +0x04 and fourteen bytes at +0x08..+0x15, and ??4FmtStr@@QAEABU0@ABU0@@Z
// (0630dda0) copies exactly those fields one at a time. The fourteen bytes are one counter per
// value kind: every append_* post-increments its own counter and stamps the OLD value into the
// new node's Flags, which is how the formatter later binds each value to its placeholder.
//
// Exported member by member: retail exports exactly the members marked below and no default
// constructor (nor its closure), yet every owner default-constructs FmtStr inline (e.g.
// MissionVendorProperties' ctor zeroes Head, MadLibId and the counters in place). So the
// default ctor below is inline and unexported.
// ============================================================================
struct FmtStr
{
    struct NavMarker;

    // Node in the FmtStr linked list. Size 0xC. Retail exports no default constructor for it
    // (only the (tag, data, flags), (void const*), (void const*, int&) and copy constructors).
    struct COMMON_API Val
    {
        Val* m_Next;          // +0x00  next node (or 0)
        // +0x04  the payload; which member is live depends on TypeTag.
        union
        {
            FmtStr* subtree;    // 0x21: owned nested FmtStr (new / delete)
            NavMarker* marker;  // 0x4E: owned 0x14-byte block (operator new / operator delete)
            unsigned int value; // every other tag: the id or number itself; also the raw slot
                                // dword the tag-blind copies move
        };
        unsigned short m_TypeTag; // +0x08  0x21=nested FmtStr, 0x4e=data block, etc.
        unsigned char m_Flags;    // +0x0A

        Val(unsigned short inType, void* inData, unsigned char inFlags);
        // Build from a serialized Val (InitFromVoid), optionally reporting the bytes consumed.
        // Exported retail overloads; no port caller.
        Val(void const* src, int& outConsumed);
        explicit Val(void const* src);
        // Retail's copy ctor forwards to operator=, which deep-copies TypeTag 0x21/0x4E; an
        // implicit memberwise copy would double-own the nested subtree or data block.
        Val(const Val& other);
        ~Val();

        // Retail returns a const reference.
        Val const& operator=(const Val& other);
        bool operator==(const Val& other) const;

        static void* operator new(size_t size);
        static void operator delete(void* ptr);

        unsigned int Flatten(void* dest, unsigned int maxSize) const;  // retail: flatten
        unsigned int GetFlattenedSize() const;  // retail: get_flattened_size

    private:
        // Private in retail. Also called by FmtStr::append_void and FmtStr::unflatten, so
        // FmtStr is a friend.
        friend struct FmtStr;
        int InitFromVoid(const void* src);
    };

    // The 0x14-byte payload append_nav_marker copies into a node (tag 0x4E). Retail names it
    // FmtStr::NavMarker (?append_nav_marker@FmtStr@@QAEXABUNavMarker@1@@Z) and moves it with a
    // 5-dword REP MOVSD. The fields: Freelancer.exe's waypoint reader (the FUN_004c4ff0 caller
    // in nn_navmap_update.cpp) takes +0x00 as the star system and +0x08 as the position;
    // Content's type 5 / 6 objectives (MissionObject.cpp) load and save +0x04 as a signed int.
    struct NavMarker
    {
        union
        {
            unsigned int data[5];
            struct
            {
                unsigned int systemID;  // +0x00
                int field04;            // +0x04
                Vector position;        // +0x08
            };
        };
    };

    // Val::TypeTag: the kind of value a node holds. The letters are the ASCII codes of the
    // append_* that stamps them (FUN_0630d8e0 .. FUN_0630dd50); every tag but TAG_FMT_STR and
    // TAG_NAV_MARKER keeps the id or number itself in Val::Value.
    enum ValTag
    {
        TAG_FMT_STR = 0x21,       // '!' append_fmt_str: Val::Subtree, an owned nested FmtStr
        TAG_NAV_MARKER = 0x4E,    // 'N' append_nav_marker: Val::Marker, an owned 0x14-byte block
        TAG_SYSTEM = 0x53,       // 'S' append_system
        TAG_BASE = 0x42,         // 'B' append_base
        TAG_STRING = 0x73,       // 's' append_string (an IDS id)
        TAG_GOOD = 0x47,         // 'G' append_good
        TAG_INT = 0x64,          // 'd' append_int
        TAG_REP_INSTANCE = 0x52,  // 'R' append_rep_instance
        TAG_REP_GROUP = 0x46,     // 'F' append_rep_group
        TAG_ZONE_ID = 0x5A,       // 'Z' append_zone_id
        TAG_SPACE_OBJ_ID = 0x4F,   // 'O' append_spaceobj_id
        TAG_INSTALLATION = 0x49, // 'I' append_installation
        TAG_LOOT = 0x4C          // 'L' append_loot
    };
    // Which counter each append_* uses; the value is the byte offset minus 0x08. Only
    // KIND_UNUSED0D (+0x0D) is never stamped by an exported append_*.
    enum ValueKind
    {
        KIND_NAV_MARKER = 0,      // +0x08
        KIND_SYSTEM = 1,         // +0x09
        KIND_BASE = 2,           // +0x0A
        KIND_STRING = 3,         // +0x0B
        KIND_GOOD = 4,           // +0x0C
        KIND_UNUSED0D = 5,       // +0x0D
        KIND_INT = 6,            // +0x0E
        KIND_REP_INSTANCE = 7,    // +0x0F
        KIND_REP_GROUP = 8,       // +0x10
        KIND_ZONE_ID = 9,         // +0x11
        KIND_SPACE_OBJ_ID = 10,    // +0x12
        KIND_FMT_STR = 11,        // +0x13  append_fmt_str

        KIND_INSTALLATION = 12,  // +0x14
        KIND_LOOT = 13,          // +0x15
        KIND_COUNT = 14
    };

    Val* m_Head;                          // +0x00  head of linked list (or nullptr)
    unsigned int m_MadLibID;              // +0x04  set by begin_mad_lib / the (id, list) ctor
    unsigned char m_ValueIndex[KIND_COUNT];// +0x08  per-kind running index, stamped into Val::Flags

    // Inline and unexported (see the struct note); zeroes what retail's inlined default
    // construction zeroes.
    FmtStr()
        : m_Head(nullptr), m_MadLibID(0)
    {
        for (int index = 0; index < KIND_COUNT; ++index)
        {
            m_ValueIndex[index] = 0;
        }
    }
    COMMON_API FmtStr(const FmtStr& other);
    COMMON_API FmtStr(unsigned int inMadLibID, const Val* valueList);
    COMMON_API ~FmtStr();

    COMMON_API const FmtStr& operator=(const FmtStr& other);
    COMMON_API bool operator==(const FmtStr& other) const;

    COMMON_API void Destroy();  // retail: destroy

    // 06309b30 (folded with a pile of other one-line setters) / 062a8920 (an empty function).
    COMMON_API void BeginMadLib(unsigned int id);  // retail: begin_mad_lib
    COMMON_API void EndMadLib();  // retail: end_mad_lib

    // Takes ownership of an already-built node.
    COMMON_API void Append(Val* node);  // retail: append
    COMMON_API void AppendFmtStr(const FmtStr& other);  // retail: append_fmt_str
    COMMON_API void AppendNavMarker(const NavMarker& marker);  // retail: append_nav_marker
    COMMON_API int AppendVoid(void* data);  // retail: append_void

    COMMON_API void AppendBase(const unsigned int& id);  // retail: append_base
    COMMON_API void AppendGood(const unsigned int& id);  // retail: append_good
    COMMON_API void AppendInstallation(int id);  // retail: append_installation
    COMMON_API void AppendInt(unsigned int value);  // retail: append_int
    COMMON_API void AppendLoot(int id);  // retail: append_loot
    COMMON_API void AppendRepGroup(const unsigned int& id);  // retail: append_rep_group
    COMMON_API void AppendRepInstance(const int& id);  // retail: append_rep_instance
    COMMON_API void AppendSpaceobjID(const unsigned int& id);  // retail: append_spaceobj_id
    COMMON_API void AppendString(unsigned int id);  // retail: append_string
    COMMON_API void AppendSystem(const unsigned int& id);  // retail: append_system
    COMMON_API void AppendZoneID(const unsigned int& id);  // retail: append_zone_id

    COMMON_API int Flatten(void* dest, unsigned int maxSize) const;  // retail: flatten
    COMMON_API int Unflatten(void* src, unsigned int size);  // retail: unflatten

    // Server.dll FUN_06d50850: the size of this entry in the mission-log block
    // PlayerData::SendMissionLog sends (server_characterfile.cpp).
    int MissionLogEntrySize() const;

    // freelancer.exe FUN_0041c940 (RET 8): the first Val whose m_TypeTag equals code and whose
    // m_Flags (the per-kind running index) equals index, or null (freelancer's misc_util.cpp).
    Val const* FindVal(unsigned char index, unsigned short code) const;
    // freelancer.exe FUN_0041c970 (RET 8; retail's FmtStr::sprintf): writes at most destChars
    // wide characters (terminator included) into dest and returns the number written,
    // terminator excluded (freelancer's misc_util.cpp).
    int Sprintf(wchar_t* dest, int destChars) const;

private:
    // FUN_0630de20, the body operator= and the (id, list) constructor share: frees this chain,
    // then deep-copies src node by node (common_fmtstr.cpp).
    void CopyChain(Val const* src);
};
static_assert(sizeof(FmtStr) == 0x18, "FmtStr must be 0x18");
static_assert(sizeof(FmtStr::Val) == 0x0C, "FmtStr::Val must be 0x0C");
static_assert(sizeof(FmtStr::NavMarker) == 0x14, "FmtStr::NavMarker must be 0x14");
static_assert(offsetof(FmtStr::NavMarker, field04) == 0x04, "FmtStr::NavMarker::Field04 offset");
static_assert(offsetof(FmtStr::NavMarker, position) == 0x08, "FmtStr::NavMarker::Position offset");
static_assert(offsetof(FmtStr, m_MadLibID) == 0x04, "FmtStr mad-lib id at +0x04");
static_assert(offsetof(FmtStr, m_ValueIndex) == 0x08, "FmtStr counters at +0x08");

// The wire form FmtStr::flatten (FUN_0630df60) writes and FmtStr::unflatten (FUN_0630e010)
// reads: this 6-byte header, then NodeCount packed FmtValFlat records.
#pragma pack(push, 1)
struct FmtStrFlat
{
    unsigned int madLibID;     // +0x00
    unsigned short nodeCount;  // +0x04; the records follow at +0x06
};

// One node of the wire form (Val::flatten FUN_0630d460, Val::InitFromVoid FUN_0630d5a0): a
// 3-byte header and the payload TypeTag selects. TAG_FMT_STR: the nested FmtStr's own wire form
// (Val::flatten writes its header and the children after it); TAG_NAV_MARKER: the 0x14-byte
// block (0x17 bytes in all); every other tag: the dword value (7 bytes in all).
struct FmtValFlat
{
    unsigned short typeTag;  // +0x00
    unsigned char flags;     // +0x02
    union
    {
        FmtStrFlat subtree;       // +0x03 TAG_FMT_STR
        FmtStr::NavMarker marker;  // +0x03 TAG_NAV_MARKER
        unsigned int value;        // +0x03 every other tag
    };
};
#pragma pack(pop)
static_assert(offsetof(FmtStrFlat, nodeCount) == 0x04, "FFmtStrFlat::NodeCount offset");
static_assert(sizeof(FmtStrFlat) == 0x06, "FFmtStrFlat size");
static_assert(offsetof(FmtValFlat, flags) == 0x02, "FFmtValFlat::Flags offset");
static_assert(offsetof(FmtValFlat, value) == 0x03, "FFmtValFlat::Value offset");
static_assert(sizeof(FmtValFlat) == 0x17, "FFmtValFlat size (the TagNavMarker record)");

// Port-only: the bytes FmtStr::unflatten (FUN_0630e010) takes from the wire form at Data, or 0
// when it would read past Size bytes or nest deeper than FMT_STR_FLAT_MAX_DEPTH levels. Retail's
// unflatten never looks at its size argument. The walk follows Val::InitFromVoid
// (FUN_0630d5a0): the 6-byte header, then per node a 3-byte header and 4 bytes, the 0x14-byte
// block (TAG_NAV_MARKER) or a nested wire form (TAG_FMT_STR). The work is linear in Size: every
// accepted node takes at least 7 bytes. Stock content nests one level (the random-mission
// offer text, FRmOfferText::Build).
const unsigned int FMT_STR_FLAT_MAX_DEPTH = 16;

inline unsigned int FmtStrFlatSizeAt(unsigned char const* data, unsigned int size,
                                     unsigned int depth)
{
    if (size < sizeof(FmtStrFlat))
        return 0;
    unsigned short const nodeCount = reinterpret_cast<FmtStrFlat const*>(data)->nodeCount;
    unsigned int used = sizeof(FmtStrFlat);
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        if (size - used < 3)
            return 0;
        unsigned short const tag = reinterpret_cast<FmtValFlat const*>(data + used)->typeTag;
        unsigned int nodeSize = 7;
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            nodeSize = sizeof(FmtValFlat);
        }
        else if (tag == FmtStr::TAG_FMT_STR)
        {
            if (depth == 0)
                return 0;
            unsigned int const nested =
                FmtStrFlatSizeAt(data + used + 3, size - used - 3, depth - 1);
            if (nested == 0)
                return 0;
            nodeSize = nested + 3;
        }
        if (nodeSize > size - used)
            return 0;
        used += nodeSize;
    }
    return used;
}

inline unsigned int FmtStrFlatSize(void const* data, unsigned int size)
{
    return FmtStrFlatSizeAt(static_cast<unsigned char const*>(data), size, FMT_STR_FLAT_MAX_DEPTH);
}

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

// LineParser32 and TextFile32 (INI infrastructure) are declared in common_ini.h and
// ported in common_textfile.cpp.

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
        // common_textrender.cpp.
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
    // .rdata:063a4608); nothing of it is exported, so it is defined in common_textrender.cpp.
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

// ============================================================================
// RDLNode hierarchy — Render Display List nodes.
// Base class RDLNode has vtable + minimal data.
// All derived nodes share the same base vtable initially, then overwrite.
// ============================================================================

class CNullNode;
class CTRANode;
class CTextNode;
class CTextPtrNode;
class CAttribStackNode;
class CImageNode;
class CPositionNode;
class CParagraphNode;
class CJustifyNode;
class CClipNode;
class CStyleNode;
class CRDLRefNode;

// Base node. Size 0x04 (vtable only).
class COMMON_API CRDLNode  // retail: RDLNode
{
public:
    virtual ~CRDLNode();

    CRDLNode();
    CRDLNode(const CRDLNode& other);

    // Virtual interface (slots from vtable analysis)
    virtual CRDLNode* Clone() const = 0;
    virtual void Execute(CTextRenderContext& ctx, bool draw) = 0;
    // Pure in RDLNode. Every concrete node exports its own override; all but RDLRefNode's
    // (0x06329b70, forwards to its referenced list) are the ICF-folded `RET 4` at 0x062ed730.
    virtual void Update(float dt) = 0;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const = 0;
    virtual void GetElementSize(int& outSize) const = 0;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const = 0;
    // vtable +0x18. SplitFlags bit 0 set splits exactly at the last character that fits;
    // clear (the only value LayoutRichText passes) first scans back to a word boundary
    // (shared split helper FUN_06328f20). Other bits' meaning is unknown.
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const = 0;

    // Retail's node-type query: 24 virtual conversion operators, one non-const/const pair per
    // concrete node class (exported, ordinals 917-940). The base bodies are one ICF-folded
    // `return null` (0x06325390); each subclass overrides its own pair with the ICF-folded
    // `return this` (0x06261260). RDLNode's vtable (.rdata:063a3e54) is 32 slots: 8 ordinary
    // virtuals, then these 24 from +0x20, in the order declared (TextNode +0x20, TRANode +0x28,
    // ... AttribStackNode +0x78; the non-const operator is the even slot).
    virtual operator CTextNode*();
    virtual operator const CTextNode*() const;
    virtual operator CTRANode*();
    virtual operator const CTRANode*() const;
    virtual operator CPositionNode*();
    virtual operator const CPositionNode*() const;
    virtual operator CParagraphNode*();
    virtual operator const CParagraphNode*() const;
    virtual operator CJustifyNode*();
    virtual operator const CJustifyNode*() const;
    virtual operator CClipNode*();
    virtual operator const CClipNode*() const;
    virtual operator CStyleNode*();
    virtual operator const CStyleNode*() const;
    virtual operator CNullNode*();
    virtual operator const CNullNode*() const;
    virtual operator CRDLRefNode*();
    virtual operator const CRDLRefNode*() const;
    virtual operator CTextPtrNode*();
    virtual operator const CTextPtrNode*() const;
    virtual operator CImageNode*();
    virtual operator const CImageNode*() const;
    virtual operator CAttribStackNode*();
    virtual operator const CAttribStackNode*() const;

protected:
    // Note: MSVC implicitly adds vtable pointer at +0x00 (4 bytes).
    // RDLNode has no additional data members beyond the vtable.
};
static_assert(sizeof(CRDLNode) == 0x04, "RDLNode must be 0x04");

// NullNode — empty/no-op node. Size 0x04.
class COMMON_API CNullNode : public CRDLNode  // retail: NullNode
{
public:
    CNullNode();
    CNullNode(const CNullNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CNullNode*() override;
    virtual operator const CNullNode*() const override;
};
static_assert(sizeof(CNullNode) == 0x04, "CNullNode must be 0x04");

// TRANode — text render attributes node. Size 0x14.
class COMMON_API CTRANode : public CRDLNode  // retail: TRANode
{
public:
    CTRANode();
    CTRANode(const TextRenderAttributes& inAttrs, unsigned int inMask, unsigned int inDefaultMask);
    CTRANode(const CTRANode& other);

    CTRANode& operator=(const CTRANode& other);

    // retail: set_attributes
    void SetAttributes(const TextRenderAttributes& inAttrs, unsigned int inMask);

    // Retail accessors, all non-const (QAE), each ICF-folded:
    // retail: get_attributes
    const TextRenderAttributes& GetAttributes(); // 0x0632e7a0  LEA EAX,[ECX+0x4]
    unsigned int GetMask();                      // 0x0629fb90  MOV EAX,[ECX+0xC]; retail: get_mask
    void SetMask(unsigned int inMask);           // 0x06332f40  MOV [ECX+0xC],arg; retail: set_mask
    // retail: get_default_mask
    unsigned int GetDefaultMask();              // 0x06263a70  MOV EAX,[ECX+0x10]
    // retail: set_default_mask
    void SetDefaultMask(unsigned int inMask);   // 0x06332f50  MOV [ECX+0x10],arg

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTRANode*() override;
    virtual operator const CTRANode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    TextRenderAttributes m_Attrs; // +0x04
    unsigned int m_Unused08;      // +0x08  no ctor writes it and nothing reads it
                                //        (retail leaves garbage; the port zeroes it)
    unsigned int m_Mask;          // +0x0C
    unsigned int m_DefaultMask;   // +0x10
};
static_assert(sizeof(CTRANode) == 0x14, "CTRANode must be 0x14");

// TextNode — owns a wide string. Retail: vtable + one VC6 basic_string<unsigned short> at +0x04
// = 0x14 bytes. The port holds a std::wstring, so the size differs.
class COMMON_API CTextNode : public CRDLNode  // retail: TextNode
{
public:
    CTextNode();
    CTextNode(const CTextNode& other);
    // Len < 0 means "the whole string" in both constructors, set_text overloads and the
    // basic_string append_text; the pointer forms measure with wcslen.
    CTextNode(const std::wstring& inText, int len);   // 0x06328770
    CTextNode(const wchar_t* inText, int len);        // 0x063288e0
    ~CTextNode();

    CTextNode& operator=(const CTextNode& other);

    void SetText(const std::wstring& inText, int len);    // 0x06328a40; retail: set_text
    void SetText(const wchar_t* inText, int len);         // 0x06328ba0; retail: set_text
    void AppendText(const wchar_t* inText, int len);      // 0x06328c60; retail: append_text
    void AppendText(const std::wstring& inText, int len); // 0x06328d30; retail: append_text
    // 0x0632e7a0.
    const std::wstring& GetText() const;  // retail: get_text

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextNode*() override;
    virtual operator const CTextNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    std::wstring m_Text;          // +0x04
};

// TextPtrNode — references external text (no ownership). Size 0x0C.
class COMMON_API CTextPtrNode : public CRDLNode  // retail: TextPtrNode
{
public:
    CTextPtrNode();
    CTextPtrNode(const CTextPtrNode& other);
    CTextPtrNode(const wchar_t* text, int len);

    void SetText(const wchar_t* text, int len);  // retail: set_text
    // 0x062d1ad0 / 0x062a66a0; both const.
    const wchar_t* GetText() const;  // retail: get_text
    int GetTextLength() const;  // retail: get_text_length

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextPtrNode*() override;
    virtual operator const CTextPtrNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    // 0x0C bytes: Clone (.text:06329470) allocates operator new(0xc).
    const wchar_t* m_TextPtr;        // +0x04
    int m_TextLen;                   // +0x08  signed: the ctor tests it with JGE (06329334)
};
static_assert(sizeof(CTextPtrNode) == 0x0C, "CTextPtrNode must be 0x0C");

// AttribStackNode — pushes/pops attribute state. Size 0x08.
class COMMON_API CAttribStackNode : public CRDLNode  // retail: AttribStackNode
{
public:
    // Retail Execute() only special-cases 0 (push) and 1 (pop). The field also holds 2
    // (clear) and the default ctor's inert 3, which stay unnamed (hence the fixed int type).
    enum Op : int { OP_PUSH = 0, OP_POP = 1 };

    CAttribStackNode();
    explicit CAttribStackNode(Op op);
    CAttribStackNode(const CAttribStackNode& other);

    CAttribStackNode& operator=(const CAttribStackNode& other);

    // 0x062d1ad0 / 0x06309b30 (ICF-folded); non-const.
    Op GetOperation();  // retail: get_operation
    void SetOperation(Op op);  // retail: set_operation

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CAttribStackNode*() override;
    virtual operator const CAttribStackNode*() const override;

private:
    Op m_Operation;               // +0x04
};
static_assert(sizeof(CAttribStackNode) == 0x08, "CAttribStackNode must be 0x08");

// ImageNode — displays an image. Size 0x08.
class COMMON_API CImageNode : public CRDLNode  // retail: ImageNode
{
public:
    CImageNode();
    CImageNode(const CImageNode& other);
    // 063295f0: the node holds a pointer to the image, not an id.
    explicit CImageNode(CTextRenderContext::CTextImage const* img);
    virtual ~CImageNode();

    CImageNode& operator=(const CImageNode& other);

    // retail: get_image
    CTextRenderContext::CTextImage const* GetImage();          // 0x062d1ad0  MOV EAX,[ECX+0x4]
    // retail: set_image
    void SetImage(CTextRenderContext::CTextImage const* inImg); // 0x06309b30  MOV [ECX+0x4],arg

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CImageNode*() override;
    virtual operator const CImageNode*() const override;

private:
    CTextRenderContext::CTextImage const* m_Img;  // +0x04
};
static_assert(sizeof(CImageNode) == 0x08, "CImageNode must be 0x08");

// PositionNode — sets cursor position. Size 0x10.
class COMMON_API CPositionNode : public CRDLNode  // retail: PositionNode
{
public:
    CPositionNode();
    CPositionNode(const CPositionNode& other);

    CPositionNode& operator=(const CPositionNode& other);

    // .text:06329720: two floats, stored raw.
    void SetPos(float h, float v);  // retail: set_pos
    // Retail accessors, all non-const (QAE):
    float GetPosH();              // 0x06261db0  FLD [ECX+0xC]; retail: get_pos_h
    float GetPosV();              // 0x06261da0  FLD [ECX+0x8]; retail: get_pos_v
    void SetPosH(float h);        // 0x06332f40  MOV [ECX+0xC],arg; retail: set_pos_h
    void SetPosV(float v);        // 0x0631d940  MOV [ECX+0x8],arg; retail: set_pos_v
    bool IsRelH();                // 0x06329740  MOV AL,[ECX+0x4]; retail: is_rel_h
    bool IsRelV();                // 0x06329750  MOV AL,[ECX+0x5]; retail: is_rel_v
    void SetRelH(bool rel);  // retail: set_rel_h
    void SetRelV(bool rel);  // retail: set_rel_v

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CPositionNode*() override;
    virtual operator const CPositionNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly
    friend class CBinaryRDLReader; // read_buffer (0x0632a560) writes the fields directly

private:
    // Retail layout (ctor .text:063296f0): two separate relative-flag bytes, then the
    // position as two floats, V before H.
    bool m_RelH;                 // +0x04
    bool m_RelV;                 // +0x05
    float m_PosV;                 // +0x08
    float m_PosH;                 // +0x0C
};
static_assert(sizeof(CPositionNode) == 0x10, "CPositionNode must be 0x10");

// ParagraphNode — paragraph break. Size 0x04.
class COMMON_API CParagraphNode : public CRDLNode  // retail: ParagraphNode
{
public:
    CParagraphNode();
    CParagraphNode(const CParagraphNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CParagraphNode*() override;
    virtual operator const CParagraphNode*() const override;
};
static_assert(sizeof(CParagraphNode) == 0x04, "CParagraphNode must be 0x04");

// JustifyNode — text justification. Size 0x08.
class COMMON_API CJustifyNode : public CRDLNode  // retail: JustifyNode
{
public:
    CJustifyNode(const CJustifyNode& other);
    // 063298d0. Retail has no default ctor; its exported default constructor closure
    // (06325af0: calls this with 0) is what a defaulted argument produces.
    explicit CJustifyNode(TextJustify mode = TEXT_JUSTIFY_LEFT);

    CJustifyNode& operator=(const CJustifyNode& other);

    // 0x062d1ad0 / 0x06309b30 (ICF-folded).
    TextJustify GetJustify();  // retail: get_justify
    void SetJustify(TextJustify mode);  // retail: set_justify

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CJustifyNode*() override;
    virtual operator const CJustifyNode*() const override;

private:
    TextJustify m_JustifyMode;    // +0x04
};
static_assert(sizeof(CJustifyNode) == 0x08, "CJustifyNode must be 0x08");

// ClipNode — clipping rectangle. Size 0x14.
class COMMON_API CClipNode : public CRDLNode  // retail: ClipNode
{
public:
    CClipNode();
    CClipNode(const CClipNode& other);
    // 06329940 -- copies the four RECT members into +0x04..+0x10 in order.
    explicit CClipNode(tagRECT const& rect);

    CClipNode& operator=(const CClipNode& other);

    // 06329970 -- retail takes a single RECT reference, not four ints.
    void SetRect(tagRECT const& rect);  // retail: set_rect
    // 0x0632e7a0: a reference to the RECT at +0x04. Non-const.
    const tagRECT& GetRect();  // retail: get_rect

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CClipNode*() override;
    virtual operator const CClipNode*() const override;

private:
    // One RECT (left/top/right/bottom at +0x04..+0x10): get_rect hands out its address.
    tagRECT m_ClipRect;           // +0x04
};
static_assert(sizeof(CClipNode) == 0x14, "CClipNode must be 0x14");

// StyleNode — references a style by ID. Size 0x08.
class COMMON_API CStyleNode : public CRDLNode  // retail: StyleNode
{
public:
    CStyleNode();
    CStyleNode(const CStyleNode& other);
    // 06329a10 -- stores the id as a WORD at +0x04.
    explicit CStyleNode(unsigned short id);

    CStyleNode& operator=(const CStyleNode& other);

    // 0x06329a30; non-const.
    unsigned short GetStyleID();  // retail: get_style_id
    void SetStyleID(unsigned short id);  // retail: set_style_id

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CStyleNode*() override;
    virtual operator const CStyleNode*() const override;

private:
    unsigned short m_StyleID;     // +0x04
    unsigned short m_Padding;     // +0x06
};
static_assert(sizeof(CStyleNode) == 0x08, "CStyleNode must be 0x08");

// RDLRefNode — references another RenderDisplayList. Size 0x08.
class COMMON_API CRDLRefNode : public CRDLNode  // retail: RDLRefNode
{
public:
    CRDLRefNode(RenderDisplayList& ref);
    CRDLRefNode(const CRDLRefNode& other);

    // 0x062d1ad0. The +0x04 member is a reference, which also deletes the implicit copy
    // assignment -- retail exports no operator= either.
    const RenderDisplayList& GetList();  // retail: get_list

    virtual void Update(float dt) override;

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CRDLRefNode*() override;
    virtual operator const CRDLRefNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    RenderDisplayList& m_List;    // +0x04
};
static_assert(sizeof(CRDLRefNode) == 0x08, "CRDLRefNode must be 0x08");

// ============================================================================
// RenderDisplayList — ordered list of RDLNode pointers. Size 0x0C.
// Linked list at +0x04 (each node 0xC: {prev*, next*, RDLNode*}).
// ============================================================================
// One cell of RenderDisplayList's node list (VC6 std::list<RDLNode*>::_Node, 0x0C bytes). The
// sentinel is a cell too; its Node is never read.
struct RdlListNode
{
    RdlListNode* next;         // +0x00
    RdlListNode* prev;         // +0x04
    CRDLNode* node;              // +0x08
};
static_assert(sizeof(RdlListNode) == 0x0C, "FRdlListNode must be 0x0C");

class COMMON_API RenderDisplayList
{
public:
    RenderDisplayList();
    RenderDisplayList(const RenderDisplayList& other);
    ~RenderDisplayList();

    RenderDisplayList& operator=(const RenderDisplayList& other);

    void Execute(CTextRenderContext& ctx, bool draw);  // retail: execute
    void Update(float dt);  // retail: update
    // retail: get_dimensions
    void GetDimensions(CTextRenderContext& ctx, float& outWidth, float& outHeight, float& outDepth);
    int GetElementCount() const;  // retail: get_element_count
    // retail: get_element_pos
    bool GetElementPos(CTextRenderContext& ctx, int index, float& outH, float& outV, float& outDepth);
    // 0x062a8920, an empty body in retail.
    void Optimize();  // retail: optimize

    // Data members accessible for cross-class iteration (RDLRefNode::Update etc.). Retail is a
    // VC6 std::list<RDLNode*>: allocator byte, head sentinel, size. List cells are 0x0C-byte
    // RdlListNode blocks; every module allocates them with malloc and frees them with free.
    unsigned char m_Allocator;    // +0x00  the list's allocator byte, never read
    RdlListNode* m_NodeList;     // +0x04  head sentinel (Next = first, Prev = last)
    int m_Count;                  // +0x08  element count
};
static_assert(sizeof(RenderDisplayList) == 0x0C, "RenderDisplayList must be 0x0C");

// ============================================================================
// StyleCollection -- static style registry. No instance data (all static members).
// Declared after RenderDisplayList because the registry stores the lists by value.
// ============================================================================
class COMMON_API StyleCollection
{
public:
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    StyleCollection& operator=(StyleCollection const&) = default;

    // Retail's registry value type; nothing of it is exported. 0x0C bytes and used exactly as
    // a RenderDisplayList (get_style returns it as one, set_style walks its list), so the
    // port models it as the list itself.
    class Style : public RenderDisplayList
    {
    public:
        // FUN_0632a2f0, set_style(Id, Attrs)'s body: erases every node and appends one
        // TRANode carrying attrs (common_renderdisplaylist.cpp).
        void ResetToAttributes(TextRenderAttributes const& attrs);
    };

    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const RenderDisplayList& rdl);
    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const TextRenderAttributes& attrs);
    static RenderDisplayList& __cdecl GetStyle(unsigned short id);  // retail: get_style
    // 0x062a8920, an empty body in retail: it never removes anything.
    static void __cdecl RemoveStyle(unsigned short id);  // retail: remove_style

protected:
    // .data:06401950, keyed by the 16-bit style id.
    static std::map<unsigned short, Style> s_Styles;  // retail: mStyles
};

// ============================================================================
// BinaryRDLReader / BinaryRDLWriter -- binary serialization for RDL (the chat wire format).
// Both are vtable-only (size 0x04), concrete, with no destructor: retail exports ctor, copy
// ctor and operator= for each, and neither vtable has a destructor slot.
//
// Stream = back-to-back records {int32 Type; uint32 Length; byte Payload[Length]}:
//   1 TRANode       Length 8: +0 Attrs.Packed, +4 mask (TRANode+0x0C)
//   2 Text          Length 2*n+2: n UTF-16 units and a terminating NUL
//                   (written from TextNode or TextPtrNode, read back as a TextNode)
//   4 PositionNode  Length 9: +0 byte flags (bit0 = +0x04 rel_h, bit1 = +0x05 rel_v),
//                   +1 float = PositionNode+0x08, +5 float = PositionNode+0x0C (unaligned)
//   5 ParagraphNode Length 0
//   6 StyleNode     Length 2: +0 uint16 style id
// An RDLRefNode is written as the records of the list it references, inline.
// ============================================================================
class COMMON_API CBinaryRDLReader  // retail: BinaryRDLReader
{
public:
    CBinaryRDLReader();
    CBinaryRDLReader(const CBinaryRDLReader& other);

    // vtable .rdata:063a4554, in declaration order.
    // 0x0632a560.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // 0x0632c0c0, a shared "return false" stub.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // 0x0632a8a0: concatenates the text of every Type 2 record. Retail never touches OutSize.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};
static_assert(sizeof(CBinaryRDLReader) == 0x04, "CBinaryRDLReader must be 0x04");

class COMMON_API CBinaryRDLWriter  // retail: BinaryRDLWriter
{
public:
    CBinaryRDLWriter();
    CBinaryRDLWriter(const CBinaryRDLWriter& other);

    // vtable .rdata:063a4564, in declaration order.
    // 0x0632a970. OutSize receives the bytes written -- on failure, the bytes of the records
    // that did fit. Server.dll hands it straight to IServerImpl::SubmitChat.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // 0x0632c0c0, a shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
static_assert(sizeof(CBinaryRDLWriter) == 0x04, "CBinaryRDLWriter must be 0x04");

// ============================================================================
// XMLReader / XMLWriter — XML serialization for RDL.
// Both are vtable-only (size 0x04).
// ============================================================================
class COMMON_API CXMLReader  // retail: XMLReader
{
public:
    CXMLReader();
    CXMLReader(const CXMLReader& other);
    // No destructor: vftable 063a4538 is {read_buffer, read_file, extract_text_from_buffer}.

    // 0xcac30. Same SAX wiring as read_file, but wraps (Buffer, Size) in a BSTR and calls
    // ISAXXMLReader::parse(VARIANT). A failed allocation of the BSTR copy or a failed
    // VariantClear throws through _com_issue_error, as retail does (0632ad40, 0632ad8f; retail
    // also at 0632ad09 when the _bstr_t wrapper cannot be allocated). See common_rdlio.cpp.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // 0xcbf80. Creates MSXML2's SAXXMLReader COM object, registers an ISAXContentHandler sink
    // (RdlxSaxContentHandler, common_rdlio.cpp), mbstowcs's Filename and calls parseURL.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // 0xcc0a0: concrete, always false.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};
static_assert(sizeof(CXMLReader) == 0x04, "CXMLReader must be 0x04");

class COMMON_API CXMLWriter  // retail: XMLWriter
{
public:
    CXMLWriter();
    CXMLWriter(const CXMLWriter& other);
    // No destructor: vftable 063a4548 is {write_buffer, write_file}.

    // 0xcc0b0: concrete, always false.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // .text:0632c0c0, the shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
static_assert(sizeof(CXMLWriter) == 0x04, "CXMLWriter must be 0x04");

// MetaList<GoodDesc> is the real MetaList<T> template (common_metalist.h).
