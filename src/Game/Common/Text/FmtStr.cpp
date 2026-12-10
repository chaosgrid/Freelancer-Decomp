// FmtStr, the formatted string made of a string id and its values, FmtStr::Val, and the mission
// log pack helpers.
//
// A FmtStr holds a string resource id plus typed values (numbers, strings, nav markers) that fill
// the placeholders of the resource text; AppendMissionLogData, ExtractMissionLogData and
// PackMissionLogData serialise one into the mission log buffer. Declared in RichText.h.
//
// Retail: Common.dll.

#include "Common/FmtStr.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

void __cdecl AppendMissionLogData(FmtStr const* fmt, unsigned char*& buffer, int& offset, int maxSize)
{
    int result = fmt->Flatten(buffer, maxSize);
    offset += result;
    buffer += result;
}

void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining)
{
    // Port-only: the original passes a size of 0 to Unflatten, which reads on past remaining
    // when the entry there is longer. Here fmt is emptied (as Unflatten of nothing does) and
    // nothing moves when the entry does not fit in remaining or nests deeper than 16 levels.
    if (remaining <= 0 || FmtStrFlatSize(buffer, (unsigned int)remaining) == 0)
    {
        fmt->Unflatten(nullptr, 0);
        return;
    }
    int result = fmt->Unflatten(buffer, 0);
    remaining -= result;
    buffer += result;
}

int __cdecl PackMissionLogData(int type, FmtStr const* fmt, unsigned char* buffer, int maxSize)
{
    MissionLogDataHeader* const header = reinterpret_cast<MissionLogDataHeader*>(buffer);
    header->Type = type;
    if (type == 0)
    {
        header->Count = 0;
        return 8;
    }
    if (type == 1)
    {
        header->Count = 1;
        int result = fmt->Flatten(buffer + 8, maxSize);
        return result + 8;
    }
    return 8;
}

// ============================================================================
// FmtStr -- linked-list formatted string.
// ============================================================================

// Retail: 0x0630d570
FmtStr::Val::Val(unsigned short inType, void* inData, unsigned char inFlags)
{
    // The exported signature takes the payload as void*; the value is stored as-is, whatever
    // the tag.
    Next = nullptr;
    Value = (unsigned int)(std::uintptr_t)inData;
    TypeTag = inType;
    Flags = inFlags;
}

// Retail: 0x0630d660
FmtStr::Val::Val(void const* src, int& outConsumed)
{
    // From a serialized Val, reporting the bytes consumed.
    Next = nullptr;
    outConsumed = InitFromVoid(src);
}

// Retail: 0x0630d680
FmtStr::Val::Val(void const* src)
{
    Next = nullptr;
    InitFromVoid(src);
}

// Retail: 0x0630d6a0
FmtStr::Val::Val(const Val& other)
{
    // Forwards to operator=, which deep-copies the TAG_FMT_STR and TAG_NAV_MARKER payloads.
    *this = other;
}

// Retail: 0x0630d510
FmtStr::Val::~Val()
{
    // TAG_FMT_STR: delete each child, clear the subtree's head, delete the subtree.
    // TAG_NAV_MARKER: delete the block.
    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        if (Subtree != nullptr)
        {
            Val* child = Subtree->m_Head;
            while (child != nullptr)
            {
                Val* nextChild = child->Next;
                delete child;
                child = nextChild;
            }
            Subtree->m_Head = nullptr;
            // Retail calls operator delete directly; ~FmtStr on the emptied subtree does nothing.
            delete Subtree;
        }
    }
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // No null test, no store afterwards.
        delete Marker;
    }
}

// Retail: 0x0630d6c0
FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    // Next, TypeTag and Flags are copied shallowly; TAG_FMT_STR and TAG_NAV_MARKER payloads get
    // a fresh deep copy, as CopyChain does. No self-assignment guard, as in the original.
    Next = other.Next;
    Value = other.Value; // the raw payload dword, whatever the tag
    TypeTag = other.TypeTag;
    Flags = other.Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        // VC6 operator new returns null on failure (hence nothrow); a null subtree skips the
        // copy.
        FmtStr* const newSub = new (std::nothrow) FmtStr();
        if (newSub != nullptr)
            *newSub = *other.Subtree;
        Subtree = newSub;
    }
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // The new block is not null-tested, as retail.
        NavMarker* const newBlock = new (std::nothrow) NavMarker;
        *newBlock = *other.Marker;
        Marker = newBlock;
    }
    return *this;
}

