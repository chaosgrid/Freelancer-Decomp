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
    // Retail (063137bb) passes a size of 0 to unflatten, which reads on past Remaining when the
    // entry there is longer. The port empties Fmt (as unflatten of nothing does) and moves
    // nothing when the entry does not fit in Remaining or nests deeper than 16 levels.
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

FmtStr::Val::Val(unsigned short inType, void* inData, unsigned char inFlags)
{
    // FUN_0630d570. The exported signature takes the payload as void*; retail stores the dword
    // as-is, whatever the tag.
    Next = nullptr;
    Value = (unsigned int)(std::uintptr_t)inData;
    TypeTag = inType;
    Flags = inFlags;
}

FmtStr::Val::Val(void const* src, int& outConsumed)
{
    // FUN_0630d660: from a serialized Val, reporting the bytes consumed.
    Next = nullptr;
    outConsumed = InitFromVoid(src);
}

// Retail: 0x0630d680
FmtStr::Val::Val(void const* src)
{
    Next = nullptr;
    InitFromVoid(src);
}

FmtStr::Val::Val(const Val& other)
{
    // FUN_0630d6a0: forwards to operator=, which deep-copies 0x21/0x4E payloads.
    *this = other;
}

FmtStr::Val::~Val()
{
    // FUN_0630d510. Tag 0x21: delete each child, clear the subtree's Head, delete the subtree.
    // Tag 0x4E: delete the block.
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

FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    // FUN_0630d6c0. Next, TypeTag and Flags are copied shallowly; 0x21/0x4E payloads get a
    // fresh deep copy, as CopyChain does. No self-assignment guard, as retail.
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
        // The system and field04 compare as integers, the position x, y, z with a float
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

    // MadLibId first, then both child lists. Neither subtree is null-tested.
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
    // Default: compare the values themselves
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

int FmtStr::Val::InitFromVoid(const void* src)
{
    // FUN_0630d5a0: deserialize a Val from raw bytes.
    const FmtValFlat* rec = static_cast<const FmtValFlat*>(src);
    unsigned short tag = rec->TypeTag;
    TypeTag = tag;
    Flags = rec->Flags;

    if (tag == FmtStr::TAG_FMT_STR)
    {
        // A nested subtree: the bytes unflatten consumed plus this node's 3-byte header.
        // A failed allocation is not tested: retail unflattens into the null subtree and faults;
        // so does the port.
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

unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    // FUN_0630d460: serialize this node.
    unsigned char* p = static_cast<unsigned char*>(dest);
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->TypeTag = TypeTag;
    rec->Flags = Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        // A 9-byte header (tag, flags, the subtree's MadLibId, child count), then the children;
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
        // Recursively flatten each child starting at P+9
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

// The tail link every append_* inlines: walk to the last node and store the new one there,
// or into Head when the list is empty.
void FmtStr::LinkTail(Val* node)
{
    FmtStr::Val** link = &m_Head;
    while (*link != nullptr)
        link = &(*link)->Next;
    *link = node;
}

// The simple append_* bodies (FUN_0630d980 system ... FUN_0630dd50 loot): a malloc'd node;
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

// FUN_0630de20 (operator= and the (id, list) ctor): free this chain, then copy src node by
// node. Tag 0x4E gets a fresh block filled without a null test, tag 0x21 a new FmtStr (null
// on failure, else operator=); the source payload is not null-tested either. Retail quirk
// kept: a failed node malloc stores 0 into the current link, and the next node's link is
// then taken from that null node.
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

FmtStr::FmtStr(const FmtStr& other)
{
    // FUN_0630e1f0. Retail zeroes only the head pointer and then runs operator=, which copies
    // the id and all fourteen counters.
    m_Head = nullptr;
    m_MadLibID = 0;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    *this = other;
}

FmtStr::FmtStr(unsigned int inMadLibID, const Val* valueList)
{
    // FUN_0630e2d0. The mad-lib id and the head of a node chain to deep-copy.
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

const FmtStr& FmtStr::operator=(const FmtStr& other)
{
    // FUN_0630dda0: the id, a deep copy of the chain, then all fourteen counters. Retail
    // returns a const reference. Deviation: retail has no self test (self-assignment frees the
    // chain it is about to copy); the port keeps the chain.
    if (this != &other)
    {
        m_MadLibID = other.m_MadLibID;
        CopyChain(other.m_Head);
        memcpy(m_ValueIndex, other.m_ValueIndex, sizeof(m_ValueIndex));
    }
    return *this;
}

bool FmtStr::operator==(const FmtStr& other) const
{
    // FUN_0630e060: MadLibId first, then the node lists.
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

void FmtStr::Destroy()
{
    // FUN_0630e270. Only the node chain goes; the counters and the mad-lib id stay.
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

void FmtStr::BeginMadLib(unsigned int id)
{
    // FUN_06309b30 (ICF-folded with a dozen setters).
    m_MadLibID = id;
}

void FmtStr::EndMadLib()
{
    // FUN_062a8920, the DLL's shared empty function.
}

void FmtStr::Append(Val* node)
{
    // FUN_0630d850. Takes ownership of an already-built node; a null node is ignored.
    // Node->Next is not touched, so a chain is appended whole.
    if (node == nullptr)
        return;
    LinkTail(node);
}

void FmtStr::AppendFmtStr(const FmtStr& other)
{
    // FUN_0630dc50: tag 0x21, a nested subtree, with its own counter at +0x13
    // (ValueIndex[KIND_FMT_STR]). A failed malloc does nothing; a null subtree (VC6 new) still
    // appends the node with a null payload.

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

void FmtStr::AppendNavMarker(const NavMarker& marker)
{
    // FUN_0630d8e0: tag 0x4E, counter +0x08. A failed malloc does nothing; the payload block is
    // null-tested here (on failure the node keeps a null payload).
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

int FmtStr::AppendVoid(void* data)
{
    // FUN_0630d870: a node straight from a serialized Val, so the flags come from the source
    // and no counter moves. Returns the bytes consumed. Retail quirk kept: a failed malloc
    // returns the Data pointer itself.
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return (int)(std::uintptr_t)data;
    node->Next = nullptr;
    int const consumed = node->InitFromVoid(data);
    LinkTail(node);
    return consumed;
}

void FmtStr::AppendSystem(const unsigned int& id)
{
    // FUN_0630d980: tag 0x53 'S', counter +0x09.
    AppendValueNode(FmtStr::TAG_SYSTEM, id, KIND_SYSTEM);
}

void FmtStr::AppendBase(const unsigned int& id)
{
    // FUN_0630d9d0: tag 0x42 'B', counter +0x0A. An id by reference, not a char*.
    AppendValueNode(FmtStr::TAG_BASE, id, KIND_BASE);
}

void FmtStr::AppendString(unsigned int id)
{
    // FUN_0630da20: tag 0x73 's', counter +0x0B. An IDS id, not a char*.
    AppendValueNode(FmtStr::TAG_STRING, id, KIND_STRING);
}

void FmtStr::AppendGood(const unsigned int& id)
{
    // FUN_0630da70: tag 0x47 'G', counter +0x0C.
    AppendValueNode(FmtStr::TAG_GOOD, id, KIND_GOOD);
}

void FmtStr::AppendInt(unsigned int value)
{
    // FUN_0630dac0: tag 0x64 'd', counter +0x0E.
    AppendValueNode(FmtStr::TAG_INT, value, KIND_INT);
}

void FmtStr::AppendRepInstance(const int& id)
{
    // FUN_0630db10: tag 0x52 'R', counter +0x0F. Signed, unlike its group sibling.
    AppendValueNode(FmtStr::TAG_REP_INSTANCE, id, KIND_REP_INSTANCE);
}

void FmtStr::AppendRepGroup(const unsigned int& id)
{
    // FUN_0630db60: tag 0x46 'F', counter +0x10.
    AppendValueNode(FmtStr::TAG_REP_GROUP, id, KIND_REP_GROUP);
}

void FmtStr::AppendZoneID(const unsigned int& id)
{
    // FUN_0630dbb0: tag 0x5A 'Z', counter +0x11.
    AppendValueNode(FmtStr::TAG_ZONE_ID, id, KIND_ZONE_ID);
}

void FmtStr::AppendSpaceobjID(const unsigned int& id)
{
    // FUN_0630dc00: tag 0x4F 'O', counter +0x12.
    AppendValueNode(FmtStr::TAG_SPACE_OBJ_ID, id, KIND_SPACE_OBJ_ID);
}

void FmtStr::AppendInstallation(int id)
{
    // FUN_0630dd00: tag 0x49 'I', counter +0x14.
    AppendValueNode(FmtStr::TAG_INSTALLATION, id, KIND_INSTALLATION);
}

void FmtStr::AppendLoot(int id)
{
    // FUN_0630dd50: tag 0x4C 'L', counter +0x15.
    AppendValueNode(FmtStr::TAG_LOOT, id, KIND_LOOT);
}

int FmtStr::Flatten(void* dest, unsigned int maxSize) const
{
    // FUN_0630df60. The wire header is {mad-lib id : dword, node count : word}.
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

int FmtStr::Unflatten(void* src, unsigned int size)
{
    // FUN_0630e010, the inverse of flatten. Returns the bytes consumed. The whole object (head,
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

    // Retail quirk kept: a failed malloc stores 0 and advances the cursor by the previous step
    // (initially the Src pointer itself); the next node's link store then goes through null.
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
