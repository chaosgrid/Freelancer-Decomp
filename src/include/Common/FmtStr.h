// FmtStr, the formatted string of every localized text, and its flat form FmtStrFlat /
// FmtValFlat with the size helpers.
//
// Retail: Common.dll, class FmtStr.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

#include <cstddef>

// ============================================================================
// FmtStr — formatted string with embedded values (linked-list of Val nodes).
//
// Besides the head and the mad-lib id, an FmtStr keeps one counter per value kind: every
// Append* post-increments its own counter and stamps the old value into the new node's Flags,
// which is how the formatter later binds each value to its placeholder.
//
// Exported member by member: the original exports exactly the members marked below and no
// default constructor, yet every owner default-constructs FmtStr inline (e.g. the
// MissionVendorProperties constructor zeroes the head, the mad-lib id and the counters in
// place). So the default constructor below is inline and unexported.
// ============================================================================
struct FmtStr
{
    struct NavMarker;

    // Node in the FmtStr linked list. The original exports no default constructor for it
    // (only the (tag, data, flags), (void const*), (void const*, int&) and copy constructors).
    struct COMMON_API Val
    {
        Val* Next;          // next node (or null)
        // The payload; which member is live depends on TypeTag.
        union
        {
            FmtStr* Subtree;    // TAG_FMT_STR: owned nested FmtStr (new / delete)
            NavMarker* Marker;  // TAG_NAV_MARKER: owned block (operator new / operator delete)
            // Every other tag: the id or number itself; also the raw payload the tag-blind
            // copies move.
            unsigned int Value;
        };
        unsigned short TypeTag; // a ValTag
        unsigned char Flags;

        Val(unsigned short inType, void* inData, unsigned char inFlags);
        // Build from a serialized Val (InitFromVoid), optionally reporting the bytes consumed.
        // Exported retail overloads; no port caller.
        Val(void const* src, int& outConsumed);
        explicit Val(void const* src);
        // The copy constructor forwards to operator=, which deep-copies the TAG_FMT_STR and
        // TAG_NAV_MARKER payloads; an implicit memberwise copy would double-own them.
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
        // Private in the original. Also called by FmtStr::AppendVoid and FmtStr::Unflatten,
        // so FmtStr is a friend.
        friend struct FmtStr;
        int InitFromVoid(const void* src);
    };

    // The 0x14-byte payload AppendNavMarker copies into a node (TAG_NAV_MARKER). The fields:
    // Freelancer.exe's waypoint reader (NNNavMapUpdate.cpp) takes SystemID as the star system
    // and Position as the position; Content's type 5 / 6 objectives (MissionObjective.cpp) load
    // and save Field04 as a signed int.
    struct NavMarker
    {
        union
        {
            unsigned int Data[5];
            struct
            {
                unsigned int SystemID;
                int Field04;
                Vector Position;
            };
        };
    };

    // Val::TypeTag: the kind of value a node holds. The letters are the ASCII codes of the
    // Append* that stamps them; every tag but TAG_FMT_STR and TAG_NAV_MARKER keeps the id or
    // number itself in Val::Value.
    enum ValTag
    {
        TAG_FMT_STR = 0x21,       // '!' AppendFmtStr: Val::Subtree, an owned nested FmtStr
        TAG_NAV_MARKER = 0x4E,    // 'N' AppendNavMarker: Val::Marker, an owned NavMarker
        TAG_SYSTEM = 0x53,       // 'S' AppendSystem
        TAG_BASE = 0x42,         // 'B' AppendBase
        TAG_STRING = 0x73,       // 's' AppendString (an IDS id)
        TAG_GOOD = 0x47,         // 'G' AppendGood
        TAG_INT = 0x64,          // 'd' AppendInt
        TAG_REP_INSTANCE = 0x52,  // 'R' AppendRepInstance
        TAG_REP_GROUP = 0x46,     // 'F' AppendRepGroup
        TAG_ZONE_ID = 0x5A,       // 'Z' AppendZoneID
        TAG_SPACE_OBJ_ID = 0x4F,   // 'O' AppendSpaceobjID
        TAG_INSTALLATION = 0x49, // 'I' AppendInstallation
        TAG_LOOT = 0x4C          // 'L' AppendLoot
    };
    // Which counter (index into m_ValueIndex) each Append* uses. Only KIND_UNUSED0D is never
    // stamped by an exported Append*.
    enum ValueKind
    {
        KIND_NAV_MARKER = 0,
        KIND_SYSTEM = 1,
        KIND_BASE = 2,
        KIND_STRING = 3,
        KIND_GOOD = 4,
        KIND_UNUSED0D = 5,
        KIND_INT = 6,
        KIND_REP_INSTANCE = 7,
        KIND_REP_GROUP = 8,
        KIND_ZONE_ID = 9,
        KIND_SPACE_OBJ_ID = 10,
        KIND_FMT_STR = 11,        // AppendFmtStr