// Helpers local to this file.
namespace
{
    // One nav-marker coordinate pair within the epsilon: the square of the difference stays
    // unrounded (x87) against 0.01f; NaN is unequal.
    bool NavCoordinateNear(float a, float b)
    {
        double const delta = (double)a - (double)b;
        double const diff = delta * delta;
        return diff <= 0.01f;
    }
} // namespace

// Retail: 0x0630d770
bool FmtStr::Val::operator==(const Val& other) const
{
    if (TypeTag != other.TypeTag)
    {
        return false;
    }
    if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // SystemID and Field04 compare as integers, the position x, y, z with a float
        // epsilon. Neither payload is null-tested.
        FmtStr::NavMarker const* const thisMarker = Marker;
        FmtStr::NavMarker const* const otherMarker = other.Marker;
        if (thisMarker->SystemID != otherMarker->SystemID || thisMarker->Field04 != otherMarker->Field04)
        {
            return false;
        }
        return NavCoordinateNear(thisMarker->Position.x, otherMarker->Position.x) &&
               NavCoordinateNear(thisMarker->Position.y, otherMarker->Position.y) &&
               NavCoordinateNear(thisMarker->Position.z, otherMarker->Position.z);
    }
    if (TypeTag != FmtStr::TAG_FMT_STR)
        return Value == other.Value;

    // m_MadLibID first, then both child lists. Neither subtree is null-tested.
    FmtStr const* thisSub = Subtree;
    FmtStr const* otherSub = other.Subtree;
    if (thisSub->m_MadLibID != otherSub->m_MadLibID)
    {
        return false;
    }
    Val* a = thisSub->m_Head;
    Val* b = otherSub->m_Head;
    while (a != nullptr && b != nullptr)
    {
        if (!(*a == *b))
        {
            return false;
        }
        a = a->Next;
        b = b->Next;
    }
    return a == nullptr && b == nullptr;
}

// Retail: 0x062fd560
void* FmtStr::Val::operator new(size_t size)
{
    return malloc(size);
}

// Retail: 0x062fd570
void FmtStr::Val::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x0630d5a0
int FmtStr::Val::InitFromVoid(const void* src)
{
    // Deserialize a Val from raw bytes.
    const FmtValFlat* rec = static_cast<const FmtValFlat*>(src);
    unsigned short tag = rec->TypeTag;
    TypeTag = tag;
    Flags = rec->Flags;

    if (tag == FmtStr::TAG_FMT_STR)
    {
        // A nested subtree: the bytes Unflatten consumed plus this node's 3-byte header.
        // A failed allocation is not tested: Unflatten runs on the null subtree and faults, as
        // in the original.
        FmtStr* sub = new (std::nothrow) FmtStr();
        Subtree = sub;
        int const consumed = sub->Unflatten((void*)&rec->Subtree, 0);
        return consumed + 3;
    }
    if (tag == FmtStr::TAG_NAV_MARKER)
    {
        // Data block: 5 dwords, filled with no null test.
        NavMarker* block = new (std::nothrow) NavMarker;
        const unsigned int* srcBlock = rec->Marker.Data;
        for (int i = 0; i < 5; i++)
        {
            block->Data[i] = srcBlock[i];
        }
        Marker = block;
        return 0x17;
    }
    // Simple value: 4 bytes
    Value = rec->Value;
    return 7;
}

// Retail: 0x0630d460
unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    // Serialize this node.
    unsigned char* p = static_cast<unsigned char*>(dest);
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->TypeTag = TypeTag;
    rec->Flags = Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        // A 9-byte header (tag, flags, the subtree's m_MadLibID, child count), then the children;
        // the result is the bytes written. The subtree is not null-tested.
        FmtStr const* sub = Subtree;
        rec->Subtree.MadLibID = sub->m_MadLibID;
        unsigned int nodeCount = 0;
        for (Val* v = sub->m_Head; v != nullptr; v = v->Next)
        {
            nodeCount++;
        }
        unsigned short childCount = (unsigned short)nodeCount;
        rec->Subtree.NodeCount = childCount;
        // Recursively flatten each child starting at p + 9
        unsigned char* cur = p + 9;
        unsigned int remaining = maxSize - 6;
        for (Val* v = sub->m_Head; v != nullptr; v = v->Next)
        {
            unsigned int written = v->Flatten(cur, remaining);
            cur += written;
            remaining -= written;
        }
        return (unsigned int)(cur - p);
    }
    if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // Copy 5 dwords from Data block
        unsigned int const* srcBlock = Marker->Data;
        unsigned int* destBlock = rec->Marker.Data;
        for (int i = 0; i < 5; i++)
        {
            destBlock[i] = srcBlock[i];
        }
        return 0x17;
    }
    // Simple value: 4 bytes
    rec->Value = Value;
    return 7;
}

// Retail: 0x06263a20
unsigned int FmtStr::Val::GetFlattenedSize() const
{
    if (TypeTag != FmtStr::TAG_FMT_STR)
    {
        if (TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            return 0x17;
        }
        return 7;
    }
    // A nested subtree, not null-tested.
    unsigned int total = 6;
    for (Val* v = Subtree->m_Head; v != nullptr; v = v->Next)
    {
        total += v->GetFlattenedSize();
    }
    return total + 3;
}

// The tail link every Append* inlines: walk to the last node and store the new one there,
// or into m_Head when the list is empty.
void FmtStr::LinkTail(Val* node)
{
    FmtStr::Val** link = &m_Head;
    while (*link != nullptr)
        link = &(*link)->Next;
    *link = node;
}

// The simple Append* bodies (AppendSystem ... AppendLoot): a malloc'd node;
// when that fails nothing happens (the counter does not move either). Otherwise Flags = the
// kind's counter (post-incremented), and the node goes to the tail.
void FmtStr::AppendValueNode(unsigned short tag, unsigned int value, ValueKind kind)
{
    unsigned char& counter = m_ValueIndex[kind];
    FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
    if (node == nullptr)
        return;
    node->Flags = counter;
    ++counter;
    node->Value = value;
    node->Next = nullptr;
    node->TypeTag = tag;
    LinkTail(node);
}

// Shared by operator= and the (id, list) constructor: free this chain, then copy src node by
// node. TAG_NAV_MARKER gets a fresh block filled without a null test, TAG_FMT_STR a new FmtStr
// (null on failure, else operator=); the source payload is not null-tested either. As in the
// original, a failed node malloc stores 0 into the current link, and the next node's link is
// then taken from that null node.
// Retail: 0x0630de20
void FmtStr::CopyChain(Val const* src)
{
    Destroy();
    FmtStr::Val** link = &m_Head;
    for (FmtStr::Val const* cur = src; cur != nullptr; cur = cur->Next)
    {
        FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
        if (node != nullptr)
        {
            node->Next = cur->Next;
            node->Value = cur->Value; // the raw payload slot, whatever the tag
            node->TypeTag = cur->TypeTag;
            node->Flags = cur->Flags;
            if (node->TypeTag == FmtStr::TAG_FMT_STR)
            {
                // A null subtree (VC6 new, hence nothrow) skips the copy.
                FmtStr* const sub = new (std::nothrow) FmtStr();
                if (sub != nullptr)
                    *sub = *cur->Subtree;
                node->Subtree = sub;
            }
            else if (node->TypeTag == FmtStr::TAG_NAV_MARKER)
            {
                // Filled without a null test.
                FmtStr::NavMarker* const block = new (std::nothrow) FmtStr::NavMarker;
                *block = *cur->Marker;
                node->Marker = block;
            }
        }
        *link = node;
        link = (node != nullptr) ? &node->Next : nullptr; // null after a failed malloc
    }
}

// FmtStr::FmtStr() is inline in FmtStr.h and not exported -- see the note on the struct.

// Retail: 0x0630e1f0
FmtStr::FmtStr(const FmtStr& other)
{
    // The original zeroes only the head pointer and then runs operator=, which copies the id
    // and all fourteen counters.
    m_Head = nullptr;
    m_MadLibID = 0;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    *this = other;
}

// Retail: 0x0630e2d0
FmtStr::FmtStr(unsigned int inMadLibID, const Val* valueList)
{
    // The mad-lib id and the head of a node chain to deep-copy.
    m_Head = nullptr;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    m_MadLibID = inMadLibID;
    CopyChain(valueList);
}