        KIND_INSTALLATION = 12,
        KIND_LOOT = 13,
        KIND_COUNT = 14
    };

private:
    Val* m_Head;                          // head of linked list (or nullptr)
    unsigned int m_MadLibID;              // set by BeginMadLib / the (id, list) constructor
    unsigned char m_ValueIndex[KIND_COUNT];// per-kind running index, stamped into Val::Flags

public:
    Val* GetHead() const { return m_Head; }
    unsigned int GetMadLibID() const { return m_MadLibID; }

    // Inline and unexported (see the struct note); zeroes what the original's inlined default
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

    // Destroy, then the fields of the inline default construction zeroed: how the original
    // reuses an FmtStr, written out at each use (e.g. Act_SetTitle). Inline and unexported like
    // the default constructor.
    void Reset()
    {
        Destroy();
        m_Head = nullptr;
        m_MadLibID = 0;
        for (int index = 0; index < KIND_COUNT; ++index)
        {
            m_ValueIndex[index] = 0;
        }
    }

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

    // The size of this entry in the mission-log block PlayerData::SendMissionLog sends
    // (CharacterFile.cpp).
    int MissionLogEntrySize() const;

    // The first Val whose TypeTag equals code and whose Flags (the per-kind running index)
    // equals index, or null (freelancer's MiscUtil.cpp).
    Val const* FindVal(unsigned char index, unsigned short code) const;
    // Writes at most destChars wide characters (terminator included) into dest and returns the
    // number written, terminator excluded (freelancer's MiscUtil.cpp). retail: sprintf
    int Sprintf(wchar_t* dest, int destChars) const;

private:
    // The body operator= and the (id, list) constructor share: frees this chain,
    // then deep-copies src node by node (FmtStr.cpp).
    void CopyChain(Val const* src);

    // The tail link every Append* inlines: the last node's next, or m_Head (FmtStr.cpp).
    void LinkTail(Val* node);
    // The simple Append* bodies: a malloc'd node stamped with the kind's counter, linked at
    // the tail (FmtStr.cpp).
    void AppendValueNode(unsigned short tag, unsigned int value, ValueKind kind);
};
static_assert(sizeof(FmtStr::NavMarker) == 0x14, "FmtStr::NavMarker must be 0x14");
static_assert(offsetof(FmtStr::NavMarker, Field04) == 0x04, "FmtStr::NavMarker::Field04 offset");
static_assert(offsetof(FmtStr::NavMarker, Position) == 0x08, "FmtStr::NavMarker::Position offset");

// The wire form FmtStr::Flatten writes and FmtStr::Unflatten reads: this 6-byte header, then
// NodeCount packed FmtValFlat records.
#pragma pack(push, 1)
struct FmtStrFlat
{
    unsigned int MadLibID;     // +0x00
    unsigned short NodeCount;  // +0x04; the records follow at +0x06
};

// One node of the wire form (Val::Flatten, Val::InitFromVoid): a 3-byte header and the
// payload TypeTag selects. TAG_FMT_STR: the nested FmtStr's own wire form (Val::Flatten writes its header and the children after it); TAG_NAV_MARKER: the 0x14-byte
// block (0x17 bytes in all); every other tag: the dword value (7 bytes in all).
struct FmtValFlat
{
    unsigned short TypeTag;  // +0x00
    unsigned char Flags;     // +0x02
    union
    {
        FmtStrFlat Subtree;       // +0x03 TAG_FMT_STR
        FmtStr::NavMarker Marker;  // +0x03 TAG_NAV_MARKER
        unsigned int Value;        // +0x03 every other tag
    };
};
#pragma pack(pop)
static_assert(offsetof(FmtStrFlat, NodeCount) == 0x04, "FFmtStrFlat::NodeCount offset");
static_assert(sizeof(FmtStrFlat) == 0x06, "FFmtStrFlat size");
static_assert(offsetof(FmtValFlat, Flags) == 0x02, "FFmtValFlat::Flags offset");
static_assert(offsetof(FmtValFlat, Value) == 0x03, "FFmtValFlat::Value offset");
static_assert(sizeof(FmtValFlat) == 0x17, "FFmtValFlat size (the TagNavMarker record)");

// Port-only: the bytes FmtStr::Unflatten takes from the wire form at data, or 0 when it would
// read past size bytes or nest deeper than FMT_STR_FLAT_MAX_DEPTH levels. The original Unflatten
// never looks at its size argument. The walk follows Val::InitFromVoid: the 6-byte header, then
// per node a 3-byte header and 4 bytes, the 0x14-byte block (TAG_NAV_MARKER) or a nested wire
// form (TAG_FMT_STR). The work is linear in size: every accepted node takes at least 7 bytes.
// Stock content nests one level (the random-mission offer text, CRmOfferText::Build).
const unsigned int FMT_STR_FLAT_MAX_DEPTH = 16;

inline unsigned int FmtStrFlatSizeAt(unsigned char const* data, unsigned int size,
                                     unsigned int depth)
{
    if (size < sizeof(FmtStrFlat))
        return 0;
    unsigned short const nodeCount = reinterpret_cast<FmtStrFlat const*>(data)->NodeCount;
    unsigned int used = sizeof(FmtStrFlat);
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        if (size - used < 3)
            return 0;
        unsigned short const tag = reinterpret_cast<FmtValFlat const*>(data + used)->TypeTag;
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