// Retail: 0x0630e210
FmtStr::~FmtStr()
{
    Destroy();
}

// Retail: 0x0630dda0
const FmtStr& FmtStr::operator=(const FmtStr& other)
{
    // The id, a deep copy of the chain, then all fourteen counters. Returns a const reference.
    // Port-only: the original has no self test (self-assignment frees the chain it is about to
    // copy); here self-assignment keeps the chain.
    if (this != &other)
    {
        m_MadLibID = other.m_MadLibID;
        CopyChain(other.m_Head);
        memcpy(m_ValueIndex, other.m_ValueIndex, sizeof(m_ValueIndex));
    }
    return *this;
}

// Retail: 0x0630e110
bool FmtStr::operator==(const FmtStr& other) const
{
    // m_MadLibID first, then the node lists.
    if (m_MadLibID != other.m_MadLibID)
    {
        return false;
    }
    Val* a = m_Head;
    Val* b = other.m_Head;
    while (a != nullptr && b != nullptr)
    {
        if (!(*a == *b))
        {
            return false;
        }
        a = a->Next;
        b = b->Next;
    }
    return a == nullptr && b == nullptr;
}

// Retail: 0x0630e270
void FmtStr::Destroy()
{
    // Only the node chain goes; the counters and the mad-lib id stay.
    Val* current = m_Head;
    while (current != nullptr)
    {
        Val* next = current->Next;
        if (current->TypeTag == FmtStr::TAG_FMT_STR && current->Subtree != nullptr)
        {
            FmtStr* subTree = current->Subtree;
            subTree->Destroy();
            delete subTree;
        }
        else if (current->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            delete current->Marker; // no null test
        }
        free(current);
        current = next;
    }
    m_Head = nullptr;
}

// Retail: 0x06309b30
void FmtStr::BeginMadLib(unsigned int id)
{
    m_MadLibID = id;
}

// Retail: 0x062a8920
void FmtStr::EndMadLib()
{
    // Does nothing.
}

// Retail: 0x0630d850
void FmtStr::Append(Val* node)
{
    // Takes ownership of an already-built node; a null node is ignored.
    // node->Next is not touched, so a chain is appended whole.
    if (node == nullptr)
        return;
    LinkTail(node);
}

// Retail: 0x0630dc50
void FmtStr::AppendFmtStr(const FmtStr& other)
{
    // TAG_FMT_STR, a nested subtree, with its own counter (KIND_FMT_STR). A failed malloc does
    // nothing; a null subtree (VC6 new) still appends the node with a null payload.

    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return;
    FmtStr* const sub = new (std::nothrow) FmtStr();
    if (sub != nullptr)
        *sub = other;
    node->Flags = m_ValueIndex[KIND_FMT_STR];
    ++m_ValueIndex[KIND_FMT_STR];
    node->Subtree = sub;
    node->Next = nullptr;
    node->TypeTag = FmtStr::TAG_FMT_STR;
    LinkTail(node);
}

// Retail: 0x0630d8e0
void FmtStr::AppendNavMarker(const NavMarker& marker)
{
    // A failed malloc does nothing; the payload block is null-tested here (on failure the node
    // keeps a null payload).
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return;
    NavMarker* const block = new (std::nothrow) NavMarker;
    if (block != nullptr)
        *block = marker;
    node->Flags = m_ValueIndex[KIND_NAV_MARKER];
    ++m_ValueIndex[KIND_NAV_MARKER];
    node->Next = nullptr;
    node->Marker = block;
    node->TypeTag = FmtStr::TAG_NAV_MARKER;
    LinkTail(node);
}

// Retail: 0x0630d870
int FmtStr::AppendVoid(void* data)
{
    // A node straight from a serialized Val, so the flags come from the source and no counter
    // moves. Returns the bytes consumed. As in the original, a failed malloc returns the data
    // pointer itself.
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return (int)(std::uintptr_t)data;
    node->Next = nullptr;
    int const consumed = node->InitFromVoid(data);
    LinkTail(node);
    return consumed;
}

// Retail: 0x0630d980
void FmtStr::AppendSystem(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_SYSTEM, id, KIND_SYSTEM);
}

// Retail: 0x0630d9d0
void FmtStr::AppendBase(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_BASE, id, KIND_BASE);
}

// Retail: 0x0630da20
void FmtStr::AppendString(unsigned int id)
{
    // An IDS id.
    AppendValueNode(FmtStr::TAG_STRING, id, KIND_STRING);
}

// Retail: 0x0630da70
void FmtStr::AppendGood(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_GOOD, id, KIND_GOOD);
}

// Retail: 0x0630dac0
void FmtStr::AppendInt(unsigned int value)
{
    AppendValueNode(FmtStr::TAG_INT, value, KIND_INT);
}

// Retail: 0x0630db10
void FmtStr::AppendRepInstance(const int& id)
{
    // Signed, unlike its group sibling.
    AppendValueNode(FmtStr::TAG_REP_INSTANCE, id, KIND_REP_INSTANCE);
}

// Retail: 0x0630db60
void FmtStr::AppendRepGroup(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_REP_GROUP, id, KIND_REP_GROUP);
}

// Retail: 0x0630dbb0
void FmtStr::AppendZoneID(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_ZONE_ID, id, KIND_ZONE_ID);
}

// Retail: 0x0630dc00
void FmtStr::AppendSpaceobjID(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_SPACE_OBJ_ID, id, KIND_SPACE_OBJ_ID);
}

// Retail: 0x0630dd00
void FmtStr::AppendInstallation(int id)
{
    AppendValueNode(FmtStr::TAG_INSTALLATION, id, KIND_INSTALLATION);
}

// Retail: 0x0630dd50
void FmtStr::AppendLoot(int id)
{
    AppendValueNode(FmtStr::TAG_LOOT, id, KIND_LOOT);
}

// Retail: 0x0630df60
int FmtStr::Flatten(void* dest, unsigned int maxSize) const
{
    // The wire header is {mad-lib id : dword, node count : word}.
    unsigned char* const base = static_cast<unsigned char*>(dest);
    FmtStrFlat* const header = static_cast<FmtStrFlat*>(dest);
    header->MadLibID = m_MadLibID;

    unsigned short nodeCount = 0;
    for (Val const* v = m_Head; v != nullptr; v = v->Next)
        nodeCount += 1;
    header->NodeCount = nodeCount;

    unsigned char* cursor = base + 6;
    unsigned int remaining = maxSize - 6;
    for (Val const* v = m_Head; v != nullptr; v = v->Next)
    {
        FmtValFlat* const rec = reinterpret_cast<FmtValFlat*>(cursor);
        rec->TypeTag = v->TypeTag;
        rec->Flags = v->Flags;

        unsigned int written;
        if (v->TypeTag == FmtStr::TAG_FMT_STR)
        {
            // The nested flatten gets the same (not reduced) budget; its byte count plus the
            // 3-byte header is this node's size. The subtree is not null-tested.
            written = v->Subtree->Flatten(&rec->Subtree, remaining) + 3;
        }
        else if (v->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            rec->Marker = *v->Marker;
            written = 0x17;
        }
        else
        {
            rec->Value = v->Value;
            written = 7;
        }
        cursor += written;
        remaining -= written;
    }
    return (int)(cursor - base);
}

// Retail: 0x0630e010
int FmtStr::Unflatten(void* src, unsigned int size)
{
    // The inverse of Flatten. Returns the bytes consumed. The whole object (head,
    // id and all fourteen counters) is zeroed before the null test, and the wire format never
    // carries the counters, so they end up zero.
    (void)size;
    Destroy();
    m_MadLibID = 0;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    if (src == nullptr)
        return 0;

    unsigned char const* const base = reinterpret_cast<unsigned char const*>(src);
    FmtStrFlat const* const header = static_cast<FmtStrFlat const*>(src);
    m_MadLibID = header->MadLibID;
    unsigned short const nodeCount = header->NodeCount;

    // As in the original, a failed malloc stores 0 and advances the cursor by the previous step
    // (initially the src pointer itself); the next node's link store then goes through null.
    unsigned char const* cursor = base + 6;
    Val** link = &m_Head;
    std::uintptr_t step = (std::uintptr_t)src;
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
        if (node != nullptr)
        {
            node->Next = nullptr;
            step = (std::uintptr_t)node->InitFromVoid(cursor);
        }
        cursor += step;
        *link = node;
        link = (node != nullptr) ? &node->Next : nullptr; // null after a failed malloc
    }
    return (int)(cursor - base);
}
